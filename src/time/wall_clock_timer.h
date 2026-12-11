#pragma once

#include <QDateTime>
#include <QFileSystemWatcher>
#include <QTimer>

class QSocketNotifier;

namespace HyprShelld {

// A one-shot local clock deadline. A clock step or a new system zone also
// wakes the owner, which must sample the clock again before deciding what ran.
class WallClockTimer final : public QObject {
    Q_OBJECT
public:
    explicit WallClockTimer(QObject *parent = nullptr, const QString &zoneFile = QStringLiteral("/etc/localtime"));
    ~WallClockTimer() override;

    static QDateTime now();
    void start(int delayMs);
    void startAt(qint64 epochMs);
    void stop();

signals:
    void timeout();

private:
    void watchZone();
    void zoneChanged();
    void wake();

    const QString zoneFile_;
    QString zoneTarget_;
    QFileSystemWatcher watcher_;
    QTimer fallback_;
    QSocketNotifier *notifier_ = nullptr;
    int fd_ = -1;
    bool active_ = false;
};

} // namespace HyprShelld
