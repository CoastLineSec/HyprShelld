#pragma once

#include <QObject>
#include <QStringList>
#include <QVariantMap>

namespace HyprShelld::Calculator {

class UnitConverter final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QStringList categories READ categories CONSTANT)

public:
    explicit UnitConverter(QObject *parent = nullptr) : QObject(parent) {}
    QStringList categories() const;
    Q_INVOKABLE QStringList units(int category) const;
    Q_INVOKABLE QVariantMap convert(int category, int from, int to, const QString &input, int precision) const;
};

} // namespace HyprShelld::Calculator
