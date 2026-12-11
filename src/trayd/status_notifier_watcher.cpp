#include "status_notifier_watcher.h"
#include "tray_item.h"

#include <QCoreApplication>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QTimer>

#include <systemd/sd-bus.h>

namespace HyprShelld {
namespace {
const QString watcher = QStringLiteral("org.kde.StatusNotifierWatcher");
const QString watcherPath = QStringLiteral("/StatusNotifierWatcher");
const QString defaultPath = QStringLiteral("/StatusNotifierItem");
constexpr int maxItems = 128;
constexpr int maxPerOwner = 32;

bool validService(const QString &service)
{
    return service.size() <= 255 && sd_bus_service_name_is_valid(service.toUtf8().constData()) > 0;
}

QString canonical(const QString &registration)
{
    return registration.contains('/') ? registration : registration + defaultPath;
}
} // namespace

StatusNotifierWatcher::StatusNotifierWatcher(const QDBusConnection &bus, QObject *parent)
    : QObject(parent)
    , bus_(bus)
    , watcherWatch_(watcher, bus_, QDBusServiceWatcher::WatchForOwnerChange)
    , hostName_(QStringLiteral("org.kde.StatusNotifierHost-%1").arg(QCoreApplication::applicationPid()))
{
    connect(&watcherWatch_, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &, const QString &) {
                if (!selectWatcher())
                    QCoreApplication::exit(1);
            });
}

bool StatusNotifierWatcher::start()
{
    return bus_.registerService(hostName_) && selectWatcher();
}

bool StatusNotifierWatcher::selectWatcher()
{
    QString owner = bus_.interface()->serviceOwner(watcher).value();
    if (owner.isEmpty()) {
        // Do not queue for or replace a name already owned by another desktop.
        const auto result = bus_.interface()->registerService(watcher,
            QDBusConnectionInterface::DontQueueService, QDBusConnectionInterface::DontAllowReplacement);
        owner = result.isValid() && result.value() == QDBusConnectionInterface::ServiceRegistered
            ? bus_.baseService() : bus_.interface()->serviceOwner(watcher).value();
    }
    if (owner.isEmpty())
        return false;
    if (owner == watcherOwner_)
        return true;

    if (local()) {
        bus_.unregisterObject(watcherPath);
    } else if (!watcherOwner_.isEmpty()) {
        bus_.disconnect(watcherOwner_, watcherPath, watcher, QStringLiteral("StatusNotifierItemRegistered"),
                        this, SLOT(externalAdded(QString,QDBusMessage)));
        bus_.disconnect(watcherOwner_, watcherPath, watcher, QStringLiteral("StatusNotifierItemUnregistered"),
                        this, SLOT(externalRemoved(QString,QDBusMessage)));
    }
    ++generation_;
    reading_ = false;
    changedDuringRead_ = false;
    watcherOwner_ = owner;
    if (!items_.isEmpty()) {
        qDeleteAll(items_);
        items_.clear();
        emit itemsChanged();
    }
    if (local()) {
        return bus_.registerObject(watcherPath, this, QDBusConnection::ExportScriptableSlots
            | QDBusConnection::ExportScriptableSignals | QDBusConnection::ExportAllProperties);
    }
    if (!bus_.connect(owner, watcherPath, watcher, QStringLiteral("StatusNotifierItemRegistered"),
                      this, SLOT(externalAdded(QString,QDBusMessage)))
        || !bus_.connect(owner, watcherPath, watcher, QStringLiteral("StatusNotifierItemUnregistered"),
                         this, SLOT(externalRemoved(QString,QDBusMessage))))
        return false;
    followExternalWatcher();
    return true;
}

void StatusNotifierWatcher::followExternalWatcher()
{
    auto call = QDBusMessage::createMethodCall(watcherOwner_, watcherPath, watcher,
                                               QStringLiteral("RegisterStatusNotifierHost"));
    call.setAutoStartService(false);
    call << hostName_;
    auto *request = new QDBusPendingCallWatcher(bus_.asyncCall(call, 2000), this);
    connect(request, &QDBusPendingCallWatcher::finished, this,
            [this, request, generation = generation_] {
        request->deleteLater();
        if (generation != generation_)
            return;
        if (request->isError()) {
            // A desktop can take the bus name shortly before exporting its object.
            QTimer::singleShot(2000, this, [this, generation] {
                if (generation == generation_)
                    followExternalWatcher();
            });
            return;
        }
        readExternalItems();
    });
}

