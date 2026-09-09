#pragma once

#include "color/color_core.h"

#include <QColor>
#include <QObject>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {

// Synchronous local editing state. Persistence, capture and clipboard access
// belong to the caller, never to a color drag or text-field preview.
class ColorPickerModel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QColor color READ color NOTIFY changed)
    Q_PROPERTY(bool allowAlpha READ allowAlpha NOTIFY changed)
    Q_PROPERTY(double hue READ hue NOTIFY changed)
    Q_PROPERTY(double saturation READ saturation NOTIFY changed)
    Q_PROPERTY(double value READ value NOTIFY changed)
    Q_PROPERTY(double alpha READ alpha NOTIFY changed)
    Q_PROPERTY(QString format READ format WRITE setFormat NOTIFY changed)
    Q_PROPERTY(QString text READ text WRITE setText NOTIFY changed)
    Q_PROPERTY(bool valid READ valid NOTIFY changed)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY changed)
    Q_PROPERTY(QString cmyk READ cmyk NOTIFY changed)
    Q_PROPERTY(QStringList standardColors READ standardColors CONSTANT)
public:
    explicit ColorPickerModel(QObject *parent = nullptr);

    QColor color() const;
    bool allowAlpha() const { return allowAlpha_; }
    double hue() const { return hsv_.hue; }
    double saturation() const { return hsv_.saturation; }
    double value() const { return hsv_.value; }
    double alpha() const { return color_.alpha; }
    QString format() const { return format_; }
    QString text() const { return text_; }
    bool valid() const { return errorMessage_.isEmpty(); }
    QString errorMessage() const { return errorMessage_; }
    QString cmyk() const;
    QStringList standardColors() const;

    Q_INVOKABLE bool begin(const QColor &color, bool allowAlpha = true);
    Q_INVOKABLE bool setColor(const QColor &color);
    Q_INVOKABLE bool setHsv(double hue, double saturation, double value);
    Q_INVOKABLE bool setAlpha(double alpha);
    Q_INVOKABLE QString formatted(const QString &format) const;
    void setFormat(const QString &format);
    void setText(const QString &text);

signals:
    void changed();

private:
    bool adopt(const Colors::Rgba &color, bool retainHue = false);
    bool fail(const QString &message);

    Colors::Rgba color_{0.5, 0.5, 0.5, 1};
    Colors::Hsv hsv_{0, 0, 0.5};
    QString format_ = QStringLiteral("hex");
    QString text_ = QStringLiteral("#808080");
    QString errorMessage_;
    bool allowAlpha_ = true;
};

} // namespace HyprShelld
