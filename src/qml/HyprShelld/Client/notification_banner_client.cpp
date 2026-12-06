#include "notification_banner_client.h"
#include "notificationd/banner_protocol.h"

#include <QDBusConnectionInterface>
#include <QDBusPendingCall>
#include <QDBusServiceWatcher>
#include <QUuid>

namespace HyprShelld {

NotificationBannerClient::NotificationBannerClient(QObject *parent) : QAbstractListModel(parent)
{
    const auto address = qEnvironmentVariable("HYPRSHELLD_NOTIFICATION_BUS_ADDRESS");
    if (address.isEmpty())
        return;
    bus_ = QDBusConnection::connectToBus(address, QUuid::createUuid().toString());
    if (!bus_.isConnected())
        return;

    auto *watcher = new QDBusServiceWatcher(BannerProtocol::server, bus_,
                                            QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &, const QString &owner) {
                if (owner_ != owner) {
                    owner_ = owner;
                    clear();
                }
            });
    owner_ = bus_.interface()->serviceOwner(BannerProtocol::server).value();

    // Subscribe before acquiring the renderer name so its first snapshot cannot be missed.
    subscribed_ = bus_.connect(BannerProtocol::server, BannerProtocol::path, BannerProtocol::renderer,
                      BannerProtocol::changed, this, SLOT(receive(uint,QString,QString,QString,QDBusMessage)))
        && bus_.connect(BannerProtocol::server, BannerProtocol::path, BannerProtocol::renderer,
                        BannerProtocol::itemChanged, this, SLOT(receiveItem(uint,QString,QString,QString,QDBusMessage)))
        && bus_.connect(BannerProtocol::server, BannerProtocol::path, BannerProtocol::renderer,
                        BannerProtocol::itemRemoved, this, SLOT(removeItem(uint,QDBusMessage)))
        && bus_.connect(BannerProtocol::server, BannerProtocol::path, BannerProtocol::renderer,
                        BannerProtocol::snapshotStarted, this, SLOT(startSnapshot(QDBusMessage)))
        && bus_.connect(BannerProtocol::server, BannerProtocol::path, BannerProtocol::renderer,
                        BannerProtocol::snapshotReady, this, SLOT(finishSnapshot(QDBusMessage)))
        && bus_.connect({}, QStringLiteral("/org/freedesktop/DBus/Local"),
                         QStringLiteral("org.freedesktop.DBus.Local"), QStringLiteral("Disconnected"),
                         this, SLOT(clear()));
}

void NotificationBannerClient::setEnabled(bool enabled)
{
    if (enabled_ == enabled)
        return;
    enabled_ = enabled;
    if (enabled && subscribed_ && bus_.isConnected()) {
        const auto reply = bus_.interface()->registerService(BannerProtocol::renderer,
            QDBusConnectionInterface::DontQueueService, QDBusConnectionInterface::DontAllowReplacement);
        ownsRenderer_ = reply.isValid() && reply.value() == QDBusConnectionInterface::ServiceRegistered;
    } else if (!enabled) {
        if (ownsRenderer_ && bus_.isConnected())
            bus_.unregisterService(BannerProtocol::renderer);
        ownsRenderer_ = false;
        clear();
    }
    emit enabledChanged();
}

NotificationBannerClient::~NotificationBannerClient()
{
    if (ownsRenderer_ && bus_.isConnected())
        bus_.unregisterService(BannerProtocol::renderer);
    if (!bus_.name().isEmpty())
        QDBusConnection::disconnectFromBus(bus_.name());
}

void NotificationBannerClient::receive(quint32 id, const QString &app, const QString &summary,
                                       const QString &body, const QDBusMessage &message)
{
    if (accepts(message))
        update(id, app, summary, body);
}

bool NotificationBannerClient::accepts(const QDBusMessage &message) const
{
    return ownsRenderer_ && !owner_.isEmpty() && message.service() == owner_;
}

int NotificationBannerClient::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : activeCount();
}

QVariant NotificationBannerClient::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.column() != 0 || index.row() < 0 || index.row() >= entries_.size())
        return {};
    const auto &entry = entries_.at(index.row());
    switch (role) {
    case EntryId: return entry.id;
    case EntryKey: return keyForId(entry.id);
    case EntryAppName: return entry.app;
    case EntrySummary: return entry.summary;
    case EntryBody: return entry.body;
    default: return {};
    }
}

QHash<int, QByteArray> NotificationBannerClient::roleNames() const
{
    return {{EntryId, "entryId"}, {EntryKey, "entryKey"}, {EntryAppName, "entryAppName"},
            {EntrySummary, "entrySummary"}, {EntryBody, "entryBody"}};
}

int NotificationBannerClient::rowForId(quint32 id) const
{
    for (int row = 0; row < entries_.size(); ++row) {
        if (entries_.at(row).id == id)
            return row;
    }
    return -1;
}

QString NotificationBannerClient::keyForId(quint32 id) const
{
    return owner_ + QLatin1Char('/') + QString::number(id);
}

void NotificationBannerClient::dismissNotification(const QString &entryKey)
{
    if (!available_ || !ownsRenderer_)
        return;
    const auto id = entryKey.section(QLatin1Char('/'), -1).toUInt();
    if (entryKey != keyForId(id) || rowForId(id) < 0)
        return;
    // The unique destination and key bind this click to the server that created the row.
    auto request = QDBusMessage::createMethodCall(owner_, BannerProtocol::controlPath,
                                                  BannerProtocol::control, BannerProtocol::dismiss);
    request.setAutoStartService(false);
    request << id;
    bus_.asyncCall(request);
}

void NotificationBannerClient::receiveItem(quint32 id, const QString &app, const QString &summary,
                                          const QString &body, const QDBusMessage &message)
{
    if (!accepts(message) || !id)
        return;
    const int row = rowForId(id);
    if (row >= 0) {
        entries_[row] = {id, app, summary, body};
        emit dataChanged(index(row), index(row), {EntryAppName, EntrySummary, EntryBody});
        return;
    }
    beginInsertRows({}, 0, 0);
    entries_.prepend({id, app, summary, body});
    endInsertRows();
    emit activeCountChanged();
}

void NotificationBannerClient::removeItem(quint32 id, const QDBusMessage &message)
{
    if (!accepts(message))
        return;
    const int row = rowForId(id);
    if (row < 0)
        return;
    beginRemoveRows({}, row, row);
    entries_.removeAt(row);
    endRemoveRows();
    emit activeCountChanged();
}

void NotificationBannerClient::startSnapshot(const QDBusMessage &message)
{
    if (accepts(message))
        clearEntries();
}

void NotificationBannerClient::finishSnapshot(const QDBusMessage &message)
{
    if (accepts(message) && !available_) {
        available_ = true;
        emit availableChanged();
    }
}

void NotificationBannerClient::clearEntries()
{
    if (available_) {
        available_ = false;
        emit availableChanged();
    }
    if (entries_.isEmpty())
        return;
    beginResetModel();
    entries_.clear();
    endResetModel();
    emit activeCountChanged();
}

void NotificationBannerClient::clear()
{
    clearEntries();
    update(0, {}, {}, {});
}

void NotificationBannerClient::update(quint32 id, const QString &app, const QString &summary, const QString &body)
{
    if (id_ == id && app_ == app && summary_ == summary && body_ == body)
        return;
    id_ = id;
    app_ = app;
    summary_ = summary;
    body_ = body;
    emit changed();
}

} // namespace HyprShelld
