#pragma once

#include "component/builtin_component_defaults.h"
#include "component/settings_schema.h"

#include <QJsonValue>
#include <QObject>
#include <QUuid>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {

class TimeWidgetSettings final : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QVariantMap legacyDefaults READ legacyDefaults CONSTANT)
    Q_PROPERTY(int maximumSharedCalendars READ maximumSharedCalendars CONSTANT)

public:
    using QObject::QObject;

    int maximumSharedCalendars() const
    {
        return Components::maximumUuidListSize;
    }

    QVariantMap legacyDefaults() const
    {
        return Components::legacyTimeSettings().toVariantMap();
    }

    Q_INVOKABLE bool valid(const QJsonValue &settings) const
    {
        return settings.isObject() && Components::isValidTimeSettings(settings.toObject());
    }

    Q_INVOKABLE QString newInstanceId() const
    {
        return QUuid::createUuid().toString(QUuid::WithoutBraces);
    }
};

} // namespace HyprShelld
