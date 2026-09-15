#pragma once

#include <QObject>
#include <QColor>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

// Both Settings and the native renderer use lock_login/presentation geometry.
class LockLayout final : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON
public:
  using QObject::QObject;
  Q_INVOKABLE QVariantMap defaults() const;
  Q_INVOKABLE QString validate(const QVariantMap &settings, qreal border) const;
  Q_INVOKABLE QVariantMap geometry(const QVariantMap &settings, qreal width,
                                   qreal height, qreal border) const;
  Q_INVOKABLE QVariantMap colors(const QColor &canvas, const QColor &card,
                                 const QColor &foreground) const;
};
