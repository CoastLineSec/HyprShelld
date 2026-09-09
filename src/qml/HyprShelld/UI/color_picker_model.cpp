#include "color_picker_model.h"

#include <QRegularExpression>

#include <algorithm>
#include <cmath>

namespace HyprShelld {
namespace {

bool supportedFormat(const QString &format)
{
    return format == QStringLiteral("hex") || format == QStringLiteral("rgb")
        || format == QStringLiteral("hsl") || format == QStringLiteral("hsv");
}

std::optional<double> number(QString text, double maximum, bool percent = false)
{
    text = text.trimmed();
    if (percent && text.endsWith(QLatin1Char('%')))
        text.chop(1);
    else if (percent)
        return std::nullopt;
    static const QRegularExpression decimal(QStringLiteral("^(?:[0-9]+(?:\\.[0-9]*)?|\\.[0-9]+)$"));
    if (!decimal.match(text).hasMatch())
        return std::nullopt;
    bool ok = false;
    const double result = text.toDouble(&ok);
    if (!ok || !std::isfinite(result) || result < 0 || result > maximum)
        return std::nullopt;
    return result;
}

std::optional<Colors::Rgba> parse(const QString &format, QString text)
{
    if (text.size() > 160)
        return std::nullopt;
    text = text.trimmed();
    if (format == QStringLiteral("hex")) {
        if (const auto color = Colors::parseHex(text))
            return color;
        // The picker explicitly labels this CSS channel order. Qt ARGB is
        // never accepted as an ambiguous eight-digit alternate here.
        static const QRegularExpression rgba(QStringLiteral("^#[0-9a-fA-F]{8}$"));
        if (!rgba.match(text).hasMatch())
            return std::nullopt;
        auto color = Colors::parseHex(text.left(7));
        color->alpha = text.right(2).toUInt(nullptr, 16) / 255.0;
        return color;
    }

    if (text.startsWith(format + QLatin1Char('(')) && text.endsWith(QLatin1Char(')'))) {
        text = text.mid(format.size() + 1, text.size() - format.size() - 2);
    } else if ((format == QStringLiteral("rgb") || format == QStringLiteral("hsl") || format == QStringLiteral("hsv"))
               && text.startsWith(format + QStringLiteral("a("))
               && text.endsWith(QLatin1Char(')'))) {
        text = text.mid(format.size() + 2, text.size() - format.size() - 3);
    }
    // Both comma syntax and the corresponding space/slash CSS spelling are
    // accepted; numbers still have a strict finite, bounded grammar.
    QStringList parts;
    if (text.contains(QLatin1Char(','))) {
        if (text.contains(QLatin1Char('/')))
            return std::nullopt;
        parts = text.split(QLatin1Char(','), Qt::KeepEmptyParts);
    } else {
        const auto sections = text.split(QLatin1Char('/'), Qt::KeepEmptyParts);
        if (sections.size() > 2)
            return std::nullopt;
        parts = sections.first().trimmed().split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
        if (parts.size() != 3)
            return std::nullopt;
        if (sections.size() == 2)
            parts.append(sections.last().trimmed());
    }
    if (parts.size() != 3 && parts.size() != 4)
        return std::nullopt;
    double alpha = 1;
    if (parts.size() == 4) {
        const auto parsedAlpha = number(parts[3], 1);
        if (!parsedAlpha)
            return std::nullopt;
        alpha = *parsedAlpha;
    }
    if (format == QStringLiteral("rgb")) {
        const auto r = number(parts[0], 255), g = number(parts[1], 255), b = number(parts[2], 255);
        if (!r || !g || !b)
            return std::nullopt;
        return Colors::Rgba{*r / 255, *g / 255, *b / 255, alpha};
    }
    if (format == QStringLiteral("hsl") || format == QStringLiteral("hsv")) {
        auto hueText = parts[0].trimmed();
        if (hueText.endsWith(QStringLiteral("deg")))
            hueText.chop(3);
        const auto h = number(hueText, 360);
        const auto s = number(parts[1], 100, true), third = number(parts[2], 100, true);
        if (!h || !s || !third)
            return std::nullopt;
        return format == QStringLiteral("hsl")
            ? Colors::fromHsl({*h, *s / 100, *third / 100}, alpha)
            : Colors::fromHsv({*h, *s / 100, *third / 100}, alpha);
    }
    return std::nullopt;
}

} // namespace

ColorPickerModel::ColorPickerModel(QObject *parent) : QObject(parent) {}

QColor ColorPickerModel::color() const
{
    return QColor::fromRgbF(color_.red, color_.green, color_.blue, color_.alpha);
}

QString ColorPickerModel::cmyk() const { return Colors::cmykText(color_); }

QStringList ColorPickerModel::standardColors() const
{
    return {QStringLiteral("#F44336"), QStringLiteral("#E91E63"), QStringLiteral("#9C27B0"),
        QStringLiteral("#673AB7"), QStringLiteral("#3F51B5"), QStringLiteral("#2196F3"),
        QStringLiteral("#03A9F4"), QStringLiteral("#00BCD4"), QStringLiteral("#009688"),
        QStringLiteral("#4CAF50"), QStringLiteral("#8BC34A"), QStringLiteral("#CDDC39"),
        QStringLiteral("#FFEB3B"), QStringLiteral("#FFC107"), QStringLiteral("#FF9800"),
        QStringLiteral("#FF5722"), QStringLiteral("#D32F2F"), QStringLiteral("#C2185B"),
        QStringLiteral("#7B1FA2"), QStringLiteral("#512DA8"), QStringLiteral("#303F9F"),
        QStringLiteral("#1976D2"), QStringLiteral("#0288D1"), QStringLiteral("#0097A7"),
        QStringLiteral("#00796B"), QStringLiteral("#388E3C"), QStringLiteral("#689F38"),
        QStringLiteral("#AFB42B"), QStringLiteral("#FBC02D"), QStringLiteral("#FFA000"),
        QStringLiteral("#F57C00"), QStringLiteral("#E64A19"), QStringLiteral("#C62828"),
        QStringLiteral("#AD1457"), QStringLiteral("#6A1B9A"), QStringLiteral("#4527A0"),
        QStringLiteral("#283593"), QStringLiteral("#1565C0"), QStringLiteral("#0277BD"),
        QStringLiteral("#00838F"), QStringLiteral("#00695C"), QStringLiteral("#2E7D32"),
        QStringLiteral("#558B2F"), QStringLiteral("#9E9D24"), QStringLiteral("#F9A825"),
        QStringLiteral("#FF8F00"), QStringLiteral("#EF6C00"), QStringLiteral("#D84315"),
        QStringLiteral("#FFFFFF"), QStringLiteral("#9E9E9E"), QStringLiteral("#212121")};
}

bool ColorPickerModel::fail(const QString &message)
{
    errorMessage_ = message;
    emit changed();
    return false;
}

bool ColorPickerModel::adopt(const Colors::Rgba &color, bool retainHue)
{
    if (!Colors::isValid(color))
        return fail(tr("Enter a valid sRGB color."));
    if (!allowAlpha_ && color.alpha != 1)
        return fail(tr("This color must be opaque."));
    const auto previousHue = hsv_.hue;
    const auto previousSaturation = hsv_.saturation;
    color_ = color;
    hsv_ = Colors::toHsv(color);
    if (retainHue && hsv_.saturation == 0)
        hsv_.hue = previousHue;
    if (retainHue && hsv_.value == 0)
        hsv_.saturation = previousSaturation;
    errorMessage_.clear();
    text_ = formatted(format_);
    emit changed();
    return true;
}

bool ColorPickerModel::begin(const QColor &color, bool allowAlpha)
{
    allowAlpha_ = allowAlpha;
    format_ = QStringLiteral("hex");
    return setColor(color);
}

bool ColorPickerModel::setColor(const QColor &color)
{
    if (!color.isValid())
        return fail(tr("Enter a valid color."));
    return adopt({color.redF(), color.greenF(), color.blueF(), color.alphaF()}, true);
}

bool ColorPickerModel::setHsv(double hue, double saturation, double value)
{
    if (!std::isfinite(hue) || !std::isfinite(saturation) || !std::isfinite(value)
        || hue < 0 || hue > 360 || saturation < 0 || saturation > 1 || value < 0 || value > 1)
        return fail(tr("Hue must be 0–360; saturation and brightness must be 0–100%."));
    hsv_ = {hue == 360 ? 0 : hue, saturation, value};
    color_ = Colors::fromHsv(hsv_, color_.alpha);
    errorMessage_.clear();
    text_ = formatted(format_);
    emit changed();
    return true;
}

bool ColorPickerModel::setAlpha(double alpha)
{
    if (!allowAlpha_ || !std::isfinite(alpha) || alpha < 0 || alpha > 1)
        return fail(tr("Opacity must be between 0 and 100%."));
    auto updated = color_;
    updated.alpha = alpha;
    return adopt(updated, true);
}

QString ColorPickerModel::formatted(const QString &format) const
{
    if (format == QStringLiteral("hex")) {
        auto result = Colors::hex(color_).toUpper();
        if (color_.alpha != 1)
            result += QStringLiteral("%1").arg(std::lround(color_.alpha * 255), 2, 16, QLatin1Char('0')).toUpper();
        return result;
    }
    if (format == QStringLiteral("rgb"))
        return Colors::cssRgb(color_);
    if (format == QStringLiteral("hsl"))
        return Colors::cssHsl(color_);
    if (format == QStringLiteral("hsv"))
        return Colors::hsvText(color_);
    if (format == QStringLiteral("cmyk"))
        return cmyk();
    return {};
}

void ColorPickerModel::setFormat(const QString &format)
{
    if (!supportedFormat(format) || format == format_)
        return;
    format_ = format;
    text_ = formatted(format_);
    errorMessage_.clear();
    emit changed();
}

void ColorPickerModel::setText(const QString &text)
{
    text_ = text.left(161);
    const auto parsed = parse(format_, text);
    if (!parsed || (!allowAlpha_ && parsed->alpha != 1)) {
        fail(format_ == QStringLiteral("hex")
            ? (allowAlpha_ ? tr("Use #RRGGBB or #RRGGBBAA (opacity last).") : tr("Use an opaque #RRGGBB color."))
            : tr("Use bounded numeric channels; saturation/lightness/brightness use %, opacity uses 0–1."));
        return;
    }
    const auto previousHue = hsv_.hue;
    color_ = *parsed;
    hsv_ = Colors::toHsv(color_);
    if (hsv_.saturation == 0)
        hsv_.hue = previousHue;
    errorMessage_.clear();
    emit changed();
}

} // namespace HyprShelld
