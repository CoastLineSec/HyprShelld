#include "tray_client.h"

#include <QDBusArgument>
#include <QDBusConnectionInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QRegularExpression>
#include <QSet>
#include <QUuid>
#include <QtEndian>

namespace HyprShelld {
namespace {
const QString server = QStringLiteral("org.hyprshelld.Tray1");
const QString path = QStringLiteral("/org/hyprshelld/Tray1");
const QString renderer = QStringLiteral("org.hyprshelld.TrayRenderer1");

QDBusMessage request(const QString &owner, const QString &method, const QVariantList &args = {})
{
    auto call = QDBusMessage::createMethodCall(owner, path, server, method);
    call.setAutoStartService(false);
    call.setArguments(args);
    return call;
}

template<typename T>
bool unpack(const QVariant &value, const QString &signature, T &result)
{
    if (value.metaType() == QMetaType::fromType<T>()) {
        result = value.value<T>();
        return true;
    }
    if (value.metaType() != QMetaType::fromType<QDBusArgument>())
        return false;
    const auto argument = value.value<QDBusArgument>();
    if (argument.currentSignature() != signature)
        return false;
    result = qdbus_cast<T>(argument);
    return true;
}

bool text(const QVariant &value, qsizetype limit)
{
    return value.metaType().id() == QMetaType::QString && value.toString().size() <= limit;
}

QString iconSource(const QByteArray &png)
{
    // The only allowed inline image is a small PNG produced by the host.
    if (png.size() < 33 || png.size() > 65536
        || !png.startsWith(QByteArrayLiteral("\x89PNG\r\n\x1a\n\0\0\0\rIHDR")))
        return {};
    const auto width = qFromBigEndian<quint32>(png.constData() + 16);
    const auto height = qFromBigEndian<quint32>(png.constData() + 20);
    if (!width || width > 96 || !height || height > 96)
        return {};
    return QStringLiteral("data:image/png;base64,") + QString::fromLatin1(png.toBase64());
}

bool decodeItems(const QVariantMap &snapshot, QVariantList &items)
{
    if (snapshot.size() > 128)
        return false;
    items.resize(snapshot.size());
    static const QRegularExpression iconPattern(QStringLiteral(R"(\A[A-Za-z0-9_+-][A-Za-z0-9_+.-]{0,254}\z)"));
    for (auto it = snapshot.cbegin(); it != snapshot.cend(); ++it) {
        QVariantMap row;
        if (it.key().isEmpty() || it.key().size() > 128
            || !unpack(it.value(), QStringLiteral("a{sv}"), row) || row.size() != 9
            || row.value("Position").metaType().id() != QMetaType::Int
            || !text(row.value("Id"), 256) || row.value("Id").toString().isEmpty()
            || !text(row.value("Title"), 512) || !text(row.value("ToolTip"), 1024)
            || !text(row.value("IconName"), 255) || !text(row.value("Status"), 32)
            || row.value("IconPng").metaType().id() != QMetaType::QByteArray
            || row.value("HasMenu").metaType().id() != QMetaType::Bool
            || row.value("ItemIsMenu").metaType().id() != QMetaType::Bool)
            return false;
        const auto position = row.value("Position").toInt();
        const auto status = row.value("Status").toString();
        if (position < 0 || position >= items.size() || items.at(position).isValid()
            || (status != "Active" && status != "Passive" && status != "NeedsAttention"))
            return false;
        const auto icon = row.value("IconName").toString();
        items[position] = QVariantMap{
            {"token", it.key()}, {"id", row.value("Id")}, {"title", row.value("Title")},
            {"toolTip", row.value("ToolTip")}, {"status", status},
            {"menuOnly", row.value("ItemIsMenu")}, {"hasMenu", row.value("HasMenu")},
            {"iconName", iconPattern.match(icon).hasMatch() ? icon : QString{}},
            {"iconSource", iconSource(row.value("IconPng").toByteArray())}
        };
    }
    return true;
}

bool decodeMenu(const QVariantMap &page, QVariantList &entries)
{
    QVariantList rows;
    if (page.size() != 2 || !text(page.value("Revision"), 128) || page.value("Revision").toString().isEmpty()
        || !unpack(page.value("Entries"), QStringLiteral("av"), rows) || rows.size() > 128)
        return false;
    QSet<int> ids;
    for (const auto &value : rows) {
        QVariantMap row;
        if (!unpack(value, QStringLiteral("a{sv}"), row) || row.size() != 7
            || row.value("Id").metaType().id() != QMetaType::Int || !text(row.value("Label"), 512)
            || row.value("Enabled").metaType().id() != QMetaType::Bool
            || row.value("Separator").metaType().id() != QMetaType::Bool
            || row.value("HasChildren").metaType().id() != QMetaType::Bool
            || !text(row.value("ToggleType"), 16)
            || row.value("ToggleState").metaType().id() != QMetaType::Int)
            return false;
        const int id = row.value("Id").toInt();
        const int state = row.value("ToggleState").toInt();
        const auto toggle = row.value("ToggleType").toString();
        if (id == 0 || ids.contains(id) || state < -1 || state > 1
            || (!toggle.isEmpty() && toggle != "checkmark" && toggle != "radio"))
            return false;
        ids.insert(id);
        entries.append(QVariantMap{
            {"id", id}, {"label", row.value("Label")}, {"enabled", row.value("Enabled")},
            {"separator", row.value("Separator")}, {"hasChildren", row.value("HasChildren")},
            {"toggleType", toggle}, {"toggleState", state}
        });
    }
    return true;
}
} // namespace

TrayClient::TrayClient(QObject *parent) : QObject(parent)
{
    names_.setWatchedServices({renderer, server});
    connect(&names_, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &name, const QString &oldOwner, const QString &) {
                // A service can lose and reclaim its name on the same connection
                // before we query the bus. Never carry replies across that gap.
                if (!oldOwner.isEmpty() && ((name == server && oldOwner == owner_)
                        || (name == renderer && oldOwner == bus_.baseService())))
                    changeOwner({});
                synchronize();
            });
    retry_.setSingleShot(true);
    retry_.setInterval(1500);
    connect(&retry_, &QTimer::timeout, this, &TrayClient::synchronize);
    refreshMenu_.setSingleShot(true);
    refreshMenu_.setInterval(80);
    connect(&refreshMenu_, &QTimer::timeout, this, &TrayClient::fetchMenu);
}

