#pragma once

#include "metrics/hyprhwmon_source.h"

#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {
class SystemMonitorClient : public HyprhwmonSource {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    Q_PROPERTY(bool monitorVMs READ monitorVMs WRITE setMonitorVMs NOTIFY monitorVMsChanged)
    Q_PROPERTY(bool monitorGpus READ monitorGpus WRITE setMonitorGpus NOTIFY monitorGpusChanged)
    Q_PROPERTY(QStringList gpuDevices READ gpuDevices WRITE setGpuDevices NOTIFY gpuDevicesChanged)
    Q_PROPERTY(QVariantMap reading READ reading NOTIFY readingChanged)

public:
    explicit SystemMonitorClient(QObject *parent = nullptr, QString socketName = {});
    void setActive(bool enabled);
    bool monitorVMs() const { return monitorVMs_; }
    void setMonitorVMs(bool enabled);
    bool monitorGpus() const { return monitorGpus_; }
    void setMonitorGpus(bool enabled);
    QStringList gpuDevices() const { return gpuDevices_; }
    void setGpuDevices(const QStringList &devices);
    QVariantMap reading() const;

signals:
    void activeChanged();
    void monitorVMsChanged();
    void monitorGpusChanged();
    void gpuDevicesChanged();
    void readingChanged();

private:
    bool consume(qint64 timestamp, int interval, const QJsonObject &state) override;

    void updateCores(const QJsonObject &cpu, bool warmingUp);
    void updateModules();
    void updateGpus(const QJsonArray &rows);
    void updateGpuDemand();
    bool monitorVMs_ = false;
    bool monitorGpus_ = false;
    QStringList gpuDevices_;
    QStringList watched_;
    QMap<QString, QVariantList> gpuHistory_;
    QVariantList coreIds_;
    QVariantList coreSamples_;
    qint64 time_ = 0;
    QVariantList samples_;
    QVariantMap current_;
};
} // namespace HyprShelld
