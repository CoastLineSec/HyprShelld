#include "tray_item.h"

#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QRegularExpression>
#include <QUuid>

namespace HyprShelld {
namespace {
const QString itemInterface = QStringLiteral("org.kde.StatusNotifierItem");
const QString properties = QStringLiteral("org.freedesktop.DBus.Properties");

QString text(const QVariantMap &values, const QString &key, int limit)
{
    const auto value = values.value(key);
    if (value.metaType().id() != QMetaType::QString)
        return {};
    return value.toString().left(limit).simplified();
}

QVariantMap metadata(const QVariantMap &values)
{
    const auto id = text(values, QStringLiteral("Id"), 256);
    if (id.isEmpty())
        return {};

    // A name is a theme lookup, never an application-supplied file or URL.
    static const QRegularExpression iconPattern(QStringLiteral(R"(\A[A-Za-z0-9_+.-]{1,255}\z)"));
    auto icon = text(values, QStringLiteral("IconName"), 256);
    if (icon.startsWith('.') || !iconPattern.match(icon).hasMatch())
        icon.clear();
    auto status = text(values, QStringLiteral("Status"), 32);
    if (status != QStringLiteral("NeedsAttention") && status != QStringLiteral("Passive"))
        status = QStringLiteral("Active");
    const auto onlyMenu = values.value(QStringLiteral("ItemIsMenu"));
    return {
        {QStringLiteral("Id"), id},
        {QStringLiteral("Title"), text(values, QStringLiteral("Title"), 512)},
        {QStringLiteral("IconName"), icon},
        {QStringLiteral("Status"), status},
        {QStringLiteral("ItemIsMenu"), onlyMenu.metaType().id() == QMetaType::Bool && onlyMenu.toBool()}
    };
}
} // namespace

TrayItem::TrayItem(const QDBusConnection &bus, QString serviceName, QString objectPath,
                   QString uniqueOwner, QObject *parent)
    : QObject(parent)
    , service(std::move(serviceName))
    , path(std::move(objectPath))
    , owner(std::move(uniqueOwner))
    , token(QUuid::createUuid().toString(QUuid::WithoutBraces))
    , bus_(bus)
    , ownerWatch_(service, bus_, QDBusServiceWatcher::WatchForOwnerChange)
{
    connect(&ownerWatch_, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &old, const QString &) {
                if (old == owner)
                    emit expired();
            });
    debounce_.setSingleShot(true);
    debounce_.setInterval(75);
    connect(&debounce_, &QTimer::timeout, this, &TrayItem::refresh);
}

bool TrayItem::current() const
{
    return bus_.interface()->serviceOwner(service).value() == owner;
}

void TrayItem::start()
{
    // Subscribe before the first read so an update during GetAll isn't lost.
    for (const auto &name : {QStringLiteral("NewTitle"), QStringLiteral("NewIcon"),
                             QStringLiteral("NewStatus"), QStringLiteral("NewAttentionIcon")}) {
        bus_.connect(owner, path, itemInterface, name, this, SLOT(invalidate()));
    }
    bus_.connect(owner, path, properties, QStringLiteral("PropertiesChanged"),
                 this, SLOT(propertiesChanged(QString)));
    if (!current()) {
        emit expired();
        return;
    }
    refresh();
}

void TrayItem::propertiesChanged(const QString &interface)
{
    if (interface == itemInterface)
        invalidate();
}

void TrayItem::reregister()
{
    // The owner can recreate its object at the same path with different actions.
    ++registrationVersion_;
    invalidate();
}

void TrayItem::invalidate()
{
    if (pending_)
        dirty_ = true;
    else if (!debounce_.isActive())
        debounce_.start();
}

void TrayItem::refresh()
{
    auto call = QDBusMessage::createMethodCall(owner, path, properties, QStringLiteral("GetAll"));
    call.setAutoStartService(false);
    call << itemInterface;
    pending_ = true;
    auto *read = new QDBusPendingCallWatcher(bus_.asyncCall(call, 2000), this);
    connect(read, &QDBusPendingCallWatcher::finished, this, [this, read, version = registrationVersion_] {
        const QDBusPendingReply<QVariantMap> reply = *read;
        read->deleteLater();
        pending_ = false;
        if (version != registrationVersion_) {
            dirty_ = false;
            invalidate();
            return;
        }
        const auto next = reply.isError() ? QVariantMap{} : metadata(reply.value());
        if (next.isEmpty()) {
            if (validatedVersion_ != version || reply.error().type() == QDBusError::UnknownObject) {
                emit expired();
                return;
            }
        } else {
            validatedVersion_ = version;
            if (next != data_) {
                const bool first = !ready();
                data_ = next;
                emit changed(first);
            }
        }
        if (dirty_) {
            dirty_ = false;
            invalidate();
        }
    });
}

bool TrayItem::activate(int x, int y) const
{
    if (validatedVersion_ != registrationVersion_ || !current()
        || data_.value(QStringLiteral("ItemIsMenu")).toBool())
        return false;
    // Never route a queued click to a replacement owner of a well-known name.
    auto call = QDBusMessage::createMethodCall(owner, path, itemInterface, QStringLiteral("Activate"));
    call.setAutoStartService(false);
    call << x << y;
    return bus_.send(call);
}
} // namespace HyprShelld