TrayClient::~TrayClient()
{
    release();
}

void TrayClient::setEnabled(bool enabled)
{
    if (enabled == enabled_)
        return;
    enabled_ = enabled;
    if (enabled)
        synchronize();
    else {
        retry_.stop();
        release();
        changeOwner({});
    }
    emit enabledChanged();
}

void TrayClient::release()
{
    if (bus_.name().isEmpty())
        return;
    names_.setConnection(QDBusConnection(QString{}));
    if (bus_.isConnected())
        bus_.unregisterService(renderer);
    QDBusConnection::disconnectFromBus(bus_.name());
    bus_ = QDBusConnection(QString{});
}

void TrayClient::synchronize()
{
    if (!enabled_)
        return;
    retry_.stop();
    if (!bus_.isConnected()) {
        changeOwner({});
        release();
        if (qEnvironmentVariableIsEmpty("DBUS_SESSION_BUS_ADDRESS"))
            return;
        bus_ = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QUuid::createUuid().toString());
        if (!bus_.isConnected()
            || !bus_.connect({}, path, server, QStringLiteral("ItemsChanged"),
                             this, SLOT(receiveItemsChanged(QDBusMessage)))
            || !bus_.connect({}, path, server, QStringLiteral("MenuChanged"),
                             this, SLOT(receiveMenuChanged(QString,QDBusMessage)))
            || !bus_.connect({}, QStringLiteral("/org/freedesktop/DBus/Local"),
                             QStringLiteral("org.freedesktop.DBus.Local"), QStringLiteral("Disconnected"),
                             this, SLOT(synchronize()))) {
            release();
            retry_.start();
            return;
        }
        names_.setConnection(bus_);
    }

    // Watch before acquiring the lease so neither a concurrent owner nor a new
    // host can be missed. Never queue behind or displace another renderer.
    auto *dbus = bus_.interface();
    const auto holder = dbus->serviceOwner(renderer).value();
    if (holder != bus_.baseService()) {
        changeOwner({});
        if (!holder.isEmpty())
            return;
        using Interface = QDBusConnectionInterface;
        const auto result = dbus->registerService(renderer, Interface::DontQueueService,
                                                   Interface::DontAllowReplacement);
        if (!result.isValid() || result.value() != Interface::ServiceRegistered) {
            retry_.start();
            return;
        }
    }
    changeOwner(dbus->serviceOwner(server).value());
    if (!owner_.isEmpty() && !reading_ && !available_)
        fetchItems();
}

void TrayClient::changeOwner(const QString &owner)
{
    if (owner == owner_)
        return;
    ++session_;
    owner_ = owner;
    reading_ = false;
    dirty_ = false;
    updateItems({}, false);
}

void TrayClient::receiveItemsChanged(const QDBusMessage &signal)
{
    if (!owner_.isEmpty() && signal.service() == owner_)
        fetchItems();
}

