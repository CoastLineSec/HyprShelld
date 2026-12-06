#include "history_preference.h"

#include <QDBusConnectionInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>

namespace HyprShelld {
namespace {
const QString configName = QStringLiteral("org.hyprshelld.Config1");
const QString configPath = QStringLiteral("/org/hyprshelld/Config1");
const QString propertiesInterface = QStringLiteral("org.freedesktop.DBus.Properties");
const QString historyProperty = QStringLiteral("NotificationHistoryEnabled");

bool enabledValue(const QVariant &value)
{
    return value.metaType().id() == QMetaType::Bool && value.toBool();
}
}

void HistoryPreference::watch()
{
    if (!bus_.isConnected()
        || !bus_.connect(configName, configPath, propertiesInterface, QStringLiteral("PropertiesChanged"),
                         this, SLOT(propertiesChanged(QString,QVariantMap,QStringList,QDBusMessage)))
        || !bus_.connect({}, QStringLiteral("/org/freedesktop/DBus/Local"), QStringLiteral("org.freedesktop.DBus.Local"),
                         QStringLiteral("Disconnected"), this, SLOT(disconnected())))
        return;

    auto *watcher = new QDBusServiceWatcher(configName, bus_, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &, const QString &owner) { setOwner(owner); });
    setOwner(bus_.interface()->serviceOwner(configName).value());
}

void HistoryPreference::disconnected()
{
    setOwner({});
}

void HistoryPreference::setOwner(const QString &owner)
{
    if (owner == owner_)
        return;
    owner_ = owner;
    ++generation_;
    emit enabledChanged(false);
    if (!owner_.isEmpty())
        readProperty();
}

void HistoryPreference::readProperty()
{
    auto request = QDBusMessage::createMethodCall(owner_, configPath, propertiesInterface, QStringLiteral("Get"));
    request.setAutoStartService(false);
    request << configName << historyProperty;
    const auto generation = generation_;
    auto *watcher = new QDBusPendingCallWatcher(bus_.asyncCall(request), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, generation, watcher] {
        const QDBusPendingReply<QDBusVariant> reply = *watcher;
        watcher->deleteLater();
        // A newer change, invalidation, or owner transition supersedes this read.
        if (generation == generation_)
            emit enabledChanged(reply.isValid() && enabledValue(reply.value().variant()));
    });
}

void HistoryPreference::propertiesChanged(const QString &interface, const QVariantMap &changed,
                                         const QStringList &invalidated, const QDBusMessage &message)
{
    if (owner_.isEmpty() || message.service() != owner_ || interface != configName)
        return;
    if (invalidated.contains(historyProperty)) {
        ++generation_;
        emit enabledChanged(false);
        readProperty();
    } else if (const auto value = changed.constFind(historyProperty); value != changed.cend()) {
        ++generation_;
        emit enabledChanged(enabledValue(*value));
    }
}

} // namespace HyprShelld
