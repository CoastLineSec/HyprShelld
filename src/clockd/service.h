#pragma once

#include "alarms.h"
#include "focus.h"
#include "sound.h"
#include "stopwatch.h"
#include "store.h"

#include <QDBusContext>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QSet>
#include <QTimer>
#include <functional>

namespace HyprShelld::Clock {
enum class Peer { Application, Bar, Notifications };
using Authorized = std::function<bool(const QString &, Peer)>;

class Service final : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.Clock1")
public:
    Service(QDBusConnection bus, const QString &directory, Authorized authorized);
    void setEnabled(bool enabled);

signals:
    void Changed();

public slots:
    QByteArray Request(const QByteArray &data);

private slots:
    void bannerClosed(uint id, uint reason, const QDBusMessage &message);
    void actionInvoked(uint id, const QString &action, const QDBusMessage &message);

private:
    struct Notice {
        QString title, body;
        QList<QVariantMap> receipts;
        int alarmMs = 0;
    };
    struct Banner {
        QString owner;
        uint id;
        QVariantMap receipt;
    };
    void reconcile();
    void notify(const QVariantMap &state);
    void send(const Notice &notice);
    void receipt(const QVariantMap &ack);
    void retireBanners(const QSet<QString> &active);
    QVariantMap snapshot(bool bar = false);

    QDBusConnection bus_;
    Store store_;
    Alarms alarms_;
    Sound sound_;
    Stopwatch stopwatch_;
    Focus focus_;
    Authorized authorized_;
    QTimer wake_;
    bool enabled_ = false;
    bool sending_ = false;
    qint64 retryAt_ = 0;
    QHash<QString, Banner> banners_;
    QSet<QString> acknowledged_;
};
} // namespace HyprShelld::Clock
