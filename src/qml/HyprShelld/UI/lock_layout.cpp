#include "lock_layout.h"
#include "config/lock_login_config.h"
#include "lock_login/presentation.h"

namespace {
std::optional<HyprShelld::LockLoginConfig> decode(const QVariantMap &value, QString &error) {
  return HyprShelld::lockLoginConfigFromJson(QString::fromUtf8(
      QJsonDocument(QJsonObject::fromVariantMap(value)).toJson(QJsonDocument::Compact)), error);
}
QVariantMap rectangle(const QRectF &value) {
  return {{QStringLiteral("x"), value.x()}, {QStringLiteral("y"), value.y()},
          {QStringLiteral("width"), value.width()}, {QStringLiteral("height"), value.height()}};
}
}

QVariantMap LockLayout::defaults() const {
  return HyprShelld::lockLoginConfigToObject({}).toVariantMap();
}
QVariantMap LockLayout::colors(const QColor &canvas, const QColor &card,
                              const QColor &foreground) const {
  using namespace HyprShelld;
  const auto rgba = [](const QColor &color) -> Colors::Rgba {
    return {color.redF(), color.greenF(), color.blueF(), color.alphaF()};
  };
  auto opaque = rgba(canvas);
  opaque.alpha = 1;
  const auto surface = Colors::composite(rgba(card), opaque);
  auto text = rgba(foreground);
  if (Colors::contrastRatio(text, surface) < 4.5) text = Colors::contrastForeground(surface);
  const auto color = [](const Colors::Rgba &value) {
    return QColor::fromRgbF(value.red, value.green, value.blue, value.alpha);
  };
  return {{QStringLiteral("canvas"), color(opaque)}, {QStringLiteral("card"), color(surface)},
          {QStringLiteral("foreground"), color(text)}};
}
QString LockLayout::validate(const QVariantMap &settings, qreal border) const {
  QString error;
  const auto parsed = decode(settings, error);
  return parsed ? HyprShelld::LockLogin::layoutError(*parsed, border) : error;
}
QVariantMap LockLayout::geometry(const QVariantMap &settings, qreal width,
                                qreal height, qreal border) const {
  QString error;
  const auto parsed = decode(settings, error);
  if (!parsed) return {};
  const auto layout = HyprShelld::LockLogin::previewLayout(*parsed, {width, height}, border);
  return {{QStringLiteral("clock"), rectangle(layout.clock)},
          {QStringLiteral("avatar"), rectangle(layout.avatar)},
          {QStringLiteral("authentication"), rectangle(layout.authentication)},
          {QStringLiteral("authenticationBody"), rectangle(layout.authenticationBody)},
          {QStringLiteral("authenticationReserved"), rectangle(layout.authenticationReserved)},
          {QStringLiteral("controls"), rectangle(layout.controls)},
          {QStringLiteral("adjusted"), layout.adjusted}};
}