void StatusNotifierWatcher::readExternalItems()
{
    reading_ = true;
    changedDuringRead_ = false;
    auto call = QDBusMessage::createMethodCall(watcherOwner_, watcherPath,
        QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
    call.setAutoStartService(false);
    call << watcher << QStringLiteral("RegisteredStatusNotifierItems");
    auto *request = new QDBusPendingCallWatcher(bus_.asyncCall(call, 2000), this);
    connect(request, &QDBusPendingCallWatcher::finished, this,
            [this, request, generation = generation_] {
        const QDBusPendingReply<QDBusVariant> reply = *request;
        request->deleteLater();
        if (generation != generation_)
            return;
        reading_ = false;
        if (changedDuringRead_ || reply.isError()
            || reply.value().variant().metaType().id() != QMetaType::QStringList) {
            // Never revive an item removed while the snapshot was in flight.
            QTimer::singleShot(changedDuringRead_ ? 75 : 2000, this, [this, generation] {
                if (generation == generation_)
                    readExternalItems();
            });
            return;
        }
        const auto snapshot = reply.value().variant().toStringList();
        for (const auto &entry : snapshot.first(qMin(snapshot.size(), qsizetype(maxItems))))
            add(canonical(entry));
    });
}

void StatusNotifierWatcher::externalAdded(const QString &registration, const QDBusMessage &signal)
{
    if (signal.service() != watcherOwner_ || local())
        return;
    changedDuringRead_ = reading_;
    add(canonical(registration));
}

void StatusNotifierWatcher::externalRemoved(const QString &registration, const QDBusMessage &signal)
{
    if (signal.service() != watcherOwner_ || local())
        return;
    changedDuringRead_ = reading_;
    const auto key = canonical(registration);
    for (auto *item : std::as_const(items_)) {
        if (item->registration() == key) {
            remove(item);
            break;
        }
    }
}

void StatusNotifierWatcher::RegisterStatusNotifierHost(const QString &service)
{
    if (!local() || !validService(service)
        || bus_.interface()->serviceOwner(service).value() != message().service()) {
        sendErrorReply(QDBusError::AccessDenied, QStringLiteral("The host must own its service name"));
        return;
    }
    emit StatusNotifierHostRegistered();
}

void StatusNotifierWatcher::RegisterStatusNotifierItem(const QString &service)
{
    const auto sender = message().service();
    const bool isPath = service.startsWith('/');
    if (!isPath && !validService(service)) {
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("Invalid notification item service"));
        return;
    }
    if (!local() || !add(isPath ? sender + service : service + defaultPath, sender))
        sendErrorReply(QDBusError::AccessDenied, QStringLiteral("Cannot register this notification item"));
}

bool StatusNotifierWatcher::add(const QString &registration, const QString &requiredOwner)
{
    const auto slash = registration.indexOf('/');
    if (slash <= 0 || registration.size() > 1280)
        return false;
    const auto service = registration.left(slash);
    const auto path = registration.sliced(slash);
    if (!validService(service) || sd_bus_object_path_is_valid(path.toUtf8().constData()) <= 0)
        return false;
    const auto owner = bus_.interface()->serviceOwner(service).value();
    if (!owner.startsWith(':') || owner == bus_.baseService()
        || (!requiredOwner.isEmpty() && requiredOwner != owner))
        return false;
    int fromOwner = 0;
    for (auto *item : std::as_const(items_)) {
        if (item->owner == owner) {
            if (item->path == path) {
                item->reregister();
                return true;
            }
            ++fromOwner;
        }
    }
    if (items_.size() >= maxItems || fromOwner >= maxPerOwner)
        return false;

    auto *item = new TrayItem(bus_, service, path, owner, this);
    items_.append(item);
    connect(&item->menu(), &TrayMenu::changed, this, [this, item] {
        emit menuChanged(item->token);
    });
    connect(item, &TrayItem::expired, this, [this, item] { remove(item); });
    connect(item, &TrayItem::changed, this, [this, item](bool first) {
        if (first && local())
            emit StatusNotifierItemRegistered(item->registration());
        emit itemsChanged();
    });
    item->start();
    return true;
}

void StatusNotifierWatcher::remove(TrayItem *item)
{
    if (!items_.removeOne(item))
        return;
    item->disconnect(this);
    item->menu().disconnect(this);
    item->menu().setPath({});
    item->deleteLater();
    if (item->ready()) {
        if (local())
            emit StatusNotifierItemUnregistered(item->registration());
        emit itemsChanged();
    }
}

QStringList StatusNotifierWatcher::registrations() const
{
    QStringList result;
    for (const auto *item : items_) {
        if (item->ready())
            result.append(item->registration());
    }
    return result;
}

QVariantMap StatusNotifierWatcher::snapshot() const
{
    QVariantMap result;
    int position = 0;
    for (const auto *item : items_) {
        if (item->ready()) {
            auto data = item->data();
            data.insert(QStringLiteral("Position"), position++);
            result.insert(item->token, data);
        }
    }
    return result;
}

TrayItem *StatusNotifierWatcher::item(const QString &token) const
{
    for (auto *item : items_) {
        if (item->token == token && item->ready())
            return item;
    }
    return nullptr;
}
} // namespace HyprShelld
