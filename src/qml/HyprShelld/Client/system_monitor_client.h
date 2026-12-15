#pragma once

#include "metrics/hyprhwmon_source.h"

#include <QElapsedTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {
class SystemMonitorClient : public HyprhwmonSource {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    Q_PROPERTY(bool monitorDrives READ monitorDrives WRITE setMonitorDrives NOTIFY monitorDrivesChanged)
    Q_PROPERTY(bool monitorStorage READ monitorStorage WRITE setMonitorStorage NOTIFY monitorStorageChanged)
    Q_PROPERTY(bool monitorDriveHealth READ monitorDriveHealth WRITE setMonitorDriveHealth NOTIFY monitorDriveHealthChanged)
    Q_PROPERTY(bool monitorVMs READ monitorVMs WRITE setMonitorVMs NOTIFY monitorVMsChanged)
    Q_PROPERTY(bool monitorGpus READ monitorGpus WRITE setMonitorGpus NOTIFY monitorGpusChanged)
    Q_PROPERTY(QStringList gpuDevices READ gpuDevices WRITE setGpuDevices NOTIFY gpuDevicesChanged)
    Q_PROPERTY(QVariantMap reading READ reading NOTIFY readingChanged)

public:
    explicit SystemMonitorClient(QObject *parent = nullptr, QString socketName = {});
    void setActive(bool enabled);
    bool monitorDrives() const { return monitorDrives_; }
    void setMonitorDrives(bool enabled);
    bool monitorStorage() const { return monitorStorage_; }
    bool monitorDriveHealth() const { return monitorDriveHealth_; }
    void setMonitorStorage(bool enabled);
    void setMonitorDriveHealth(bool enabled);
    bool monitorVMs() const { return monitorVMs_; }
    void setMonitorVMs(bool enabled);
    bool monitorGpus() const { return monitorGpus_; }
    void setMonitorGpus(bool enabled);
    QStringList gpuDevices() const { return gpuDevices_; }
    void setGpuDevices(const QStringList &devices);
    QVariantMap reading() const;

signals:
    void activeChanged();
    void monitorDrivesChanged();
    void monitorStorageChanged();
    void monitorDriveHealthChanged();
    void monitorVMsChanged();
    void monitorGpusChanged();
    void gpuDevicesChanged();
    void readingChanged();

private:
    bool consume(qint64 timestamp, int interval, const QJsonObject &state) override;

    static void appendSample(QVariantList &history, qint64 timestamp, QVariantMap sample);
    void updateStorage(const QJsonObject &state);
    void clearDriveHealth();
    void pollDriveHealth(const QString &inventory);
    void receiveDriveHealth(qint64 id, const QJsonObject &result) override;
    void updateCores(const QJsonObject &cpu, bool warmingUp);
    void updateModules();
    void updateGpus(const QJsonArray &rows);
    void updateGpuDemand();
    bool monitorDrives_ = false;
    bool monitorStorage_ = false;
    bool monitorDriveHealth_ = false;
    bool monitorVMs_ = false;
    bool monitorGpus_ = false;
    QStringList gpuDevices_;
    QStringList watched_;
    QMap<QString, QVariantList> gpuHistory_;
    struct DriveHistory {
        QString identity;
        QVariantList samples;
    };
    QMap<QString, DriveHistory> driveHistory_;
    QString healthInventory_;
    QVariantMap health_;
    QElapsedTimer lastHealthRequest_;
    QTimer healthTimeout_;
    qint64 nextHealthId_ = 5;
    qint64 pendingHealthId_ = 0;
    QVariantList coreIds_;
    QVariantList coreSamples_;
    qint64 time_ = 0;
    QVariantList samples_;
    QVariantMap current_;
};
} // namespace HyprShelld
