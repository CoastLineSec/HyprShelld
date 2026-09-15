#include "control_actions.h"
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusVariant>
#include <QProcess>
#include <QProcessEnvironment>
#include <cstdio>
#include <unistd.h>

#ifndef HYPRSHELLD_WPCTL_EXECUTABLE
#define HYPRSHELLD_WPCTL_EXECUTABLE "/usr/bin/wpctl"
#endif
using namespace HyprShelld::LockLogin;
namespace {
class NativeBackend final : public ControlBackend {
    QDBusConnection bus = QDBusConnection::systemBus();
    QDBusMessage call(const QString &method, const QList<QVariant> &arguments = {})
    {
        auto message = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.login1"), QStringLiteral("/org/freedesktop/login1"),
            QStringLiteral("org.freedesktop.login1.Manager"), method);
        message.setArguments(arguments);
        message.setInteractiveAuthorizationAllowed(false);
        return bus.call(message, QDBus::Block, 500);
    }
public:
    QString blockedInhibitors() override
    {
        auto message = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.login1"), QStringLiteral("/org/freedesktop/login1"),
            QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
        message.setArguments({QStringLiteral("org.freedesktop.login1.Manager"), QStringLiteral("BlockInhibited")});
        const auto reply = bus.call(message, QDBus::Block, 500);
        if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().size() != 1 || !reply.arguments()[0].canConvert<QDBusVariant>())
            return QStringLiteral("unknown");
        const QVariant value = reply.arguments()[0].value<QDBusVariant>().variant();
        return value.metaType() == QMetaType::fromType<QString>() ? value.toString() : QStringLiteral("unknown");
    }
    QString capability(const QString &method) override
    {
        const auto reply = call(method);
        return reply.type() == QDBusMessage::ReplyMessage && reply.arguments().size() == 1
            && reply.arguments()[0].metaType() == QMetaType::fromType<QString>() ? reply.arguments()[0].toString() : QString();
    }
    bool requestPower(const QString &method, bool interactive) override
    {
        const auto reply = call(method, {interactive});
        return reply.type() == QDBusMessage::ReplyMessage && reply.arguments().isEmpty();
    }
    bool audio(const QStringList &arguments, QByteArray *output) override
    {
        QProcess process;
        process.setProgram(QString::fromUtf8(HYPRSHELLD_WPCTL_EXECUTABLE));
        process.setArguments(arguments);
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
        process.setProcessEnvironment(environment);
        process.setStandardErrorFile(QProcess::nullDevice());
        process.start(QIODevice::ReadOnly);
        if (!process.waitForStarted(250) || !process.waitForFinished(750)) {
            process.kill(); process.waitForFinished(250); return false;
        }
        if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) return false;
        *output = process.readAllStandardOutput();
        return output->size() <= 128;
    }
};
}
int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const auto args = app.arguments();
    if (geteuid() != getuid() || geteuid() == 0 || args.size() != 3
        || (args[1] != QStringLiteral("lock") && args[1] != QStringLiteral("login"))) return 2;
    ControlAction action{};
    const bool inspect = args[2] == QStringLiteral("status");
    if (!inspect && !parseControlAction(args[2], &action)) return 2;
    NativeBackend backend;
    const bool login = args[1] == QStringLiteral("login");
    const int result = inspect ? 0 : executeControl(backend, login, action) ? 1 : 2;
    const QByteArray reply = controlReply(inspectControls(backend, login), result).toLatin1();
    std::fwrite(reply.constData(), 1, static_cast<size_t>(reply.size()), stdout);
    return 0;
}
