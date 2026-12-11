#pragma once

#include "status_notifier_watcher.h"

namespace HyprShelld {

class TrayService final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.Tray1")
public:
    explicit TrayService(const QDBusConnection &bus);
    [[nodiscard]] bool start();

public slots:
    Q_SCRIPTABLE QVariantMap GetItems();
    Q_SCRIPTABLE void Activate(const QString &token, int x, int y);
    Q_SCRIPTABLE void ContextMenu(const QString &token, int x, int y);
    Q_SCRIPTABLE QVariantMap GetMenu(const QString &token, int parentId);
    Q_SCRIPTABLE void ActivateMenuItem(const QString &token, const QString &revision, int id);

signals:
    Q_SCRIPTABLE void ItemsChanged();
    Q_SCRIPTABLE void MenuChanged(const QString &token);

private:
    bool authorized();
    TrayItem *target(const QString &token);
    QDBusConnection bus_;
    QDBusServiceWatcher rendererWatch_;
    StatusNotifierWatcher watcher_;
};
} // namespace HyprShelld
