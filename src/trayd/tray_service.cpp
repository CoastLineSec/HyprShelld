#include "tray_service.h"
#include "tray_item.h"

#include <QCoreApplication>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QTimer>

namespace HyprShelld {
namespace {
const QString renderer = QStringLiteral("org.hyprshelld.TrayRenderer1");
const QString tray = QStringLiteral("org.hyprshelld.Tray1");
const QString path = QStringLiteral("/org/hyprshelld/Tray1");
}

TrayService::TrayService(const QDBusConnection &bus)
    : bus_(bus)
    , rendererWatch_(renderer, bus, QDBusServiceWatcher::WatchForOwnerChange)
    , watcher_(bus)
{
    connect(&rendererWatch_, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &, const QString &owner) {
                if (owner.isEmpty() && bus_.interface()->serviceOwner(renderer).value().isEmpty())
                    QCoreApplication::quit();
            });
    connect(&watcher_, &StatusNotifierWatcher::itemsChanged, this, &TrayService::ItemsChanged);
    connect(&watcher_, &StatusNotifierWatcher::menuChanged, this, [this](const QString &token) {
        auto update = QDBusMessage::createTargetedSignal(renderer, path, tray, QStringLiteral("MenuChanged"));
        update.setAutoStartService(false);
        update << token;
        bus_.send(update);
    });
}

bool TrayService::start()
{
    // A renderer can leave between the coordinator's job and Type=dbus readiness.
    if (!bus_.registerObject(path, this, QDBusConnection::ExportScriptableSlots
            | QDBusConnection::ExportScriptableSignals) || !bus_.registerService(tray))
        return false;
    if (bus_.interface()->serviceOwner(renderer).value().isEmpty()) {
        QTimer::singleShot(0, QCoreApplication::instance(), &QCoreApplication::quit);
        return true;
    }
    return watcher_.start();
}

bool TrayService::authorized()
{
    if (message().service() == bus_.interface()->serviceOwner(renderer).value())
        return true;
    sendErrorReply(QDBusError::AccessDenied, QStringLiteral("Only the current tray renderer may do this"));
    return false;
}

QVariantMap TrayService::GetItems()
{
    return authorized() ? watcher_.snapshot() : QVariantMap{};
}

TrayItem *TrayService::target(const QString &token)
{
    if (!authorized())
        return nullptr;
    auto *item = watcher_.item(token);
    if (!item)
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("Tray item no longer exists"));
    return item;
}

void TrayService::Activate(const QString &token, int x, int y)
{
    if (auto *item = target(token); item && !item->activate(x, y))
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("Tray item is unavailable for activation"));
}

void TrayService::ContextMenu(const QString &token, int x, int y)
{
    if (auto *item = target(token); item && !item->activate(x, y, true))
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("Tray item has no native context menu"));
}

QVariantMap TrayService::GetMenu(const QString &token, int parentId)
{
    if (auto *item = target(token)) {
        setDelayedReply(true);
        item->menu().open(parentId, [bus = bus_, request = message()](const QVariantMap &page) {
            if (!bus.isConnected())
                return;
            if (request.service() != bus.interface()->serviceOwner(renderer).value())
                bus.send(request.createErrorReply(QDBusError::AccessDenied, QStringLiteral("Renderer changed")));
            else if (page.isEmpty())
                bus.send(request.createErrorReply(QDBusError::Failed, QStringLiteral("Tray menu is unavailable")));
            else
                bus.send(request.createReply(QVariant::fromValue(page)));
        });
    }
    return {};
}

void TrayService::ActivateMenuItem(const QString &token, const QString &revision, int id)
{
    if (auto *item = target(token); item && !item->menu().activate(revision, id))
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("Tray menu action is no longer available"));
}
} // namespace HyprShelld
