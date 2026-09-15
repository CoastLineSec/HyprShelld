#include "idle_lock_client.h"
#include "component/strict_json.h"

#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusReply>
#include <QDBusServiceWatcher>
#include <QDBusVariant>
#include <QJsonObject>

namespace HyprShelld {
namespace {
const QString service = QStringLiteral("org.hyprshelld.Coordinator1");
const QString path = QStringLiteral("/org/hyprshelld/Coordinator1/IdleLock");
const QString interface = QStringLiteral("org.hyprshelld.IdleLock1");
}

IdleLockClient::IdleLockClient(QObject *parent) : IdleLockClient(QDBusConnection::sessionBus(), parent) {}

IdleLockClient::IdleLockClient(QDBusConnection connection, QObject *parent)
    : QObject(parent), connection_(std::move(connection))
{
    timer_.setInterval(2000);
    connect(&timer_, &QTimer::timeout, this, &IdleLockClient::refresh);
    auto *watcher = new QDBusServiceWatcher(service, connection_, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
        [this](const QString &, const QString &, const QString &) {
        ++generation_;
        ++serial_;
        refreshing_ = false;
        if (pending_) {
            pending_ = false;
            error_ = tr("The automatic-locking retry could not be confirmed. Check its status before retrying.");
        }
        unavailable();
        if (active_)
            refresh();
    });
    connection_.connect(service, path, interface, QStringLiteral("SnapshotChanged"), this, SLOT(snapshotChanged(QString)));
}

void IdleLockClient::setActive(bool value)
{
    if (active_ == value)
        return;
    active_ = value;
    if (value) {
        timer_.start();
        refresh();
    } else {
        timer_.stop();
    }
    emit changed();
}

void IdleLockClient::unavailable()
{
    available_ = false;
    status_ = QStringLiteral("shell-stopped");
    text_ = tr("Automatic-locking runtime is unavailable. Saving preferences does not start the shell.");
    emit changed();
}

void IdleLockClient::refresh()
{
    if (refreshing_)
        return;
    refreshing_ = true;
    const auto generation = generation_;
    const auto serial = ++serial_;
    auto message = QDBusMessage::createMethodCall(service, path, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
    message.setArguments({interface, QStringLiteral("SnapshotJson")});
    message.setAutoStartService(false);
    auto *watcher = new QDBusPendingCallWatcher(connection_.asyncCall(message, 1500), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, generation, serial] {
        const QDBusReply<QDBusVariant> reply(watcher->reply());
        watcher->deleteLater();
        if (generation != generation_ || serial != serial_)
            return;
        refreshing_ = false;
        if (!reply.isValid() || reply.value().variant().metaType().id() != QMetaType::QString) {
            unavailable();
            return;
        }
        snapshotChanged(reply.value().variant().toString());
    });
}

void IdleLockClient::snapshotChanged(const QString &json)
{
    ++serial_;
    refreshing_ = false;
    const auto bytes = json.size() <= 4096 ? json.toUtf8() : QByteArray{};
    const auto parsed = Components::parseStrictJsonObject(bytes, {.maximumBytes = 4096, .maximumDepth = 2});
    const auto object = parsed ? *parsed.value : QJsonObject{};
    static const QStringList statuses{QStringLiteral("off"), QStringLiteral("shell-stopped"), QStringLiteral("starting"),
        QStringLiteral("running"), QStringLiteral("external-owner"), QStringLiteral("failed"), QStringLiteral("unavailable")};
    const auto message = object.value(QStringLiteral("message")).toString();
    bool valid = parsed && QString::fromUtf8(bytes) == json && object.size() == 3
        && object.value(QStringLiteral("version")) == QJsonValue(1)
        && statuses.contains(object.value(QStringLiteral("status")).toString())
        && object.value(QStringLiteral("message")).isString() && message.size() <= 1024;
    for (const auto character : message)
        valid = valid && character.isPrint();
    if (!valid) {
        available_ = false;
        status_ = QStringLiteral("unavailable");
        text_ = tr("Automatic-locking runtime returned an unsupported status. Saved preferences are unchanged.");
    } else {
        available_ = true;
        status_ = object.value(QStringLiteral("status")).toString();
        text_ = message;
        if (status_ == u"running" || status_ == u"off" || status_ == u"shell-stopped")
            error_.clear();
    }
    emit changed();
}

void IdleLockClient::retry()
{
    if (pending_ || !available_)
        return;
    pending_ = true;
    error_.clear();
    emit changed();
    const auto generation = generation_;
    auto message = QDBusMessage::createMethodCall(service, path, interface, QStringLiteral("Retry"));
    message.setAutoStartService(false);
    auto *watcher = new QDBusPendingCallWatcher(connection_.asyncCall(message, 1500), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, generation] {
        const auto reply = watcher->reply();
        watcher->deleteLater();
        if (generation != generation_)
            return;
        pending_ = false;
        if (reply.type() == QDBusMessage::ErrorMessage || !reply.arguments().isEmpty())
            error_ = tr("The automatic-locking retry could not be confirmed. Saved preferences are unchanged.");
        emit changed();
        refresh();
    });
}

} // namespace HyprShelld
