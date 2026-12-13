#pragma once

#include <QDBusConnection>
#include <QDBusServiceWatcher>
#include <QElapsedTimer>
#include <QFileSystemWatcher>
#include <QTimer>
#include <QtQml/qqmlregistration.h>
#include <optional>

class QSocketNotifier;
struct udev;
struct udev_monitor;

namespace HyprShelld {

class Backlight : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged FINAL)
    Q_PROPERTY(bool keyMonitor READ keyMonitor WRITE setKeyMonitor NOTIFY keyMonitorChanged FINAL)
    Q_PROPERTY(bool available READ available NOTIFY changed FINAL)
    Q_PROPERTY(int percent READ percent NOTIFY changed FINAL)
    Q_PROPERTY(int stepPercent READ stepPercent NOTIFY changed FINAL)
    Q_PROPERTY(quint64 deviceRevision READ deviceRevision NOTIFY changed FINAL)
    Q_PROPERTY(bool busy READ busy NOTIFY changed FINAL)
    Q_PROPERTY(QString errorText READ errorText NOTIFY changed FINAL)

public:
    explicit Backlight(QObject *parent = nullptr);
    Backlight(QDBusConnection bus, QString classDirectory, QObject *parent = nullptr);
    ~Backlight() override;
    bool active() const { return active_; }
    void setActive(bool active);
    bool keyMonitor() const { return keyMonitor_; }
    void setKeyMonitor(bool monitor);
    bool available() const { return !device_.isEmpty(); }
    int percent() const { return percent_; }
    int stepPercent() const;
    quint64 deviceRevision() const { return revision_; }
    bool busy() const { return busy_; }
    QString errorText() const { return error_; }
    Q_INVOKABLE void setPercent(int percent);
    Q_INVOKABLE void handleKey(int direction);

signals:
    void changed();
    void activeChanged();
    void keyMonitorChanged();

protected:
    void kernelChange(const QString &syspath, QByteArrayView source);

private:
    void refresh(bool newLifetime = false);
    void updateWatches();
    void writeLevel(uint level);
    void updateMonitor();
    void receiveEvents();
    enum class Source { Unattributed, OwnWrite, Sysfs, Hotkey };
    void observeMovement(int direction, uint level, Source source);
    void pruneMovements();
    void scheduleKeys();
    void applyKeys();
    void clearKeys();

    struct TimedStep {
        int direction;
        qint64 time;
    };

    QDBusConnection bus_;
    QDBusServiceWatcher service_;
    QString classDirectory_;
    QFileSystemWatcher files_;
    QTimer timer_;
    QElapsedTimer clock_;
    QTimer keyTimer_;
    QList<TimedStep> keys_;
    struct Movement {
        int direction;
        qint64 time;
        uint level;
        Source source;
        bool used = false;
    };
    QList<Movement> movements_;
    udev *udev_ = nullptr;
    udev_monitor *monitor_ = nullptr;
    QSocketNotifier *notifier_ = nullptr;
    std::optional<uint> writtenLevel_;
    qint64 readbackUntil_ = 0;
    QString owner_;
    QString device_;
    QString error_;
    quint64 inode_ = 0;
    quint64 revision_ = 0;
    uint maximum_ = 0;
    uint level_ = 0;
    int percent_ = 0;
    bool active_ = false;
    bool keyMonitor_ = false;
    bool busy_ = false;
};

} // namespace HyprShelld
