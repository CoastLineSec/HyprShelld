#include "notification_banner_client.h"
#include "notificationd/banner_protocol.h"

#include <QDBusConnectionInterface>
#include <QDBusPendingCall>
#include <QDBusServiceWatcher>
#include <QUuid>

namespace HyprShelld {

NotificationBannerClient::NotificationBannerClient(QObject *parent) : NotificationItemModel(parent), history_(this)
{
    connect(this, &QAbstractItemModel::rowsInserted, this, &NotificationBannerClient::activeCountChanged);
    connect(this, &QAbstractItemModel::rowsRemoved, this, &NotificationBannerClient::activeCountChanged);
    connect(this, &QAbstractItemModel::modelReset, this, &NotificationBannerClient::activeCountChanged);
    connect(&history_, &QAbstractItemModel::rowsInserted, this, &NotificationBannerClient::historyCountChanged);
    connect(&history_, &QAbstractItemModel::rowsRemoved, this, &NotificationBannerClient::historyCountChanged);
    connect(&history_, &QAbstractItemModel::modelReset, this, &NotificationBannerClient::historyCountChanged);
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
                    requestSnapshot();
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
                        BannerProtocol::snapshotStarted, this, SLOT(startSnapshot(QString,QDBusMessage)))
        && bus_.connect(BannerProtocol::server, BannerProtocol::path, BannerProtocol::renderer,
                        BannerProtocol::snapshotReady, this, SLOT(finishSnapshot(QString,QDBusMessage)))
        && bus_.connect(BannerProtocol::server, BannerProtocol::path, BannerProtocol::renderer,
                        BannerProtocol::historyPolicy, this, SLOT(receiveHistoryPolicy(bool,QDBusMessage)))
        && bus_.connect(BannerProtocol::server, BannerProtocol::path, BannerProtocol::renderer,
                        BannerProtocol::historyAdded, this, SLOT(receiveHistoryItem(uint,QString,QString,QString,QDBusMessage)))
        && bus_.connect(BannerProtocol::server, BannerProtocol::path, BannerProtocol::renderer,
                        BannerProtocol::historyRemoved, this, SLOT(removeHistoryItem(uint,QDBusMessage)))
        && bus_.connect(BannerProtocol::server, BannerProtocol::path, BannerProtocol::renderer,
                        BannerProtocol::historyCleared, this, SLOT(receiveHistoryClear(QDBusMessage)))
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
        requestSnapshot();
    } else if (!enabled) {
        const bool release = ownsRenderer_;
        ownsRenderer_ = false;
        clear();
        if (release && bus_.isConnected())
            bus_.unregisterService(BannerProtocol::renderer);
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
    if (available_ && fromServer(message))
        update(id, app, summary, body);
}

void NotificationBannerClient::requestSnapshot()
{
    if (!ownsRenderer_ || owner_.isEmpty())
        return;
    // On the same bus connection, signals may still be queued from before lock.
    // The daemon sends this subscription's snapshot before its subsequent live updates.
    subscription_ = QUuid::createUuid().toString(QUuid::WithoutBraces);
    auto request = QDBusMessage::createMethodCall(owner_, BannerProtocol::controlPath,
                                                  BannerProtocol::control, BannerProtocol::requestSnapshot);
    request.setAutoStartService(false);
    request << subscription_;
    bus_.asyncCall(request);
}

bool NotificationBannerClient::accepts(const QDBusMessage &message) const
{
    return (receivingSnapshot_ || available_) && fromServer(message);
}

bool NotificationBannerClient::fromServer(const QDBusMessage &message) const
{
    return ownsRenderer_ && !owner_.isEmpty() && message.service() == owner_;
}

int NotificationItemModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(entries_.size());
}

QVariant NotificationItemModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.column() != 0 || index.row() < 0 || index.row() >= entries_.size())
        return {};
    const auto &entry = entries_.at(index.row());
    switch (role) {
    case EntryId: return entry.id;
    case EntryKey: return entry.key;
    case EntryAppName: return entry.app;
    case EntrySummary: return entry.summary;
    case EntryBody: return entry.body;
    default: return {};
    }
}

