#pragma once

#include "component/builtin_component_defaults.h"

#include <QJsonValue>
#include <QObject>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {

class SystemMonitorWidgetSettings final : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QVariantMap defaults READ defaults CONSTANT)

public:
    using QObject::QObject;

    QVariantMap defaults() const
    {
        return Components::systemMonitorWidgetDefaults().toVariantMap();
    }

    Q_INVOKABLE bool valid(const QJsonValue &settings) const
    {
        return settings.isObject() && Components::isValidSystemMonitorWidgetSettings(settings.toObject());
    }
};

} // namespace HyprShelld
