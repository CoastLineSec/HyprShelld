#pragma once

#include "metrics/hyprhwmon_source.h"

#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {
class SystemMonitorClient : public HyprhwmonSource {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    Q_PROPERTY(QVariantMap reading READ reading NOTIFY readingChanged)

public:
    explicit SystemMonitorClient(QObject *parent = nullptr, QString socketName = {});
    void setActive(bool enabled);
    QVariantMap reading() const;

signals:
    void activeChanged();
    void readingChanged();

private:
    bool consume(qint64 timestamp, int interval, const QJsonObject &state) override;

    qint64 time_ = 0;
    QVariantList samples_;
    QVariantMap current_;
};
} // namespace HyprShelld