QHash<int, QByteArray> NotificationItemModel::roleNames() const
{
    return {{EntryId, "entryId"}, {EntryKey, "entryKey"}, {EntryAppName, "entryAppName"},
            {EntrySummary, "entrySummary"}, {EntryBody, "entryBody"}};
}

int NotificationItemModel::rowForId(quint32 id) const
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
    if (accepts(message) && id)
        upsert(id, keyForId(id), app, summary, body);
}

void NotificationItemModel::upsert(quint32 id, const QString &key, const QString &app,
                                   const QString &summary, const QString &body)
{
    const int row = rowForId(id);
    if (row >= 0) {
        entries_[row] = {id, key, app, summary, body};
        emit dataChanged(index(row), index(row), {EntryAppName, EntrySummary, EntryBody});
        return;
    }
    beginInsertRows({}, 0, 0);
    entries_.prepend({id, key, app, summary, body});
    endInsertRows();
}

void NotificationBannerClient::removeItem(quint32 id, const QDBusMessage &message)
{
    if (accepts(message))
        remove(id);
}

void NotificationItemModel::remove(quint32 id)
{
    const int row = rowForId(id);
    if (row < 0)
        return;
    beginRemoveRows({}, row, row);
    entries_.removeAt(row);
    endRemoveRows();
}

void NotificationBannerClient::clearHistory()
{
    if (!available_ || !historyEnabled_ || !ownsRenderer_)
        return;
    auto request = QDBusMessage::createMethodCall(owner_, BannerProtocol::controlPath,
                                                  BannerProtocol::control, BannerProtocol::clearHistory);
    request.setAutoStartService(false);
    bus_.asyncCall(request);
}

void NotificationBannerClient::setHistoryEnabled(bool enabled)
{
    if (historyEnabled_ == enabled)
        return;
    historyEnabled_ = enabled;
    if (!enabled)
        history_.resetEntries();
    emit historyEnabledChanged();
}

void NotificationBannerClient::receiveHistoryPolicy(bool enabled, const QDBusMessage &message)
{
    if (accepts(message))
        setHistoryEnabled(enabled);
}

void NotificationBannerClient::receiveHistoryItem(quint32 id, const QString &app, const QString &summary,
                                                 const QString &body, const QDBusMessage &message)
{
    if (accepts(message) && historyEnabled_ && id)
        history_.upsert(id, keyForId(id), app, summary, body);
}

void NotificationBannerClient::removeHistoryItem(quint32 id, const QDBusMessage &message)
{
    if (accepts(message))
        history_.remove(id);
}

void NotificationBannerClient::receiveHistoryClear(const QDBusMessage &message)
{
    if (accepts(message))
        history_.resetEntries();
}

void NotificationBannerClient::startSnapshot(const QString &subscription, const QDBusMessage &message)
{
    if (!fromServer(message) || subscription_.isEmpty() || subscription != subscription_ || available_)
        return;
    clearEntries();
    receivingSnapshot_ = true;
}

void NotificationBannerClient::finishSnapshot(const QString &subscription, const QDBusMessage &message)
{
    if (!receivingSnapshot_ || !fromServer(message) || subscription != subscription_)
        return;
    receivingSnapshot_ = false;
    available_ = true;
    emit availableChanged();
}

void NotificationBannerClient::clearEntries()
{
    if (available_) {
        available_ = false;
        emit availableChanged();
    }
    setHistoryEnabled(false);
    resetEntries();
}

void NotificationItemModel::resetEntries()
{
    if (entries_.isEmpty())
        return;
    beginResetModel();
    entries_.clear();
    endResetModel();
}

void NotificationBannerClient::clear()
{
    receivingSnapshot_ = false;
    subscription_.clear();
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
