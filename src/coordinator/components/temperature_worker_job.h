#pragma once

#include <QDBusConnection>
#include <QDBusObjectPath>
#include <QDBusUnixFileDescriptor>
#include <QObject>
#include <QSocketNotifier>

namespace HyprShelld {

class TemperatureWorkerJob final : public QObject {
    Q_OBJECT
public:
    explicit TemperatureWorkerJob(QDBusConnection bus, QObject *parent);
    ~TemperatureWorkerJob() override;
    void start(bool fromCelsius, int input);
    void stop();

signals:
    void finished(bool valid, int milliValue);

private slots:
    void jobRemoved(uint id, const QDBusObjectPath &path, const QString &unit, const QString &result);

private:
    void readOutput();
    void tryDeliver();

    QDBusConnection bus_;
    QString manager_;
    QString unit_;
    QString startJob_;
    QString completedJob_;
    QByteArray output_;
    QDBusUnixFileDescriptor reader_;
    QSocketNotifier *notifier_ = nullptr;
    bool fromCelsius_ = true;
    bool submitted_ = false;
    bool succeeded_ = false;
    bool eof_ = false;
};

} // namespace HyprShelld
