#include "system_service.h"
#include <QCoreApplication>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QJsonDocument>
#include <QLockFile>
#include <unistd.h>

#ifndef HYPRSHELLD_LOGIN_DATA_DIRECTORY
#define HYPRSHELLD_LOGIN_DATA_DIRECTORY "/usr/share/hyprshelld/login"
#endif
#ifndef HYPRSHELLD_LOGIN_LIBEXEC_DIRECTORY
#define HYPRSHELLD_LOGIN_LIBEXEC_DIRECTORY "/usr/lib/hyprshelld"
#endif
using namespace HyprShelld::Login;
namespace {
bool inactiveLogin(const QDBusConnection &bus) {
    auto request = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.systemd1"), QStringLiteral("/org/freedesktop/systemd1"),
        QStringLiteral("org.freedesktop.systemd1.Manager"), QStringLiteral("LoadUnit"));
    request.setArguments({QStringLiteral("hyprshelld-login.service")});
    auto reply = bus.call(request, QDBus::Block, 1000);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().size() != 1
        || reply.arguments()[0].metaType() != QMetaType::fromType<QDBusObjectPath>()) return false;
    const auto path = reply.arguments()[0].value<QDBusObjectPath>().path();
    request = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.systemd1"), path,
        QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
    request.setArguments({QStringLiteral("org.freedesktop.systemd1.Unit"), QStringLiteral("ActiveState")});
    reply = bus.call(request, QDBus::Block, 1000);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().size() != 1
        || reply.arguments()[0].metaType() != QMetaType::fromType<QDBusVariant>()) return false;
    const auto state = reply.arguments()[0].value<QDBusVariant>().variant();
    return state.metaType() == QMetaType::fromType<QString>() &&
        (state.toString() == QStringLiteral("inactive") || state.toString() == QStringLiteral("failed"));
}
int restoreRunningHelper(const QDBusConnection &bus) {
    auto request = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"),
        QStringLiteral("org.freedesktop.DBus"), QStringLiteral("NameHasOwner"));
    request.setArguments({QStringLiteral("org.hyprshelld.Login1")});
    auto reply = bus.call(request, QDBus::Block, 1000);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().size() != 1
        || reply.arguments()[0].metaType() != QMetaType::fromType<bool>()) return 1;
    if (!reply.arguments()[0].toBool()) return -1;
    request = QDBusMessage::createMethodCall(QStringLiteral("org.hyprshelld.Login1"), QStringLiteral("/org/hyprshelld/Login1"),
        QStringLiteral("org.hyprshelld.Login1"), QStringLiteral("Inspect"));
    request.setAutoStartService(false);
    reply = bus.call(request, QDBus::Block, 5000);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().size() != 1
        || reply.arguments()[0].metaType() != QMetaType::fromType<QString>()) return 1;
    const auto snapshot = QJsonDocument::fromJson(reply.arguments()[0].toString().toUtf8()).object();
    const auto revision = snapshot.value(QStringLiteral("revision")).toString();
    if (revision.isEmpty()) return 1;
    request = QDBusMessage::createMethodCall(QStringLiteral("org.hyprshelld.Login1"), QStringLiteral("/org/hyprshelld/Login1"),
        QStringLiteral("org.hyprshelld.Login1"), QStringLiteral("Restore"));
    request.setAutoStartService(false);
    request.setArguments({revision});
    reply = bus.call(request, QDBus::Block, 5000);
    return reply.type() == QDBusMessage::ReplyMessage ? 0 : 1;
}
}
int main(int argc, char **argv) {
    QCoreApplication application(argc, argv);
    if (::getuid() != 0 || ::geteuid() != 0) return 2;
    const auto args = application.arguments();
    const bool removal = args.size() == 2 && args[1] == QStringLiteral("--prepare-removal");
    if (args.size() != 1 && !removal) return 2;
    SystemPaths paths;
    const auto data = QString::fromLatin1(HYPRSHELLD_LOGIN_DATA_DIRECTORY);
    const auto libexec = QString::fromLatin1(HYPRSHELLD_LOGIN_LIBEXEC_DIRECTORY);
    paths.requiredExecutables = {QStringLiteral("/usr/bin/greetd"), QStringLiteral("/usr/bin/agetty"),
        QStringLiteral("/usr/bin/start-hyprland"),
        QStringLiteral("/usr/bin/Hyprland"), QStringLiteral("/usr/bin/hyprctl"), libexec + QStringLiteral("/hyprshelld-hyprlogin"),
        libexec + QStringLiteral("/login-desktop-session"), libexec + QStringLiteral("/hyprshelld-login-prepare"),
        libexec + QStringLiteral("/login-greeter-session"), libexec + QStringLiteral("/login-run-greeter"),
        libexec + QStringLiteral("/login-recover-vt"),
        libexec + QStringLiteral("/login-prepare-vt"), libexec + QStringLiteral("/login-desktop-prepare"),
        libexec + QStringLiteral("/login-desktop-cleanup"), libexec + QStringLiteral("/login-start-shell"),
        libexec + QStringLiteral("/hyprshelld-login-status"),
        libexec + QStringLiteral("/hyprshelld-login-image"), libexec + QStringLiteral("/hyprshelld-lock-clock"),
        libexec + QStringLiteral("/hyprshelld-lock-control")};
    paths.requiredFiles = {data + QStringLiteral("/greetd.toml"), data + QStringLiteral("/greeter.lua"), data + QStringLiteral("/desktop.lua"),
        data + QStringLiteral("/hyprlogin-fallback.conf"),
        QStringLiteral("/usr/lib/systemd/system/hyprshelld-login-console.service"),
        QStringLiteral("/usr/lib/systemd/system/hyprshelld-login-status.socket"),
        QStringLiteral("/usr/lib/systemd/system/hyprshelld-login-status@.service"),
        QStringLiteral("/usr/lib/systemd/system/hyprshelld-login-system.service"),
        QStringLiteral("/usr/share/wayland-sessions/hyprshelld-login.desktop")};
    auto bus = QDBusConnection::systemBus();
    if (!bus.isConnected()) return 1;
    if (removal) {
        if (!inactiveLogin(bus)) return 1;
        const int result = restoreRunningHelper(bus);
        if (result >= 0) return result;
    }
    QLockFile lock(paths.stateDirectory + QStringLiteral("/.system.lock"));
    lock.setStaleLockTime(0);
    if (!lock.tryLock(0)) return 1;
    SystemStore store(paths);
    if (!store.load()) return 1;
    if (removal) return store.restore(store.revision()) ? 0 : 1;
    SystemService service(store, bus, sanitizeSystemImage);
    if (!bus.registerObject(QStringLiteral("/org/hyprshelld/Login1"), &service, QDBusConnection::ExportAllSlots
        | QDBusConnection::ExportAllProperties | QDBusConnection::ExportScriptableSignals)
        || !bus.registerService(QStringLiteral("org.hyprshelld.Login1"))) return 1;
    QTimer idle;
    idle.setSingleShot(true);
    idle.setInterval(60000);
    QObject::connect(&service, &SystemService::activity, &idle, qOverload<>(&QTimer::start));
    QObject::connect(&idle, &QTimer::timeout, &application, &QCoreApplication::quit);
    idle.start();
    return application.exec();
}
