#pragma once

#include <QDBusConnection>
#include <QDBusContext>
#include <QDBusServiceWatcher>
#include <QObject>
#include <QVariantMap>

namespace HyprShelld {
class TrayItem;

// Implements the watcher only when the session does not already provide one.
// In either case, the renderer sees the same set of owner-bound registrations.
class StatusNotifierWatcher final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.StatusNotifierWatcher")
    Q_PROPERTY(QStringList RegisteredStatusNotifierItems READ registrations)
    Q_PROPERTY(bool IsStatusNotifierHostRegistered READ hasHost)
    Q_PROPERTY(int ProtocolVersion READ version)
public:
    explicit StatusNotifierWatcher(const QDBusConnection &bus, QObject *parent = nullptr);
    [[nodiscard]] bool start();
    [[nodiscard]] QStringList registrations() const;
    [[nodiscard]] QVariantMap snapshot() const;
    [[nodiscard]] TrayItem *item(const QString &token) const;
    bool hasHost() const { return true; }
    int version() const { return 0; }

public slots:
    Q_SCRIPTABLE void RegisterStatusNotifierItem(const QString &service);
    Q_SCRIPTABLE void RegisterStatusNotifierHost(const QString &service);

signals:
    Q_SCRIPTABLE void StatusNotifierItemRegistered(const QString &service);
    Q_SCRIPTABLE void StatusNotifierItemUnregistered(const QString &service);
    Q_SCRIPTABLE void StatusNotifierHostRegistered();
    void itemsChanged();
    void menuChanged(const QString &token);

private slots:
    void externalAdded(const QString &registration, const QDBusMessage &signal);
    void externalRemoved(const QString &registration, const QDBusMessage &signal);

private:
    bool selectWatcher();
    void followExternalWatcher();
    void readExternalItems();
    bool add(const QString &registration, const QString &requiredOwner = {});
    void remove(TrayItem *item);
    [[nodiscard]] bool local() const { return watcherOwner_ == bus_.baseService(); }

    QDBusConnection bus_;
    QDBusServiceWatcher watcherWatch_;
    QString watcherOwner_;
    QString hostName_;
    QList<TrayItem *> items_;
    quint64 generation_ = 0;
    bool reading_ = false;
    bool changedDuringRead_ = false;
};
} // namespace HyprShelld
