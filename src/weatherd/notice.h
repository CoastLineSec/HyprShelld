#pragma once

#include <QDBusConnection>

#include <functional>

namespace HyprShelld::Weather {

struct Notice {
    QString icon;
    QString title;
    QString body;
    bool urgent = false;
    int seconds = 15;
};

using Receipt = std::function<void(bool)>;
using Notifier = std::function<void(QObject *, const Notice &, Receipt)>;
using NotificationPeer = std::function<bool(const QDBusConnection &, const QString &)>;

Notifier shellNotifier();
Notifier shellNotifier(QDBusConnection bus, NotificationPeer trusted);

} // namespace HyprShelld::Weather
