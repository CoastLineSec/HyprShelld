#pragma once

#include "store.h"

#include <QDBusContext>
#include <QDBusConnection>
#include <QSet>
#include <QTimer>
#include <functional>

namespace HyprShelld::Clock {
enum class Peer { Application, Notifications };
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

private:
    void reconcile();
    void notify(const QVariantList &timers);
    void receipt(const QStringList &ids, bool delivered);
    QVariantMap snapshot();

    QDBusConnection bus_;
    Store store_;
    Authorized authorized_;
    QTimer wake_;
    bool enabled_ = false;
    bool sending_ = false;
    qint64 retryAt_ = 0;
    QSet<QString> acknowledged_;
};
} // namespace HyprShelld::Clock
