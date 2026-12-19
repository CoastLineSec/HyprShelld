#include "drive_client.h"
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
QVariantMap run(const QString &id, const QVariantMap &drive, const QVariantMap &data)
{
    if (data.value("operation") == "authorized") {
        QString error;
        const auto list = Drives::authorized(&error);
        return {{"ok", error.isEmpty()}, {"error", error}, {"items", list}};
    }
    const auto unavailable = [](const QString &message) {
        return QVariantMap{{"ok", false}, {"error", message}};
    };
    const auto bus = QDBusConnection::sessionBus();
    if (!bus.interface())
        return unavailable(QObject::tr("The session bus is unavailable."));
    auto launch = QDBusMessage::createMethodCall("org.freedesktop.systemd1", "/org/freedesktop/systemd1",
                                                "org.freedesktop.systemd1.Manager", "StartUnit");
    launch << QStringLiteral("hyprshelld-filesd.service") << QStringLiteral("replace");
    if (bus.call(launch, QDBus::Block, 5000).type() != QDBusMessage::ReplyMessage)
        return unavailable(QObject::tr("Could not start the Files service."));
    QString peer;
    for (int n = 0; n < 100 && peer.isEmpty(); ++n) {
        peer = bus.interface()->serviceOwner(filesEngineBus).value();
        if (peer.isEmpty())
            QThread::msleep(50);
    }
    if (peer.isEmpty() || !isSessionBusPeer(bus, peer, "hyprshelld-filesd.service", HYPRSHELLD_FILESD_PATH))
        return unavailable(QObject::tr("Could not verify the Files service."));
    const QVariantMap envelope{{"drive", drive}, {"request", data}};
    auto call = QDBusMessage::createMethodCall(peer, filesEnginePath, filesEngineBus, "Drive");
    call << id << QJsonDocument::fromVariant(envelope).toJson(QJsonDocument::Compact);
    const QDBusReply<QByteArray> answer = bus.call(call, QDBus::Block, 900000);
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
    if (!busy())
        return;
    auto call = QDBusMessage::createMethodCall(filesEngineBus, filesEnginePath, filesEngineBus, "CancelDrive");
    call << job_;
    QDBusConnection::sessionBus().asyncCall(call);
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
    if (op != "authorized" && !drives_.contains(drive)) {
        error_ = tr("Access changed. Refresh the drive list.");
        emit changed();
        return;
    }
    job_ = QUuid::createUuid().toString(QUuid::WithoutBraces);
    error_.clear();
    emit changed();
    auto *watch = new QFutureWatcher<QVariantMap>(this);
    connect(watch, &QFutureWatcher<QVariantMap>::finished, this, [this, watch, id = job_, op] {
        watch->deleteLater();
        if (id != job_ || !enabled_)
            return;
        const auto response = watch->result();
        job_.clear();
        error_ = response.value("error").toString();
        if (op == "authorized")
            drives_ = response.value("items").toList();
        emit changed();
        emit completed(op, response);
    });
    watch->setFuture(QtConcurrent::run(runner_, job_, drive, data));
}
} // namespace HyprShelld
