#pragma once

#include <QDBusConnection>
#include <QFutureWatcher>
#include <QVariantMap>

namespace HyprShelld::Settings {

class ContactAccountsClient final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
public:
    explicit ContactAccountsClient(QDBusConnection bus);
    bool busy() const { return busy_; }
    Q_INVOKABLE bool request(const QVariantMap &operation);

signals:
    void busyChanged();
    void finished(const QVariantMap &reply);
    void refreshNeeded();

private slots:
    void changed();

private:
    QDBusConnection bus_;
    QFutureWatcher<QVariantMap> watcher_;
    bool busy_ = false;
};

} // namespace HyprShelld::Settings
