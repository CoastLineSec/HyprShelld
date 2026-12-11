#include "tray_service.h"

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

void TrayService::Activate(const QString &token, int x, int y)
{
    if (authorized() && !watcher_.activate(token, x, y))
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("Tray item is unavailable for activation"));
}
} // namespace HyprShelld
