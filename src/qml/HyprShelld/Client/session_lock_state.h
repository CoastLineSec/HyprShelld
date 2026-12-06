#pragma once

#include <QObject>
#include <QtQml/qqmlregistration.h>

struct wl_callback;
struct wl_display;
struct wl_registry;
struct hyprland_lock_notification_v1;

namespace HyprShelld {

class SessionLockState final : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool desktopVisible READ desktopVisible NOTIFY desktopVisibleChanged FINAL)

public:
    explicit SessionLockState(QObject *parent = nullptr);
    ~SessionLockState() override;

    bool desktopVisible() const { return desktopVisible_; }

signals:
    void desktopVisibleChanged();

private:
    class Extension;
    friend class SessionLockStateTest;
    void subscribe(wl_display *display, wl_registry *registry, uint32_t global);
    void resetSubscription();
    void setDesktopVisible(bool visible);

    hyprland_lock_notification_v1 *notification_ = nullptr;
    wl_callback *initialSync_ = nullptr;
    bool locked_ = false;
    bool desktopVisible_ = false;
};

} // namespace HyprShelld
