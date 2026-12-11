#pragma once
#include "config/wallpaper_config.h"
#include "folder_probe.h"
#include "media_probe.h"
#include "rotation_schedule.h"
#include "time/wall_clock_timer.h"
#include <QJsonArray>
#include <QSet>
#include <QTimer>
#include <functional>

namespace HyprShelld {
class WallpaperRotationController final : public QObject {
    Q_OBJECT
public:
    using Clock = std::function<QDateTime()>;
    explicit WallpaperRotationController(QObject *parent = nullptr, const QString &imageHelper = {}, Clock clock = {});
    void configure(const QMap<QString, WallpaperAssignment> &assignments, const QSet<QString> &active,
                   const QMap<QString, QString> &reported = {});
    void suspend();
    void setApplying(bool applying);
    bool step(const QString &name, int direction);
    void retry();
    void accepted(const QString &name, const QString &path);
    void rejected(const QString &name, const QString &path, const QString &message);
    QString selectedPath(const QString &name) const;
    QString sourceIdentity(const QString &name) const;
    QJsonArray snapshot() const;
    bool busy() const { return working_ || !queue_.isEmpty(); }
public slots:
    void checkSchedule();
signals:
    void changed();
    void selectionChanged();
    void settled();
private:
    struct State {
        WallpaperAssignment assignment;
        WallpaperRotationSchedule schedule;
        QString selected;
        QString accepted;
        QString identity;
        QString seed;
        QString status = QStringLiteral("inactive");
        QString message;
        bool active = false;
        bool initialized = false;
    };
    void cancelWork();
    void enqueue(const QString &name, int direction, bool manual = false);
    void startNext();
    void validateNext();
    void finish(const QString &status, const QString &message);
    void armTimer();
    Clock clock_;
    QMap<QString, State> states_;
    struct Request { int direction = 0; bool manual = false; };
    QMap<QString, Request> queue_;
    WallpaperFolderProbe folder_;
    WallpaperMediaProbe media_;
    WallClockTimer timer_;
    QTimer deadline_;
    bool working_ = false;
    bool applying_ = false;
    QString current_;
    int direction_ = 0;
    bool manual_ = false;
    QList<WallpaperFolderEntry> entries_;
    int index_ = 0;
    int attempts_ = 0;
    uint folderToken_ = 0;
    uint imageToken_ = 0;
};
}
