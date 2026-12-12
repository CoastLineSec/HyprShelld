#include "temperature_worker_job.h"
#include "application/systemd_transient_types.h"

#include <QDBusConnectionInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusReply>
#include <QDBusServiceWatcher>
#include <QUuid>

#include <cerrno>
#include <fcntl.h>
#include <unistd.h>

namespace HyprShelld {
namespace {

const QString managerName = QStringLiteral("org.freedesktop.systemd1");
const QString managerPath = QStringLiteral("/org/freedesktop/systemd1");
const QString managerInterface = QStringLiteral("org.freedesktop.systemd1.Manager");

QDBusMessage managerCall(const QString &owner, const QString &method)
{
    auto call = QDBusMessage::createMethodCall(owner, managerPath, managerInterface, method);
    call.setAutoStartService(false);
    return call;
}

bool openPipe(QDBusUnixFileDescriptor &reader, QDBusUnixFileDescriptor &writer)
{
    int ends[2];
    if (pipe2(ends, O_CLOEXEC) != 0) return false;
    reader.giveFileDescriptor(ends[0]);
    writer.giveFileDescriptor(ends[1]);
    return true;
}

SystemdTransientTypes::Properties properties(const QDBusUnixFileDescriptor &input,
                                            const QDBusUnixFileDescriptor &output)
{
    using namespace SystemdTransientTypes;
    const QString runner = QStringLiteral(HYPRSHELLD_CONVERTER_RUNNER);
    const QStringList shell{QStringLiteral("hyprshelld.service")};
    return {
        {"Description", QStringLiteral("HyprShelld unit conversion")},
        {"Type", QStringLiteral("oneshot")},
        {"ExecStart", QVariant::fromValue(ExecCommands{{runner, {runner}, false}})},
        {"Slice", QStringLiteral("session-hyprshelld.slice")},
        {"After", shell}, {"Requisite", shell}, {"PartOf", shell},
        {"KillMode", QStringLiteral("control-group")}, {"CollectMode", QStringLiteral("inactive-or-failed")},
        {"TimeoutStartUSec", 5000000ULL}, {"TimeoutStopUSec", 1000000ULL},
        {"MemoryMax", 64ULL * 1024 * 1024}, {"MemorySwapMax", 0ULL}, {"TasksMax", 12ULL},
        {"CPUQuotaPerSecUSec", 250000ULL}, {"NoNewPrivileges", true}, {"LimitCORE", 0ULL},
        {"UMask", uint(0077)}, {"UnsetEnvironment", QStringList{"LD_PRELOAD", "LD_AUDIT", "LD_LIBRARY_PATH"}},
        {"StandardInputFileDescriptor", QVariant::fromValue(input)},
        {"StandardOutputFileDescriptor", QVariant::fromValue(output)}, {"StandardError", QStringLiteral("null")},
    };
}

} // namespace

TemperatureWorkerJob::TemperatureWorkerJob(QDBusConnection bus, QObject *parent)
    : QObject(parent), bus_(std::move(bus))
{
    SystemdTransientTypes::registerTypes();
    auto *watcher = new QDBusServiceWatcher(managerName, bus_, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &oldOwner, const QString &) {
        if (submitted_ && oldOwner == manager_) emit finished(false, 0);
    });
}

TemperatureWorkerJob::~TemperatureWorkerJob()
{
    stop();
}

void TemperatureWorkerJob::start(bool fromCelsius, int input)
{
    fromCelsius_ = fromCelsius;
    manager_ = bus_.interface() ? bus_.interface()->serviceOwner(managerName).value() : QString{};
    QDBusUnixFileDescriptor inputReader, inputWriter, outputWriter;
    if (manager_.isEmpty() || !openPipe(inputReader, inputWriter) || !openPipe(reader_, outputWriter)
        || fcntl(reader_.fileDescriptor(), F_SETFL, O_NONBLOCK) < 0
        || !bus_.connect(manager_, managerPath, managerInterface, QStringLiteral("JobRemoved"), this,
                         SLOT(jobRemoved(uint,QDBusObjectPath,QString,QString)))) {
        emit finished(false, 0);
        return;
    }
    const QByteArray command = (fromCelsius ? QByteArray("C ") : QByteArray("F ")) + QByteArray::number(input) + '\n';
    if (write(inputWriter.fileDescriptor(), command.constData(), command.size()) != command.size()) {
        emit finished(false, 0);
        return;
    }

    unit_ = QStringLiteral("hyprshelld-convert-%1.service").arg(QUuid::createUuid().toString(QUuid::Id128));
    notifier_ = new QSocketNotifier(reader_.fileDescriptor(), QSocketNotifier::Read, this);
    connect(notifier_, &QSocketNotifier::activated, this, &TemperatureWorkerJob::readOutput);
    auto call = managerCall(manager_, QStringLiteral("StartTransientUnit"));
    call << unit_ << QStringLiteral("fail") << QVariant::fromValue(properties(inputReader, outputWriter))
         << QVariant::fromValue(SystemdTransientTypes::AuxiliaryUnits{});
    // The coordinator's systemd session already subscribed before exposing its bus name.
    submitted_ = true;
    auto *watcher = new QDBusPendingCallWatcher(bus_.asyncCall(call, 3000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
        const QDBusPendingReply<QDBusObjectPath> reply = *watcher;
        watcher->deleteLater();
        if (!submitted_) return;
        if (reply.isError() || reply.value().path().isEmpty()) {
            emit finished(false, 0);
            return;
        }
        startJob_ = reply.value().path();
        tryDeliver();
    });
}

void TemperatureWorkerJob::jobRemoved(uint, const QDBusObjectPath &path, const QString &unit, const QString &result)
{
    if (!submitted_ || unit != unit_) return;
    completedJob_ = path.path();
    succeeded_ = result == QStringLiteral("done");
    tryDeliver();
}

void TemperatureWorkerJob::readOutput()
{
    char buffer[33];
    while (submitted_) {
        const ssize_t count = read(reader_.fileDescriptor(), buffer, sizeof(buffer));
        if (count < 0 && errno == EINTR) continue;
        if (count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return;
        if (count < 0 || output_.size() + count > 32) {
            emit finished(false, 0);
            return;
        }
        if (count == 0) {
            notifier_->setEnabled(false);
            eof_ = true;
            tryDeliver();
            return;
        }
        output_.append(buffer, count);
    }
}

void TemperatureWorkerJob::tryDeliver()
{
    if (!submitted_ || startJob_.isEmpty() || completedJob_ != startJob_) return;
    if (!succeeded_) {
        emit finished(false, 0);
        return;
    }
    if (!eof_) return;
    bool parsed = false;
    const int value = output_.mid(7).trimmed().toInt(&parsed);
    const auto frame = QByteArray("RESULT ") + QByteArray::number(value) + '\n';
    const bool inRange = fromCelsius_ ? value >= -179968000 && value <= 180032000
                                     : value >= -55573333 && value <= 55537778;
    const bool sameManager = bus_.interface() && bus_.interface()->serviceOwner(managerName).value() == manager_;
    emit finished(parsed && output_ == frame && inRange && sameManager, value);
}

void TemperatureWorkerJob::stop()
{
    if (notifier_) notifier_->setEnabled(false);
    if (!submitted_) return;
    submitted_ = false;
    // Start and stop travel in order on the same connection, including a close
    // before StartTransientUnit replies. Never address a replacement manager.
    auto call = managerCall(manager_, QStringLiteral("StopUnit"));
    call << unit_ << QStringLiteral("replace");
    bus_.call(call, QDBus::NoBlock);
}

} // namespace HyprShelld
