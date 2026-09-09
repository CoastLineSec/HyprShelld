#pragma once

#include <QColor>
#include <QObject>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {

class ColorPalette final : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QVariantMap defaultPalettes READ defaultPalettes CONSTANT)
    Q_PROPERTY(QVariantList roles READ roles CONSTANT)
    Q_PROPERTY(QVariantList presets READ presets CONSTANT)

public:
    explicit ColorPalette(QObject* parent = nullptr);
    QVariantMap defaultPalettes() const;
    QVariantList roles() const;
    QVariantList presets() const;
    Q_INVOKABLE QVariantMap colorValue(const QColor& color) const;
    Q_INVOKABLE QColor valueColor(const QVariantMap& value) const;
    Q_INVOKABLE QString validate(const QVariantMap& preferences) const;
    Q_INVOKABLE QVariantMap resolve(const QVariantMap& preferences,
                                    const QVariantMap& sources = {}) const;
};

} // namespace HyprShelld
