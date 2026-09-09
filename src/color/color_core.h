#pragma once

#include <QJsonObject>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QVector>

#include <optional>

namespace HyprShelld::Colors {

inline constexpr int AlgorithmVersion = 1;
inline constexpr int MaximumSamples = 150 * 150;
inline constexpr int MaximumSwatches = 32;

enum class Mode { Light, Dark };

struct Rgba {
    double red = 0;
    double green = 0;
    double blue = 0;
    double alpha = 1;
    bool operator==(const Rgba&) const = default;
};

struct Hsl {
    double hue = 0; // degrees, normalized to [0, 360)
    double saturation = 0;
    double lightness = 0;
};

struct Hsv {
    double hue = 0;
    double saturation = 0;
    double value = 0;
};

struct HistogramColor {
    Rgba color;
    double population = 1;
    bool operator==(const HistogramColor&) const = default;
};

using Palette = QMap<QString, Rgba>;

struct PalettePair {
    Palette light;
    Palette dark;
    bool operator==(const PalettePair&) const = default;
};

struct Role {
    QString id;
    QString label;
    QString group;
    bool alphaAllowed = true;
    QString backgroundRole; // contrast context, empty for decorative roles
};

struct Preset {
    QString id;
    QString label;
    Rgba lightPrimary;
    Rgba darkPrimary;
};

struct ColorReference {
    QString role; // nonempty for a role reference; otherwise use literal
    Rgba literal;
    bool operator==(const ColorReference&) const = default;
};

bool isValid(const Rgba& color);
Hsl toHsl(const Rgba& color);
Hsv toHsv(const Rgba& color);
Rgba fromHsl(const Hsl& color, double alpha = 1);
Rgba fromHsv(const Hsv& color, double alpha = 1);
Rgba composite(const Rgba& foreground, const Rgba& background);
double contrastRatio(const Rgba& foreground, const Rgba& background);
Rgba contrastForeground(const Rgba& background);

// Parsing is deliberately explicit about channel order. General color names,
// shorthand hex and expression evaluation are not persistence grammars.
std::optional<Rgba> parseHex(const QString& rgb); // #RRGGBB only
std::optional<Rgba> parseQtArgb(const QString& argb); // #AARRGGBB only
std::optional<Rgba> colorFromJson(const QJsonObject& value,
                                  bool alphaAllowed = true);
QJsonObject colorToJson(const Rgba& color); // {rgb: "#RRGGBB", opacity: 0..1}
QString hex(const Rgba& color);
QString qtArgb(const Rgba& color);
QString cssRgb(const Rgba& color);
QString cssHsl(const Rgba& color);
QString hsvText(const Rgba& color);
QString cmykText(const Rgba& color); // arithmetic, not profile-managed CMYK
QString hyprlandRgba(const Rgba& color); // rgba(RRGGBBAA)

const QVector<Role>& roles();
const QVector<Preset>& presets();
bool isRole(const QString& id);
bool isPreset(const QString& id);
const Role* role(const QString& id);
PalettePair defaults();
inline PalettePair defaultPair() { return defaults(); }

// With no preset, accents are generated using the HGS HSL policy. A seed is
// exact, opaque primary input and overrides a preset's primary. Role overrides
// use the closed role registry and apply after dependent derivation.
std::optional<Palette> generate(Mode mode, const QString& preset = {},
                                const std::optional<Rgba>& seed = std::nullopt,
                                const QVector<Rgba>& accents = {},
                                const Palette& overrides = {},
                                QString* error = nullptr);

// Input length, populations and colors are bounded/validated. Transparent
// samples contribute population * alpha; resulting swatches are opaque.
QVector<HistogramColor> quantize(const QVector<HistogramColor>& samples,
                                int maximumColors = MaximumSwatches);
QVector<Rgba> selectAccents(const QVector<HistogramColor>& histogram,
                           int maximumAccents = 3);

std::optional<ColorReference> referenceFromJson(const QJsonObject& value);
QJsonObject referenceToJson(const ColorReference& reference);
std::optional<Rgba> resolveReference(const ColorReference& reference,
                                     const Palette& palette);
QJsonObject paletteToJson(const Palette& palette);
QJsonObject paletteToQtJson(const Palette& palette);
std::optional<Palette> paletteFromJson(const QJsonObject& value);
inline QJsonObject paletteToObject(const Palette& value) { return paletteToJson(value); }
inline std::optional<Palette> paletteFromObject(const QJsonObject& value)
{ return paletteFromJson(value); }
inline QJsonObject paletteToQml(const Palette& value) { return paletteToQtJson(value); }
QJsonObject pairToObject(const PalettePair& value);
std::optional<PalettePair> pairFromObject(const QJsonObject& value);
QJsonObject applicationColors(const PalettePair& palettes, Mode mode);
QJsonObject ansiColors(const Palette& palette, Mode mode);
QJsonObject exportData(const PalettePair& palettes, Mode activeMode);
QStringList contrastWarnings(const Palette& palette);

} // namespace HyprShelld::Colors
