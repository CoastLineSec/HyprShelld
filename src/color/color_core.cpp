#include "color_core.h"

#include <QJsonArray>
#include <QRegularExpression>

#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>

namespace HyprShelld::Colors {
namespace {

double unit(double value)
{
    return std::isfinite(value) ? std::clamp(value, 0.0, 1.0) : 0;
}

double hue(double value)
{
    if (!std::isfinite(value))
        return 0;
    const double result = std::fmod(value, 360.0);
    return result < 0 ? result + 360 : result;
}

int byte(double value)
{
    return static_cast<int>(std::round(unit(value) * 255));
}

Rgba rounded(Rgba color)
{
    color.red = byte(color.red) / 255.0;
    color.green = byte(color.green) / 255.0;
    color.blue = byte(color.blue) / 255.0;
    return color;
}

Rgba rgb(const char* value)
{
    return *parseHex(QString::fromLatin1(value));
}

Rgba mix(const Rgba& a, const Rgba& b, double amount)
{
    const double t = unit(amount);
    return rounded({a.red + (b.red - a.red) * t,
                    a.green + (b.green - a.green) * t,
                    a.blue + (b.blue - a.blue) * t,
                    a.alpha + (b.alpha - a.alpha) * t});
}

double luminance(const Rgba& color)
{
    const auto linear = [](double v) {
        return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * linear(color.red) + 0.7152 * linear(color.green)
        + 0.0722 * linear(color.blue);
}

Rgba tone(const Rgba& color, double lightness, double saturationFactor = 1)
{
    Hsl hsl = toHsl(color);
    hsl.lightness = unit(lightness);
    hsl.saturation *= saturationFactor;
    return rounded(fromHsl(hsl));
}

Rgba container(const Rgba& color, Mode mode)
{
    return tone(color, mode == Mode::Dark ? 0.24 : 0.86,
                mode == Mode::Dark ? 0.50 : 0.40);
}

Rgba adjustedAccent(Hsl hsl, Mode mode, bool monochrome = false)
{
    hsl.saturation = monochrome ? 0 : std::clamp(hsl.saturation, 0.72, 0.98);
    hsl.lightness = std::clamp(hsl.lightness, mode == Mode::Dark ? 0.52 : 0.42,
                             mode == Mode::Dark ? 0.62 : 0.52);
    return rounded(fromHsl(hsl));
}

Rgba companion(const Rgba& primary, Mode mode, bool monochrome)
{
    auto hsl = toHsl(primary);
    hsl.hue -= 40;
    hsl.saturation *= 0.85;
    return adjustedAccent(hsl, mode, monochrome);
}

Rgba textAccent(const Rgba& accent, const Rgba& background)
{
    if (contrastRatio(accent, background) >= 4.5)
        return accent;
    const auto original = toHsl(accent);
    const bool lighter = contrastForeground(background).red == 1;
    // Search toward the higher-contrast endpoint without changing hue. Check
    // the rounded result: an unrounded threshold is not a rendered guarantee.
    for (int step = 1; step <= 1000; ++step) {
        auto hsl = original;
        const double fraction = step / 1000.0;
        hsl.lightness += ((lighter ? 1.0 : 0.0) - original.lightness) * fraction;
        const auto candidate = rounded(fromHsl(hsl));
        if (contrastRatio(candidate, background) >= 4.5)
            return candidate;
    }
    return contrastForeground(background);
}

QString number(double value, int precision = 3)
{
    QString result = QString::number(value == 0 ? 0 : value, 'f', precision);
    while (result.contains('.') && result.endsWith('0'))
        result.chop(1);
    if (result.endsWith('.'))
        result.chop(1);
    return result;
}

const Preset* findPreset(const QString& id)
{
    for (const auto& preset : presets()) {
        if (preset.id == id)
            return &preset;
    }
    return nullptr;
}

Rgba cardBackground(const Palette& palette, const Palette& overrides = {})
{
    const auto canvas = composite(overrides.value("canvas", palette.value("canvas")), {1, 1, 1, 1});
    return composite(overrides.value("card", palette.value("card")), canvas);
}

void deriveFamily(Palette& palette, const QString& name, Mode mode,
                  const Palette& overrides, bool replaceContainer)
{
    const QString suffix = name.front().toUpper() + name.mid(1);
    const QString on = "on" + suffix;
    const QString box = name + "Container";
    if (overrides.contains(name))
        palette[name] = overrides[name];
    if (replaceContainer && !overrides.contains(box))
        palette[box] = container(palette[name], mode);
    if (overrides.contains(box))
        palette[box] = overrides[box];
    const auto backdrop = cardBackground(palette, overrides);
    if (!overrides.contains(on))
        palette[on] = contrastForeground(composite(palette[name], backdrop));
    if (!overrides.contains(on + "Container"))
        palette[on + "Container"] = contrastForeground(composite(palette[box], backdrop));
}

Palette makeDefault(Mode mode)
{
    const bool light = mode == Mode::Light;
    Palette p;
    const auto set = [&p, light](const char* name, const char* lightHex, const char* darkHex) {
        p.insert(QString::fromLatin1(name), rgb(light ? lightHex : darkHex));
    };
    set("well", "#eef2f6", "#1a1b1d");
    set("canvas", "#fcfdfe", "#222324");
    set("card", "#f3f6f9", "#2c2d2f");
    set("floating", "#f4f7fa", "#191a1b");
    set("track", "#cbd0d6", "#494b4e");
    set("surfaceContainerHigh", "#edf1f5", "#303133");
    set("surfaceContainerHighest", "#f4f7fa", "#1e1f20");
    set("onSurface", "#172129", "#f4f5f6");
    set("onBackground", "#172129", "#f4f5f6");
    set("onSurfaceMuted", "#4f5b67", "#bec1c5");
    set("onSurfaceDisabled", "#697682", "#a2a7ad");
    set("outline", "#76838c", "#65676b");
    set("outlineStrong", "#535e65", "#90949a");
    p["shadow"] = {0, 0, 0, (light ? 80 : 160) / 255.0};
    set("primary", "#007d84", "#40e1d1");
    set("onPrimary", "#ffffff", "#092725");
    set("primaryContainer", "#cce9eb", "#19413f");
    set("onPrimaryContainer", "#0d4848", "#bbf6f2");
    set("success", "#23643b", "#68d391");
    set("successContainer", "#c4e8cf", "#193224");
    set("onSuccessContainer", "#163e27", "#a9e6bc");
    set("successOutline", "#397a50", "#568f69");
    set("warning", "#7a4600", "#f6ad55");
    set("warningContainer", "#f0d3a8", "#33251a");
    set("onWarningContainer", "#482800", "#ffd5a1");
    set("warningOutline", "#8a5311", "#8b6b43");
    set("error", "#9b2439", "#fb7185");
    set("errorContainer", "#efc7ce", "#382125");
    set("onErrorContainer", "#5b1422", "#ffb8c3");
    set("errorOutline", "#a93a4e", "#9b5360");
    set("info", "#175f84", "#8fd4ff");
    set("infoContainer", "#c5e4f2", "#192d39");
    set("onInfoContainer", "#123d54", "#b9e7ff");
    set("infoOutline", "#347594", "#4b7890");
    auto hsl = toHsl(p["primary"]);
    hsl.hue += 40;
    hsl.saturation *= 0.92;
    p["secondary"] = adjustedAccent(hsl, mode);
    p["tertiary"] = companion(p["primary"], mode, false);
    p["companion"] = p["tertiary"];
    for (const auto& name : {QString("secondary"), QString("tertiary"), QString("companion")})
        deriveFamily(p, name, mode, {}, true);
    for (const auto& name : {QString("success"), QString("warning"), QString("error"), QString("info")}) {
        const QString suffix = name.front().toUpper() + name.mid(1);
        p["on" + suffix] = contrastForeground(p[name]);
    }
    p["surfaceTint"] = p["primary"];
    p["accentText"] = textAccent(p["primary"], p["card"]);
    return p;
}

} // namespace

bool isValid(const Rgba& color)
{
    const auto channel = [](double v) { return std::isfinite(v) && v >= 0 && v <= 1; };
    return channel(color.red) && channel(color.green) && channel(color.blue) && channel(color.alpha);
}

Hsl toHsl(const Rgba& color)
{
    if (!isValid(color))
        return {};
    const double high = std::max({color.red, color.green, color.blue});
    const double low = std::min({color.red, color.green, color.blue});
    const double delta = high - low;
    Hsl result {0, 0, (high + low) / 2};
    if (delta == 0)
        return result;
    result.saturation = delta / (1 - std::abs(2 * result.lightness - 1));
    if (high == color.red)
        result.hue = 60 * ((color.green - color.blue) / delta);
    else if (high == color.green)
        result.hue = 60 * ((color.blue - color.red) / delta + 2);
    else
        result.hue = 60 * ((color.red - color.green) / delta + 4);
    result.hue = hue(result.hue);
    return result;
}

Hsv toHsv(const Rgba& color)
{
    if (!isValid(color))
        return {};
    const double high = std::max({color.red, color.green, color.blue});
    const double low = std::min({color.red, color.green, color.blue});
    return {toHsl(color).hue, high == 0 ? 0 : (high - low) / high, high};
}

Rgba fromHsl(const Hsl& color, double alpha)
{
    const double h = hue(color.hue) / 60;
    const double l = unit(color.lightness);
    const double c = (1 - std::abs(2 * l - 1)) * unit(color.saturation);
    const double x = c * (1 - std::abs(std::fmod(h, 2.0) - 1));
    Rgba result;
    if (h < 1) result = {c, x, 0, 1};
    else if (h < 2) result = {x, c, 0, 1};
    else if (h < 3) result = {0, c, x, 1};
    else if (h < 4) result = {0, x, c, 1};
    else if (h < 5) result = {x, 0, c, 1};
    else result = {c, 0, x, 1};
    const double m = l - c / 2;
    result.red = unit(result.red + m);
    result.green = unit(result.green + m);
    result.blue = unit(result.blue + m);
    result.alpha = unit(alpha);
    return result;
}

Rgba fromHsv(const Hsv& color, double alpha)
{
    const double value = unit(color.value);
    const double lightness = value * (1 - unit(color.saturation) / 2);
    const double saturation = lightness == 0 || lightness == 1
        ? 0 : (value - lightness) / std::min(lightness, 1 - lightness);
    return fromHsl({color.hue, saturation, lightness}, alpha);
}

Rgba composite(const Rgba& foreground, const Rgba& background)
{
    if (!isValid(foreground) || !isValid(background))
        return {};
    const double alpha = foreground.alpha + background.alpha * (1 - foreground.alpha);
    if (alpha == 0)
        return {0, 0, 0, 0};
    const auto channel = [&](double f, double b) {
        return (f * foreground.alpha + b * background.alpha * (1 - foreground.alpha)) / alpha;
    };
    return {channel(foreground.red, background.red), channel(foreground.green, background.green),
            channel(foreground.blue, background.blue), alpha};
}

double contrastRatio(const Rgba& foreground, const Rgba& background)
{
    if (!isValid(foreground) || !isValid(background))
        return 1;
    const auto bg = composite(background, {1, 1, 1, 1});
    const double a = luminance(composite(foreground, bg));
    const double b = luminance(bg);
    return (std::max(a, b) + 0.05) / (std::min(a, b) + 0.05);
}

Rgba contrastForeground(const Rgba& background)
{
    const Rgba black {0, 0, 0, 1};
    const Rgba white {1, 1, 1, 1};
    return contrastRatio(black, background) >= contrastRatio(white, background) ? black : white;
}

std::optional<Rgba> parseHex(const QString& value)
{
    static const QRegularExpression pattern(QStringLiteral("^#[0-9a-fA-F]{6}$"));
    if (value.size() != 7 || !pattern.match(value).hasMatch())
        return std::nullopt;
    const auto bits = value.mid(1).toUInt(nullptr, 16);
    return Rgba {((bits >> 16) & 255) / 255.0, ((bits >> 8) & 255) / 255.0,
                 (bits & 255) / 255.0, 1};
}

std::optional<Rgba> parseQtArgb(const QString& value)
{
    if (value.size() != 9)
        return std::nullopt;
    const auto alpha = parseHex("#" + value.mid(1, 2) + "0000");
    auto result = parseHex("#" + value.mid(3));
    if (!value.startsWith('#') || !alpha || !result)
        return std::nullopt;
    result->alpha = alpha->red;
    return result;
}

std::optional<Rgba> colorFromJson(const QJsonObject& value, bool alphaAllowed)
{
    if (value.size() != 2 || !value["rgb"].isString() || !value["opacity"].isDouble())
        return std::nullopt;
    auto result = parseHex(value["rgb"].toString());
    const double alpha = value["opacity"].toDouble();
    if (!result || !std::isfinite(alpha) || alpha < 0 || alpha > 1 || (!alphaAllowed && alpha != 1))
        return std::nullopt;
    result->alpha = alpha;
    return result;
}

QJsonObject colorToJson(const Rgba& color)
{
    return isValid(color) ? QJsonObject {{"rgb", hex(color)}, {"opacity", color.alpha}} : QJsonObject {};
}

QString hex(const Rgba& color)
{
    if (!isValid(color))
        return {};
    return QString("#%1%2%3").arg(byte(color.red), 2, 16, QLatin1Char('0'))
        .arg(byte(color.green), 2, 16, QLatin1Char('0')).arg(byte(color.blue), 2, 16, QLatin1Char('0'));
}

QString qtArgb(const Rgba& color)
{
    if (!isValid(color))
        return {};
    return "#" + QString::number(byte(color.alpha), 16).rightJustified(2, '0') + hex(color).mid(1);
}

QString cssRgb(const Rgba& color)
{
    if (!isValid(color))
        return {};
    return QString("rgba(%1, %2, %3, %4)").arg(byte(color.red)).arg(byte(color.green))
        .arg(byte(color.blue)).arg(number(color.alpha, 6));
}

QString cssHsl(const Rgba& color)
{
    if (!isValid(color))
        return {};
    const auto hsl = toHsl(color);
    return QString("hsla(%1, %2%, %3%, %4)").arg(number(hsl.hue))
        .arg(number(hsl.saturation * 100)).arg(number(hsl.lightness * 100)).arg(number(color.alpha, 6));
}

QString hsvText(const Rgba& color)
{
    if (!isValid(color))
        return {};
    const auto hsv = toHsv(color);
    return QString("hsva(%1, %2%, %3%, %4)").arg(number(hsv.hue))
        .arg(number(hsv.saturation * 100)).arg(number(hsv.value * 100)).arg(number(color.alpha, 6));
}

QString cmykText(const Rgba& color)
{
    if (!isValid(color))
        return {};
    const double black = 1 - std::max({color.red, color.green, color.blue});
    const auto channel = [&](double v) { return black == 1 ? 0 : (1 - v - black) / (1 - black); };
    return QString("cmyk(%1%, %2%, %3%, %4%)").arg(number(channel(color.red) * 100))
        .arg(number(channel(color.green) * 100)).arg(number(channel(color.blue) * 100))
        .arg(number(black * 100));
}

QString hyprlandRgba(const Rgba& color)
{
    return isValid(color) ? "rgba(" + hex(color).mid(1)
        + QString::number(byte(color.alpha), 16).rightJustified(2, '0') + ")" : QString {};
}

const QVector<Role>& roles()
{
    static const QVector<Role> result {
        {"primary", "Primary", "accents", false, {}},
        {"onPrimary", "Primary foreground", "accents", true, "primary"},
        {"primaryContainer", "Primary container", "accents", true, {}},
        {"onPrimaryContainer", "Primary container foreground", "accents", true, "primaryContainer"},
        {"secondary", "Secondary", "accents", true, {}},
        {"onSecondary", "Secondary foreground", "accents", true, "secondary"},
        {"secondaryContainer", "Secondary container", "accents", true, {}},
        {"onSecondaryContainer", "Secondary container foreground", "accents", true, "secondaryContainer"},
        {"tertiary", "Tertiary", "accents", true, {}},
        {"onTertiary", "Tertiary foreground", "accents", true, "tertiary"},
        {"tertiaryContainer", "Tertiary container", "accents", true, {}},
        {"onTertiaryContainer", "Tertiary container foreground", "accents", true, "tertiaryContainer"},
        {"companion", "Companion", "accents", true, {}},
        {"onCompanion", "Companion foreground", "accents", true, "companion"},
        {"companionContainer", "Companion container", "accents", true, {}},
        {"onCompanionContainer", "Companion container foreground", "accents", true, "companionContainer"},
        {"surfaceTint", "Surface tint", "accents", true, {}},
        {"canvas", "Background", "surfaces", true, {}},
        {"card", "Surface", "surfaces", true, {}},
        {"well", "Container", "surfaces", true, {}},
        {"surfaceContainerHigh", "High container", "surfaces", true, {}},
        {"surfaceContainerHighest", "Highest container", "surfaces", true, {}},
        {"track", "Surface variant", "surfaces", true, {}},
        {"floating", "Floating surface", "surfaces", true, {}},
        {"onSurface", "Surface text", "text", true, "card"},
        {"onBackground", "Background text", "text", true, "canvas"},
        {"onSurfaceMuted", "Secondary text", "text", true, "card"},
        {"onSurfaceDisabled", "Disabled text", "text", true, {}},
        {"accentText", "Accent text", "text", true, "card"},
        {"outline", "Outline", "text", true, {}},
        {"outlineStrong", "Strong outline", "text", true, {}},
        {"shadow", "Shadow", "text", true, {}},
        {"success", "Success", "status", true, {}},
        {"onSuccess", "Success foreground", "status", true, "success"},
        {"successContainer", "Success container", "status", true, {}},
        {"onSuccessContainer", "Success container foreground", "status", true, "successContainer"},
        {"successOutline", "Success outline", "status", true, {}},
        {"warning", "Warning", "status", true, {}},
        {"onWarning", "Warning foreground", "status", true, "warning"},
        {"warningContainer", "Warning container", "status", true, {}},
        {"onWarningContainer", "Warning container foreground", "status", true, "warningContainer"},
        {"warningOutline", "Warning outline", "status", true, {}},
        {"error", "Error", "status", true, {}},
        {"onError", "Error foreground", "status", true, "error"},
        {"errorContainer", "Error container", "status", true, {}},
        {"onErrorContainer", "Error container foreground", "status", true, "errorContainer"},
        {"errorOutline", "Error outline", "status", true, {}},
        {"info", "Information", "status", true, {}},
        {"onInfo", "Information foreground", "status", true, "info"},
        {"infoContainer", "Information container", "status", true, {}},
        {"onInfoContainer", "Information container foreground", "status", true, "infoContainer"},
        {"infoOutline", "Information outline", "status", true, {}}
    };
    return result;
}

const QVector<Preset>& presets()
{
    static const QVector<Preset> result {
        {"hsd", "HyprShelld", rgb("#007d84"), rgb("#40e1d1")},
        {"blue", "Blue", rgb("#1d6fe8"), rgb("#3b82f6")},
        {"purple", "Purple", rgb("#7c3aed"), rgb("#a855f7")},
        {"pink", "Pink", rgb("#db2777"), rgb("#ec4899")},
        {"red", "Red", rgb("#dc2626"), rgb("#ef4444")},
        {"orange", "Orange", rgb("#ea580c"), rgb("#f97316")},
        {"yellow", "Yellow", rgb("#ca8a04"), rgb("#eab308")},
        {"green", "Green", rgb("#16a34a"), rgb("#22c55e")},
        {"monochrome", "Monochrome", rgb("#3f3f46"), rgb("#d4d4d8")}
    };
    return result;
}

const Role* role(const QString& id)
{
    for (const auto& candidate : roles()) {
        if (candidate.id == id)
            return &candidate;
    }
    return nullptr;
}

bool isRole(const QString& id) { return role(id) != nullptr; }
bool isPreset(const QString& id) { return findPreset(id) != nullptr; }

PalettePair defaults()
{
    static const PalettePair result {makeDefault(Mode::Light), makeDefault(Mode::Dark)};
    return result;
}

std::optional<Palette> generate(Mode mode, const QString& preset,
                                const std::optional<Rgba>& seed,
                                const QVector<Rgba>& accents,
                                const Palette& overrides, QString* error)
{
    if (error)
        error->clear();
    const auto fail = [&](const char* message) -> std::optional<Palette> {
        if (error)
            *error = QString::fromLatin1(message);
        return std::nullopt;
    };
    const auto* entry = findPreset(preset);
    if (!preset.isEmpty() && !entry)
        return fail("Unknown color preset.");
    if (seed && (!isValid(*seed) || seed->alpha != 1))
        return fail("Primary seeds must be opaque sRGB colors.");
    if (accents.size() > 3)
        return fail("At most three accent candidates are supported.");
    for (const auto& accent : accents) {
        if (!isValid(accent) || accent.alpha != 1)
            return fail("Accent candidates must be opaque sRGB colors.");
    }
    for (auto it = overrides.cbegin(); it != overrides.cend(); ++it) {
        const auto* descriptor = role(it.key());
        if (!descriptor || !isValid(it.value()) || (!descriptor->alphaAllowed && it->alpha != 1))
            return fail("Invalid color role override.");
    }
    Palette p = mode == Mode::Light ? defaults().light : defaults().dark;
    const bool rebuild = preset != "hsd" || seed.has_value() || !accents.isEmpty()
        || overrides.contains("primary");
    const bool monochrome = preset == "monochrome" && !seed && !overrides.contains("primary");
    if (rebuild) {
        Rgba primary;
        if (overrides.contains("primary"))
            primary = overrides["primary"];
        else if (seed)
            primary = *seed;
        else if (entry) {
            primary = mode == Mode::Light ? entry->lightPrimary : entry->darkPrimary;
            if (monochrome)
                primary = tone(primary, toHsl(primary).lightness, 0);
        } else
            primary = adjustedAccent(accents.isEmpty() ? Hsl {200, 0.8, 0.5} : toHsl(accents[0]), mode);
        p["primary"] = primary;
        auto secondary = toHsl(primary);
        secondary.hue += 40;
        secondary.saturation *= 0.92;
        p["secondary"] = adjustedAccent(accents.size() > 1 ? toHsl(accents[1]) : secondary, mode, monochrome);
        p["tertiary"] = accents.size() > 2
            ? adjustedAccent(toHsl(accents[2]), mode, monochrome) : companion(primary, mode, monochrome);
        p["companion"] = companion(primary, mode, monochrome);
        p["surfaceTint"] = primary;
    }
    if (rebuild || overrides.contains("companion")) {
        const auto tint = mix(p["primary"], overrides.value("companion", p["companion"]), 0.28);
        for (const auto& surface : {"canvas", "well", "card", "floating", "surfaceContainerHigh",
                                    "surfaceContainerHighest", "track", "outline"})
            p[surface] = mix(p[surface], tint, QStringLiteral("canvas") == surface ? 0.018 : 0.045);
    }
    // Override roots and containers before foreground derivation, then apply
    // every explicit override last. A changed container reanchors its text.
    for (const auto& name : {QString("primary"), QString("secondary"), QString("tertiary"), QString("companion"),
                             QString("success"), QString("warning"), QString("error"), QString("info")}) {
        const bool accentFamily = name == "primary" || name == "secondary" || name == "tertiary" || name == "companion";
        if ((rebuild && accentFamily) || overrides.contains(name) || overrides.contains(name + "Container")) {
            deriveFamily(p, name, mode, overrides, (rebuild && accentFamily) || overrides.contains(name));
            if (!accentFamily && overrides.contains(name) && !overrides.contains(name + "Outline"))
                p[name + "Outline"] = textAccent(p[name], cardBackground(p, overrides));
        }
    }
    for (auto it = overrides.cbegin(); it != overrides.cend(); ++it)
        p[it.key()] = it.value();
    if (!overrides.contains("accentText") && (rebuild || overrides.contains("card")))
        p["accentText"] = textAccent(p["primary"], cardBackground(p));
    if (overrides.contains("card")) {
        for (const auto& text : {QString("onSurface"), QString("onSurfaceMuted")}) {
            if (!overrides.contains(text) && contrastRatio(p[text], cardBackground(p)) < 4.5)
                p[text] = contrastForeground(cardBackground(p));
        }
    }
    if (overrides.contains("canvas") && !overrides.contains("onBackground")
        && contrastRatio(p["onBackground"], p["canvas"]) < 4.5)
        p["onBackground"] = contrastForeground(p["canvas"]);
    return p;
}

QVector<HistogramColor> quantize(const QVector<HistogramColor>& samples, int maximumColors)
{
    if (samples.isEmpty() || samples.size() > MaximumSamples || maximumColors < 1 || maximumColors > MaximumSwatches)
        return {};
    QMap<quint32, QVector<double>> weights;
    for (const auto& sample : samples) {
        if (!isValid(sample.color) || !std::isfinite(sample.population) || sample.population < 0
            || sample.population > MaximumSamples)
            return {};
        const double weight = sample.population * sample.color.alpha;
        if (weight == 0)
            continue;
        const auto key = static_cast<quint32>((byte(sample.color.red) << 16)
            | (byte(sample.color.green) << 8) | byte(sample.color.blue));
        weights[key].push_back(weight);
    }
    if (weights.isEmpty())
        return {};
    QMap<quint32, double> counts;
    double total = 0;
    for (auto it = weights.begin(); it != weights.end(); ++it) {
        std::sort(it->begin(), it->end());
        const double weight = std::accumulate(it->cbegin(), it->cend(), 0.0);
        total += weight;
        if (total > MaximumSamples)
            return {};
        counts[it.key()] = weight;
    }
    struct Point { std::array<int, 3> channels; double weight; quint32 key; };
    QVector<Point> points;
    points.reserve(counts.size());
    for (auto it = counts.cbegin(); it != counts.cend(); ++it)
        points.push_back({{int((it.key() >> 16) & 255), int((it.key() >> 8) & 255), int(it.key() & 255)}, it.value(), it.key()});
    struct Box { QVector<qsizetype> indices; int channel = 0; int range = 0; double weight = 0; };
    const auto measure = [&points](Box& box) {
        std::array<int, 3> lo {255, 255, 255}, hi {0, 0, 0};
        box.weight = 0;
        for (const auto index : box.indices) {
            const auto& p = points[index];
            box.weight += p.weight;
            for (int c = 0; c < 3; ++c) {
                lo[c] = std::min(lo[c], p.channels[c]);
                hi[c] = std::max(hi[c], p.channels[c]);
            }
        }
        box.range = 0;
        for (int c = 0; c < 3; ++c) {
            if (hi[c] - lo[c] > box.range) {
                box.range = hi[c] - lo[c];
                box.channel = c;
            }
        }
    };
    Box first;
    first.indices.resize(points.size());
    std::iota(first.indices.begin(), first.indices.end(), qsizetype(0));
    measure(first);
    QVector<Box> boxes {first};
    while (boxes.size() < maximumColors) {
        qsizetype chosen = -1;
        double best = -1;
        for (qsizetype i = 0; i < boxes.size(); ++i) {
            const auto& box = boxes[i];
            const double score = box.range * box.weight;
            if (box.indices.size() > 1 && score > best) {
                best = score;
                chosen = i;
            }
        }
        if (chosen < 0)
            break;
        Box a = boxes[chosen];
        const int channel = a.channel;
        std::sort(a.indices.begin(), a.indices.end(), [&](qsizetype left, qsizetype right) {
            const auto& l = points[left];
            const auto& r = points[right];
            return l.channels[channel] == r.channels[channel] ? l.key < r.key
                : l.channels[channel] < r.channels[channel];
        });
        double accumulated = 0;
        qsizetype split = 1;
        for (qsizetype i = 0; i + 1 < a.indices.size(); ++i) {
            accumulated += points[a.indices[i]].weight;
            split = i + 1;
            if (accumulated >= a.weight / 2)
                break;
        }
        Box b;
        b.indices = a.indices.mid(split);
        a.indices.resize(split);
        measure(a);
        measure(b);
        boxes[chosen] = std::move(a);
        boxes.push_back(std::move(b));
    }
    QVector<HistogramColor> result;
    for (const auto& box : boxes) {
        std::array<double, 3> sum {0, 0, 0};
        for (const auto index : box.indices) {
            for (int c = 0; c < 3; ++c)
                sum[c] += points[index].channels[c] * points[index].weight;
        }
        result.push_back({rounded({sum[0] / box.weight / 255, sum[1] / box.weight / 255,
                                   sum[2] / box.weight / 255, 1}), box.weight});
    }
    std::sort(result.begin(), result.end(), [](const auto& a, const auto& b) {
        return a.population == b.population ? hex(a.color) < hex(b.color) : a.population > b.population;
    });
    return result;
}

QVector<Rgba> selectAccents(const QVector<HistogramColor>& histogram, int maximumAccents)
{
    if (histogram.isEmpty() || histogram.size() > MaximumSwatches || maximumAccents < 1 || maximumAccents > 3)
        return {};
    double total = 0;
    for (const auto& sample : histogram) {
        if (!isValid(sample.color) || sample.color.alpha != 1 || !std::isfinite(sample.population)
            || sample.population < 0 || sample.population > MaximumSamples)
            return {};
        total += sample.population;
    }
    if (total <= 0 || total > MaximumSamples)
        return {};
    struct Candidate { Rgba color; Hsl hsl; double score; double population; };
    QVector<Candidate> candidates;
    for (const auto& sample : histogram) {
        const auto hsl = toHsl(sample.color);
        if (sample.population < total * 0.0005 || hsl.saturation < 0.30 || hsl.lightness <= 0.12 || hsl.lightness >= 0.92)
            continue;
        const double score = std::max(0.0, 1 - std::abs(hsl.lightness - 0.55) / 0.5)
            * std::pow(hsl.saturation, 1.3) * (1 + 0.08 * std::log1p(sample.population));
        candidates.push_back({sample.color, hsl, score, sample.population});
    }
    std::sort(candidates.begin(), candidates.end(), [](const auto& a, const auto& b) {
        if (a.score != b.score)
            return a.score > b.score;
        if (a.population != b.population)
            return a.population > b.population;
        return hex(a.color) < hex(b.color);
    });
    QVector<Rgba> result;
    for (const double separation : {45.0, 22.0}) {
        for (const auto& candidate : candidates) {
            if (result.size() >= maximumAccents)
                return result;
            const bool far = std::all_of(result.cbegin(), result.cend(), [&](const auto& existing) {
                const double distance = std::abs(toHsl(existing).hue - candidate.hsl.hue);
                return std::min(distance, 360 - distance) > separation;
            });
            if (far)
                result.push_back(candidate.color);
        }
    }
    return result;
}

std::optional<ColorReference> referenceFromJson(const QJsonObject& value)
{
    if (value.size() != 2 || !value["kind"].isString())
        return std::nullopt;
    if (value["kind"] == "role" && value["role"].isString() && isRole(value["role"].toString()))
        return ColorReference {value["role"].toString(), {}};
    if (value["kind"] == "literal" && value["color"].isObject()) {
        const auto color = colorFromJson(value["color"].toObject());
        if (color)
            return ColorReference {{}, *color};
    }
    return std::nullopt;
}

QJsonObject referenceToJson(const ColorReference& reference)
{
    if (!reference.role.isEmpty())
        return isRole(reference.role) ? QJsonObject {{"kind", "role"}, {"role", reference.role}} : QJsonObject {};
    return isValid(reference.literal)
        ? QJsonObject {{"kind", "literal"}, {"color", colorToJson(reference.literal)}} : QJsonObject {};
}

std::optional<Rgba> resolveReference(const ColorReference& reference, const Palette& palette)
{
    if (reference.role.isEmpty())
        return isValid(reference.literal) ? std::optional<Rgba>(reference.literal) : std::nullopt;
    if (!isRole(reference.role) || !palette.contains(reference.role) || !isValid(palette[reference.role]))
        return std::nullopt;
    return palette[reference.role];
}

QJsonObject paletteToJson(const Palette& palette)
{
    QJsonObject result;
    for (auto it = palette.cbegin(); it != palette.cend(); ++it)
        result[it.key()] = colorToJson(it.value());
    return result;
}

QJsonObject paletteToQtJson(const Palette& palette)
{
    QJsonObject result;
    for (auto it = palette.cbegin(); it != palette.cend(); ++it)
        result[it.key()] = qtArgb(it.value());
    return result;
}

std::optional<Palette> paletteFromJson(const QJsonObject& value)
{
    if (value.size() != roles().size())
        return std::nullopt;
    Palette result;
    for (const auto& descriptor : roles()) {
        if (!value[descriptor.id].isObject())
            return std::nullopt;
        const auto color = colorFromJson(value[descriptor.id].toObject(), descriptor.alphaAllowed);
        if (!color)
            return std::nullopt;
        result[descriptor.id] = *color;
    }
    return result;
}

QJsonObject pairToObject(const PalettePair& value)
{
    return {{"light", paletteToJson(value.light)}, {"dark", paletteToJson(value.dark)}};
}

std::optional<PalettePair> pairFromObject(const QJsonObject& value)
{
    if (value.size() != 2 || !value["light"].isObject() || !value["dark"].isObject())
        return std::nullopt;
    const auto light = paletteFromJson(value["light"].toObject());
    const auto dark = paletteFromJson(value["dark"].toObject());
    if (!light || !dark)
        return std::nullopt;
    return PalettePair {*light, *dark};
}

QJsonObject applicationColors(const PalettePair& palettes, Mode mode)
{
    const Palette& p = mode == Mode::Light ? palettes.light : palettes.dark;
    const Palette& other = mode == Mode::Light ? palettes.dark : palettes.light;
    const auto background = composite(p.value("canvas"), mode == Mode::Light ? defaults().light["canvas"] : defaults().dark["canvas"]);
    const auto opaque = [&](const Rgba& color) { return rounded(composite(color, background)); };
    QMap<QString, Rgba> output {
        {"base", p.value("canvas")}, {"sheet", p.value("card")}, {"muted", p.value("track")},
        {"panel", p.value("well")}, {"panelHigh", p.value("surfaceContainerHigh")},
        {"panelHighest", p.value("surfaceContainerHighest")},
        {"panelLow", mix(opaque(p.value("well")), opaque(p.value("card")), 0.5)},
        {"panelLowest", mode == Mode::Dark ? mix(background, rgb("#000000"), 0.3) : p.value("floating")},
        {"baseDim", mode == Mode::Dark ? p.value("canvas") : p.value("surfaceContainerHighest")},
        {"sheetBright", p.value("floating")}, {"tint", p.value("surfaceTint")},
        {"text", p.value("onSurface")}, {"onBase", p.value("onBackground")},
        {"subtext", rounded(composite(p.value("onSurfaceMuted"), opaque(p.value("card"))))},
        {"line", rounded(composite(p.value("outline"), opaque(p.value("card"))))},
        {"invSheet", other.value("card")}, {"invText", other.value("onSurface")},
        {"invPrimary", other.value("primary")}, {"scrim", rgb("#000000")},
        {"shadow", p.value("shadow")}, {"seed", p.value("primary")}
    };
    output["lineDim"] = mix(output["line"], background, 0.4);
    for (const auto& name : {QString("primary"), QString("secondary"), QString("tertiary"), QString("companion"), QString("error")}) {
        const QString on = QStringLiteral("on") + name.front().toUpper() + name.mid(1);
        output[name] = p.value(name);
        output[on] = rounded(composite(p.value(on), opaque(p.value(name))));
        output[name + "Box"] = p.value(name + "Container");
        output[on + "Box"] = rounded(composite(p.value(on + "Container"), opaque(p.value(name + "Container"))));
        if (name == "primary" || name == "secondary" || name == "tertiary") {
            const auto lightBase = palettes.light.value(name);
            output[name + "Fixed"] = palettes.light.value(name + "Container");
            output[name + "FixedDim"] = lightBase;
            output[on + "Fixed"] = tone(lightBase, 0.15);
            output[on + "FixedAlt"] = tone(lightBase, 0.30);
        }
    }
    QJsonObject result;
    for (auto it = output.cbegin(); it != output.cend(); ++it)
        result[it.key()] = hex(opaque(it.value()));
    return result;
}

QJsonObject ansiColors(const Palette& palette, Mode mode)
{
    const auto background = composite(palette.value("canvas"), mode == Mode::Light ? defaults().light["canvas"] : defaults().dark["canvas"]);
    const auto opaque = [&](const QString& name) { return rounded(composite(palette.value(name), background)); };
    const auto bg = opaque("canvas"), text = opaque("onSurface");
    std::array<Rgba, 16> values;
    values[0] = mode == Mode::Dark ? bg : text;
    values[1] = opaque("error");
    values[2] = opaque("success");
    values[3] = opaque("warning");
    values[4] = opaque("info");
    values[5] = opaque("tertiary");
    values[6] = opaque("primary");
    values[7] = mode == Mode::Dark ? mix(text, bg, 0.25) : mix(bg, text, 0.15);
    values[8] = mode == Mode::Dark ? mix(bg, text, 0.35) : mix(text, bg, 0.35);
    for (int i = 1; i <= 6; ++i)
        values[i + 8] = tone(values[i], toHsl(values[i]).lightness + (mode == Mode::Dark ? 0.10 : -0.08));
    values[15] = mode == Mode::Dark ? text : bg;
    QJsonObject result;
    for (int i = 0; i < 16; ++i)
        result["color" + QString::number(i)] = hex(values[i]);
    return result;
}

QJsonObject exportData(const PalettePair& palettes, Mode activeMode)
{
    const auto light = applicationColors(palettes, Mode::Light), dark = applicationColors(palettes, Mode::Dark);
    const auto lightAnsi = ansiColors(palettes.light, Mode::Light), darkAnsi = ansiColors(palettes.dark, Mode::Dark);
    return {{"algorithmVersion", AlgorithmVersion}, {"palettes", pairToObject(palettes)},
            {"colors", QJsonObject {{"light", light}, {"dark", dark}, {"current", activeMode == Mode::Light ? light : dark}}},
            {"ansi16", QJsonObject {{"light", lightAnsi}, {"dark", darkAnsi}, {"current", activeMode == Mode::Light ? lightAnsi : darkAnsi}}}};
}

QStringList contrastWarnings(const Palette& palette)
{
    QStringList result;
    for (const auto& descriptor : roles()) {
        if (descriptor.backgroundRole.isEmpty() || !palette.contains(descriptor.id) || !palette.contains(descriptor.backgroundRole))
            continue;
        const auto canvas = composite(palette.value("canvas"), {1, 1, 1, 1});
        const auto background = descriptor.backgroundRole == "canvas" ? canvas
            : descriptor.backgroundRole == "card" ? cardBackground(palette)
            : composite(palette[descriptor.backgroundRole], cardBackground(palette));
        if (contrastRatio(palette[descriptor.id], background) < 4.5)
            result.push_back(descriptor.id);
    }
    return result;
}

} // namespace HyprShelld::Colors
