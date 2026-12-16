#pragma once

#include <QDBusServiceWatcher>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {

class ScreenPortalTestRequest;

class ScreenPortal : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY changed FINAL)
    Q_PROPERTY(bool checking READ checking NOTIFY changed FINAL)
    Q_PROPERTY(bool busy READ busy NOTIFY changed FINAL)
    Q_PROPERTY(bool connected READ connected NOTIFY changed FINAL)
    Q_PROPERTY(bool sharingAvailable READ sharingAvailable NOTIFY changed FINAL)
    Q_PROPERTY(bool captureAvailable READ captureAvailable NOTIFY changed FINAL)
    Q_PROPERTY(bool fileChooserAvailable READ fileChooserAvailable NOTIFY changed FINAL)
    Q_PROPERTY(bool hyprlandRunning READ hyprlandRunning NOTIFY changed FINAL)
    Q_PROPERTY(QString status READ status NOTIFY changed FINAL)
    Q_PROPERTY(QString capturePath READ capturePath NOTIFY changed FINAL)

public:
    explicit ScreenPortal(QObject *parent = nullptr);
    ~ScreenPortal() override;
    void setActive(bool active);
    bool active() const { return active_; }
    bool checking() const { return pending_ > 0; }
    bool busy() const { return request_ != nullptr; }
    bool connected() const { return !owner_.isEmpty(); }
    bool sharingAvailable() const { return sources_ != 0; }
    bool captureAvailable() const { return capture_; }
    bool fileChooserAvailable() const { return chooser_; }
    bool hyprlandRunning() const { return hyprland_; }
    QString status() const { return status_; }
    QString capturePath() const { return capturePath_; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void testSharing();
    Q_INVOKABLE void testCapture();
    Q_INVOKABLE void cancel();

signals:
    void changed();

private:
    void reset();
    void resolveOwners();
    void begin(bool share);
    void finish(const QString &message, const QString &path = {});

    QDBusServiceWatcher watcher_;
    ScreenPortalTestRequest *request_ = nullptr;
    QString owner_, status_, capturePath_;
    quint64 generation_ = 0;
    uint sources_ = 0;
    int pending_ = 0;
    bool active_ = false;
    bool capture_ = false;
    bool chooser_ = false;
    bool hyprland_ = false;
};

} // namespace HyprShelld
