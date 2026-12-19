#include "drive_client.h"
#include "drive_schedule.h"
#include "application/first_party_application_gate.h"
#include "application/session_bus_peer.h"
#include "drive_authorization.h"

#include <QDBusConnectionInterface>
#include <QDBusReply>
#include <QFutureWatcher>
#include <QJsonDocument>
#include <QThread>
#include <QUuid>
#include <QtConcurrentRun>

namespace HyprShelld {
namespace {
QVariantMap run(const QString &id, const QVariantMap &drive, const QVariantMap &data, const std::atomic_bool &stop)
{
    if (data.value("operation") == "authorized") {
        QString error;
        const auto list = Drives::authorized(&error);
        return {{"ok", error.isEmpty()}, {"error", error}, {"items", list}};
    }
    const auto unavailable = [](const QString &message) {
        return QVariantMap{{"ok", false}, {"error", message}};
    };
    if (stop) return unavailable(QObject::tr("Cancelled."));
    const auto bus = QDBusConnection::sessionBus();
    if (!bus.interface())
        return unavailable(QObject::tr("The session bus is unavailable."));
    auto launch = QDBusMessage::createMethodCall("org.freedesktop.systemd1", "/org/freedesktop/systemd1",
                                                "org.freedesktop.systemd1.Manager", "StartUnit");
    launch << QStringLiteral("hyprshelld-filesd.service") << QStringLiteral("replace");
    if (bus.call(launch, QDBus::Block, 5000).type() != QDBusMessage::ReplyMessage)
        return unavailable(QObject::tr("Could not start the Files service."));
    QString peer;
    for (int n = 0; n < 100 && !stop && peer.isEmpty(); ++n) {
        peer = bus.interface()->serviceOwner(filesEngineBus).value();
        if (peer.isEmpty())
            QThread::msleep(50);
    }
    if (peer.isEmpty() || !isSessionBusPeer(bus, peer, "hyprshelld-filesd.service", HYPRSHELLD_FILESD_PATH))
        return unavailable(QObject::tr("Could not verify the Files service."));
    const QVariantMap envelope{{"drive", drive}, {"request", data}};
    auto call = QDBusMessage::createMethodCall(peer, filesEnginePath, filesEngineBus, "Drive");
    call << id << QJsonDocument::fromVariant(envelope).toJson(QJsonDocument::Compact);
    if (stop)
        return unavailable(QObject::tr("Cancelled."));
    auto pending = bus.asyncCall(call, 900000);
    // Dispatch both messages on this connection in order, even if Cancel
    // arrived while systemd was activating the worker.
    while (!pending.isFinished() && !stop)
        QThread::msleep(35);
    if (!pending.isFinished()) {
        auto cancel = QDBusMessage::createMethodCall(peer, filesEnginePath, filesEngineBus, "CancelDrive");
        cancel << id;
        bus.asyncCall(cancel);
    }
    pending.waitForFinished();
    const QDBusReply<QByteArray> answer = pending.reply();
    const auto result = QJsonDocument::fromJson(answer.value()).toVariant().toMap();
    if (!answer.isValid() || !result.contains("ok"))
        return unavailable(QObject::tr("Drive unavailable or busy. Check the destination before trying again."));
    return result;
}
}

DriveClient::DriveClient(QObject *parent, Runner runner) : QObject(parent), runner_(runner ? std::move(runner) : run)
{
    QDBusConnection::sessionBus().connect("org.hyprshelld.Accounts1", "/org/hyprshelld/Accounts1/Files",
                                        "org.hyprshelld.Accounts.Files1", "Changed", this, SLOT(invalidate()));
}

bool DriveClient::scheduling() const { return Drives::scheduled(); }

void DriveClient::setScheduling(bool value)
{
    if (busy() || !enabled_ || value == scheduling())
        return;
    job_ = QUuid::createUuid().toString();
    auto *watch = new QFutureWatcher<bool>(this);
    connect(watch, &QFutureWatcher<bool>::finished, this, [this, watch, id = job_] {
        watch->deleteLater();
        if (job_ != id)
            return;
        job_.clear();
        error_ = watch->result() ? QString() : tr("Could not change the automatic sync timer. Check the user service.");
        emit changed();
    });
    emit changed();
    watch->setFuture(QtConcurrent::run(Drives::setSchedule, value));
}

void DriveClient::setEnabled(bool enabled)
{
    if (enabled_ && !enabled)
        invalidate();
    enabled_ = enabled;
}

void DriveClient::invalidate()
{
    cancel();
    drives_.clear();
    error_.clear();
    job_.clear();
    emit revoked();
    emit changed();
}

void DriveClient::cancel()
{
    if (stop_)
        *stop_ = true;
}

void DriveClient::refresh()
{
    request({}, {{"operation", "authorized"}});
}

void DriveClient::request(const QVariantMap &drive, const QVariantMap &data)
{
    if (!enabled_ || busy())
        return;
    const auto op = data.value("operation").toString();
    if (op != "authorized" && op != "recoveries" && !drives_.contains(drive)) {
        error_ = tr("Access changed. Refresh the drive list.");
        emit changed();
        return;
    }
    stop_ = std::make_shared<std::atomic_bool>(false);
    job_ = QUuid::createUuid().toString(QUuid::WithoutBraces);
    error_.clear();
    emit changed();
    auto *watch = new QFutureWatcher<QVariantMap>(this);
    connect(watch, &QFutureWatcher<QVariantMap>::finished, this, [this, watch, id = job_, op] {
        watch->deleteLater();
        if (id != job_ || !enabled_)
            return;
        const auto response = watch->result();
        const bool cancelled = *stop_;
        stop_.reset();
        job_.clear();
        error_ = response.value("error").toString();
        if (cancelled) {
            error_ = tr("Cancelled. Check both locations before retrying an operation already in progress.");
            emit changed();
            return;
        }
        if (op == "authorized")
            drives_ = response.value("items").toList();
        emit changed();
        emit completed(op, response);
    });
    watch->setFuture(QtConcurrent::run([runner = runner_, id = job_, drive, data, stop = stop_] {
        return runner(id, drive, data, *stop);
    }));
}
} // namespace HyprShelld
