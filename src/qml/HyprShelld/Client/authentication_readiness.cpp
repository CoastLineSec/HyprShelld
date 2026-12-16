#include "authentication_readiness.h"

#include <QDBusMessage>
#include <QDBusReply>
#include <QDBusVariant>
#include <QFile>
#include <QFutureWatcher>
#include <QProcess>
#include <QtConcurrentRun>
#include <cerrno>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

namespace HyprShelld {
namespace {

QString inspectAuthority(const QDBusConnection &system)
{
    auto request = QDBusMessage::createMethodCall("org.freedesktop.PolicyKit1",
        "/org/freedesktop/PolicyKit1/Authority", "org.freedesktop.DBus.Properties", "Get");
    request << QStringLiteral("org.freedesktop.PolicyKit1.Authority") << QStringLiteral("BackendName");
    request.setAutoStartService(false);
    request.setInteractiveAuthorizationAllowed(false);
    const QDBusReply<QDBusVariant> reply = system.call(request, QDBus::Block, 2000);
    if (!reply.isValid()) {
        const auto error = reply.error().type();
        if (error == QDBusError::ServiceUnknown || reply.error().name() == QStringLiteral("org.freedesktop.DBus.Error.NameHasNoOwner"))
            return QStringLiteral("inactive");
        return QStringLiteral("unknown");
    }
    const auto name = reply.value().variant();
    return name.typeId() == QMetaType::QString && !name.toString().isEmpty()
        ? QStringLiteral("available") : QStringLiteral("unknown");
}

QString inspectAgent(const QString &program)
{
    QProcess process;
    process.setStandardInputFile(QProcess::nullDevice());
    process.setStandardErrorFile(QProcess::nullDevice());
    process.start(program, {"--status"});
    if (!process.waitForStarted(1000) || !process.waitForFinished(6000)) {
        if (process.state() != QProcess::NotRunning) {
            process.kill();
            process.waitForFinished(1000);
        }
        return QStringLiteral("unknown");
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0)
        return QStringLiteral("unknown");
    const auto status = process.read(64).trimmed();
    for (const auto *value : {"hyprland", "other", "multiple", "configured", "missing",
                              "inactive", "masked", "failed"}) {
        if (status == value && process.atEnd())
            return QString::fromLatin1(value);
    }
    return QStringLiteral("unknown");
}

QString inspectHelper(const QString &socketPath, const QString &helperPath)
{
    // A connection would activate the system helper. Only inspect the socket
    // and the legacy root-owned setuid executable used on Arch.
    const auto socket = QFile::encodeName(socketPath);
    const auto binary = QFile::encodeName(helperPath);
    struct stat info{};
    bool unknown = false;
    if (::lstat(socket.constData(), &info) == 0) {
        if (S_ISSOCK(info.st_mode) && ::access(socket.constData(), W_OK) == 0)
            return QStringLiteral("socket");
        unknown = true;
    } else {
        unknown = errno != ENOENT;
    }
    if (::lstat(binary.constData(), &info) == 0) {
        if (S_ISREG(info.st_mode) && info.st_uid == 0 && (info.st_mode & S_ISUID)
            && ::access(binary.constData(), X_OK) == 0)
            return QStringLiteral("legacy");
    } else if (errno != ENOENT) {
        unknown = true;
    }
    return unknown ? QStringLiteral("unknown") : QStringLiteral("missing");
}

struct Inspection {
    QString authority, agent, helper;
};

} // namespace

AuthenticationReadiness::AuthenticationReadiness(QObject *parent)
    : AuthenticationReadiness(QDBusConnection::systemBus(), QStringLiteral(HYPRSHELLD_AUTH_AGENT),
                              QStringLiteral("/run/polkit/agent-helper.socket"),
                              QStringLiteral("/usr/lib/polkit-1/polkit-agent-helper-1"), parent)
{
}

AuthenticationReadiness::AuthenticationReadiness(QDBusConnection system, QString statusProgram,
                                                 QString socketPath, QString helperPath, QObject *parent)
    : QObject(parent), system_(std::move(system)), statusProgram_(std::move(statusProgram)),
      socketPath_(std::move(socketPath)), helperPath_(std::move(helperPath))
{
}

void AuthenticationReadiness::setActive(bool active)
{
    if (active_ == active)
        return;
    active_ = active;
    if (active_) {
        refresh();
        return;
    }
    ++generation_;
    checking_ = false;
    authority_.clear();
    agent_.clear();
    helper_.clear();
    emit changed();
}

void AuthenticationReadiness::refresh()
{
    if (!active_ || checking_)
        return;
    checking_ = true;
    auto *watcher = new QFutureWatcher<Inspection>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, generation = generation_] {
        watcher->deleteLater();
        if (generation != generation_)
            return;
        const auto result = watcher->result();
        authority_ = result.authority;
        agent_ = result.agent;
        helper_ = result.helper;
        checking_ = false;
        emit changed();
    });
    watcher->setFuture(QtConcurrent::run([system = system_, program = statusProgram_,
                                          socket = socketPath_, binary = helperPath_] {
        return Inspection{inspectAuthority(system), inspectAgent(program), inspectHelper(socket, binary)};
    }));
    emit changed();
}

} // namespace HyprShelld
