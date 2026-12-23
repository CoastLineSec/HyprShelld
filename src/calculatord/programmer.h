#pragma once

#include <QObject>
#include <QVariantMap>

namespace HyprShelld::Calculator {

class Programmer final : public QObject
{
    Q_OBJECT

public:
    explicit Programmer(QObject *parent = nullptr) : QObject(parent) {}
    Q_INVOKABLE QVariantMap compute(const QString &left, const QString &op, const QString &right, int base,
                                    int width, bool signedMode) const;
};

} // namespace HyprShelld::Calculator
