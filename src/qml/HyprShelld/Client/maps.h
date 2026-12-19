#pragma once

#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {

class Maps final : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    explicit Maps(QObject *parent = nullptr) : QObject(parent) {}

    Q_INVOKABLE bool canOpen(const QString &destination) const;
    Q_INVOKABLE bool open(const QString &provider, const QString &destination, bool directions) const;
    Q_INVOKABLE void copy(const QString &text) const;
};

} // namespace HyprShelld