void TrayClient::fetchItems()
{
    if (reading_) {
        dirty_ = true;
        return;
    }
    reading_ = true;
    auto *read = new QDBusPendingCallWatcher(bus_.asyncCall(request(owner_, "GetItems"), 3000), this);
    connect(read, &QDBusPendingCallWatcher::finished, this, [this, read, session = session_] {
        read->deleteLater();
        if (session != session_)
            return;
        reading_ = false;
        if (dirty_) {
            dirty_ = false;
            fetchItems();
            return;
        }
        const QDBusPendingReply<QVariantMap> reply = *read;
        QVariantList items;
        if (reply.isError() || !decodeItems(reply.value(), items)) {
            updateItems({}, false);
            retry_.start();
            return;
        }
        updateItems(std::move(items), true);
    });
}

void TrayClient::updateItems(QVariantList items, bool available)
{
    const bool changed = items_ != items;
    const bool availabilityChanged = available_ != available;
    available_ = available;
    items_ = std::move(items);
    if (!menuToken_.isEmpty() && !item(menuToken_).value("hasMenu").toBool())
        closeMenu();
    if (changed)
        emit itemsChanged();
    if (availabilityChanged)
        emit availableChanged();
}

QVariantMap TrayClient::item(const QString &token) const
{
    for (const auto &value : items_) {
        const auto row = value.toMap();
        if (row.value("token").toString() == token)
            return row;
    }
    return {};
}

bool TrayClient::send(const QString &method, const QVariantList &args)
{
    return available_ && !owner_.isEmpty() && bus_.send(request(owner_, method, args));
}

bool TrayClient::activate(const QString &token, int x, int y)
{
    const auto row = item(token);
    return !row.isEmpty() && !row.value("menuOnly").toBool() && send("Activate", {token, x, y});
}

bool TrayClient::contextMenu(const QString &token, int x, int y)
{
    const auto row = item(token);
    return !row.isEmpty() && !row.value("hasMenu").toBool() && send("ContextMenu", {token, x, y});
}

bool TrayClient::openMenu(const QString &token)
{
    if (!item(token).value("hasMenu").toBool())
        return false;
    menuToken_ = token;
    parents_ = {0};
    fetchMenu();
    return true;
}

void TrayClient::closeMenu()
{
    if (menuToken_.isEmpty())
        return;
    ++menuRequest_;
    refreshMenu_.stop();
    menuToken_.clear();
    parents_.clear();
    revision_.clear();
    entries_.clear();
    menuError_.clear();
    menuBusy_ = false;
    emit menuChanged();
}

void TrayClient::receiveMenuChanged(const QString &token, const QDBusMessage &signal)
{
    if (token.isEmpty() || token != menuToken_ || signal.service() != owner_)
        return;
    // Invalidate the click target immediately and combine a burst of changes.
    ++menuRequest_;
    revision_.clear();
    if (!refreshMenu_.isActive())
        refreshMenu_.start();
    if (!menuBusy_) {
        menuBusy_ = true;
        menuError_.clear();
        emit menuChanged();
    }
}

void TrayClient::fetchMenu()
{
    if (menuToken_.isEmpty())
        return;
    refreshMenu_.stop();
    const auto serial = ++menuRequest_;
    menuBusy_ = true;
    entries_.clear();
    revision_.clear();
    menuError_.clear();

    const auto call = request(owner_, QStringLiteral("GetMenu"), {menuToken_, parents_.constLast()});
    auto *read = new QDBusPendingCallWatcher(bus_.asyncCall(call, 5000), this);
    connect(read, &QDBusPendingCallWatcher::finished, this, [this, read, serial] {
        read->deleteLater();
        if (serial != menuRequest_)
            return;
        menuBusy_ = false;
        const QDBusPendingReply<QVariantMap> reply = *read;
        QVariantList entries;
        if (reply.isError() || !decodeMenu(reply.value(), entries)) {
            menuError_ = tr("The application menu is unavailable.");
        } else {
            revision_ = reply.value().value("Revision").toString();
            entries_ = std::move(entries);
        }
        emit menuChanged();
    });
    emit menuChanged();
}

QVariantMap TrayClient::entry(int id) const
{
    if (menuBusy_ || revision_.isEmpty())
        return {};
    for (const auto &value : entries_) {
        const auto row = value.toMap();
        if (row.value("id").toInt() == id && row.value("enabled").toBool()
            && !row.value("separator").toBool())
            return row;
    }
    return {};
}

bool TrayClient::enterSubmenu(int id)
{
    if (parents_.size() >= 16 || parents_.contains(id) || !entry(id).value("hasChildren").toBool())
        return false;
    parents_.append(id);
    fetchMenu();
    return true;
}

bool TrayClient::back()
{
    if (!menuCanGoBack())
        return false;
    parents_.removeLast();
    fetchMenu();
    return true;
}

bool TrayClient::trigger(int id)
{
    const auto row = entry(id);
    if (row.isEmpty() || row.value("hasChildren").toBool()
        || !send("ActivateMenuItem", {menuToken_, revision_, id}))
        return false;
    closeMenu();
    return true;
}

} // namespace HyprShelld
