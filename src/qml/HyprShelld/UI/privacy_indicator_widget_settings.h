#pragma once

#include "component/builtin_component_defaults.h"

#include <QColor>
#include <QJSValue>
#include <QJsonValue>
#include <QObject>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {

class PrivacyIndicatorWidgetSettings final : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QVariantMap defaults READ defaults CONSTANT)
    Q_PROPERTY(QStringList colors READ colors CONSTANT)

public:
    using QObject::QObject;

    QVariantMap defaults() const
    {
        return Components::privacyIndicatorWidgetDefaults().toVariantMap();
    }

    QStringList colors() const
    {
        return Components::privacyIndicatorColors();
    }

    Q_INVOKABLE bool valid(const QJsonValue &settings) const
    {
        return settings.isObject() && Components::isValidPrivacyIndicatorWidgetSettings(settings.toObject());
    }

    Q_INVOKABLE bool validColor(const QString &token) const
    {
        return Components::isValidPrivacyIndicatorColor(token);
    }

    Q_INVOKABLE QColor color(const QString &token, const QJSValue &theme) const
    {
        if (token == u"amber")
            return QColor(255, 195, 117);
        if (token.startsWith(u'#') && validColor(token))
            return QColor::fromString(token);
        // Read the QML property through its JS wrapper so live palette changes
        // invalidate the binding that requested the color.
        const auto role = token == u"gray" || !validColor(token) ? QStringLiteral("onSurfaceMuted")
            : token == u"monochrome" ? QStringLiteral("onSurface") : token;
        return theme.property(role).toVariant().value<QColor>();
    }
};

} // namespace HyprShelld
