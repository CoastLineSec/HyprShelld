#pragma once

#include <QDBusConnection>
#include <QDBusServiceWatcher>
#include <QFileSystemWatcher>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {

class Backlight : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged FINAL)
    Q_PROPERTY(bool available READ available NOTIFY changed FINAL)
    Q_PROPERTY(int percent READ percent NOTIFY changed FINAL)
    Q_PROPERTY(int stepPercent READ stepPercent NOTIFY changed FINAL)
    Q_PROPERTY(quint64 deviceRevision READ deviceRevision NOTIFY changed FINAL)
    Q_PROPERTY(bool busy READ busy NOTIFY changed FINAL)
    Q_PROPERTY(QString errorText READ errorText NOTIFY changed FINAL)

public:
    explicit Backlight(QObject *parent = nullptr);
    Backlight(QDBusConnection bus, QString classDirectory, QObject *parent = nullptr);
    bool active() const { return active_; }
    void setActive(bool active);
    bool available() const { return !device_.isEmpty(); }
    int percent() const { return percent_; }
    int stepPercent() const;
    quint64 deviceRevision() const { return revision_; }
    bool busy() const { return busy_; }
    QString errorText() const { return error_; }
    Q_INVOKABLE void setPercent(int percent);

signals:
    void changed();
    void activeChanged();

private:
    void refresh(bool newLifetime = false);
    void updateWatches();

    QDBusConnection bus_;
    QDBusServiceWatcher service_;
    QString classDirectory_;
    QFileSystemWatcher files_;
    QTimer timer_;
    QString owner_;
    QString device_;
    QString error_;
    quint64 inode_ = 0;
    quint64 revision_ = 0;
    uint maximum_ = 0;
    int percent_ = 0;
    bool active_ = false;
    bool busy_ = false;
};

} // namespace HyprShelld
