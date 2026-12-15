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
    Q_PROPERTY(QVariantMap reading READ reading NOTIFY readingChanged)

public:
    explicit SystemMonitorClient(QObject *parent = nullptr, QString socketName = {});
    void setActive(bool enabled);
    bool monitorVMs() const { return monitorVMs_; }
    void setMonitorVMs(bool enabled);
    QVariantMap reading() const;

signals:
    void activeChanged();
    void monitorVMsChanged();
    void readingChanged();

private:
    bool consume(qint64 timestamp, int interval, const QJsonObject &state) override;

    void updateCores(const QJsonObject &cpu, bool warmingUp);
    bool monitorVMs_ = false;
    QVariantList coreIds_;
    QVariantList coreSamples_;
    qint64 time_ = 0;
    QVariantList samples_;
    QVariantMap current_;
};
} // namespace HyprShelld
