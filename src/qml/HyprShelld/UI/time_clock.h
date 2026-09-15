#pragma once

#include <QDateTime>
#include <QObject>
#include <QPointer>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {

class TimeTicker;

class TimeClock : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool running READ running WRITE setRunning NOTIFY runningChanged)
    Q_PROPERTY(bool seconds READ seconds WRITE setSeconds NOTIFY secondsChanged)
    Q_PROPERTY(QDateTime now READ now NOTIFY nowChanged)
public:
    explicit TimeClock(QObject *parent = nullptr);
    ~TimeClock() override;

    bool running() const { return running_; }
    bool seconds() const { return seconds_; }
    QDateTime now() const { return now_; }
    void setRunning(bool value);
    void setSeconds(bool value);
    Q_INVOKABLE void refresh();

    static int millisecondsToBoundary(qint64 epochMilliseconds, bool seconds);

signals:
    void runningChanged();
    void secondsChanged();
    void nowChanged();

private:
    friend class TimeTicker;
    void publish(const QDateTime &value);

    QPointer<TimeTicker> ticker_;
    QDateTime now_;
    bool running_ = false;
    bool seconds_ = false;
};

} // namespace HyprShelld
