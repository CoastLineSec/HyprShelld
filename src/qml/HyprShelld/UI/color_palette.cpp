#include "color_palette.h"

#include "color/color_core.h"
#include "config/color_config.h"

#include <QJsonArray>
#include <QJsonDocument>

#include <cmath>

namespace HyprShelld {
namespace {

QVariantMap qmlPalettes(const Colors::PalettePair& pair)
{
    return {{"light", Colors::paletteToQml(pair.light).toVariantMap()},
            {"dark", Colors::paletteToQml(pair.dark).toVariantMap()}};
}

std::optional<ColorConfig> preferencesFromMap(const QVariantMap& value, QString& error)
{
    return colorConfigFromJson(QString::fromUtf8(
        QJsonDocument(QJsonObject::fromVariantMap(value)).toJson(QJsonDocument::Compact)), error);
}

std::optional<QVector<Colors::Rgba>> sourceAccents(const QJsonValue& source)
{
    if (!source.isObject())
        return std::nullopt;
    const auto object = source.toObject();
    if (!object["swatches"].isArray())
        return std::nullopt;
    const auto entries = object["swatches"].toArray();
    if (entries.isEmpty() || entries.size() > Colors::MaximumSwatches)
        return std::nullopt;
    QVector<Colors::HistogramColor> histogram;
    double total = 0;
    for (const auto& entry : entries) {
        if (!entry.isObject())
            return std::nullopt;
        const auto sample = entry.toObject();
        if (sample.size() != 2 || !sample["color"].isObject() || !sample["population"].isDouble())
            return std::nullopt;
        const auto color = Colors::colorFromJson(sample["color"].toObject(), false);
        const double population = sample["population"].toDouble();
        if (!color || !std::isfinite(population) || population <= 0 || population > Colors::MaximumSamples)
            return std::nullopt;
        total += population;
        if (total > Colors::MaximumSamples)
            return std::nullopt;
        histogram.push_back({*color, population});
    }
    return Colors::selectAccents(histogram);
}

} // namespace

ColorPalette::ColorPalette(QObject* parent) : QObject(parent) {}

QVariantMap ColorPalette::defaultPalettes() const
{
    return qmlPalettes(Colors::defaultPair());
}

QVariantList ColorPalette::roles() const
{
    QVariantList result;
    for (const auto& role : Colors::roles())
        result.push_back(QVariantMap {{"id", role.id}, {"label", role.label}, {"group", role.group},
            {"alphaAllowed", role.alphaAllowed}, {"backgroundRole", role.backgroundRole}});
    return result;
}

QVariantList ColorPalette::presets() const
{
    QVariantList result;
    for (const auto& preset : Colors::presets()) {
        // Show the actual generated swatch, including achromatic Monochrome.
        const auto light = Colors::generate(Colors::Mode::Light, preset.id);
        const auto dark = Colors::generate(Colors::Mode::Dark, preset.id);
        result.push_back(QVariantMap {{"id", preset.id}, {"label", preset.label},
            {"light", Colors::hex(light->value("primary"))}, {"dark", Colors::hex(dark->value("primary"))}});
    }
    return result;
}

QVariantMap ColorPalette::colorValue(const QColor& color) const
{
    if (!color.isValid())
        return {};
    const auto rgb = color.toRgb();
    return Colors::colorToJson({rgb.redF(), rgb.greenF(), rgb.blueF(), rgb.alphaF()}).toVariantMap();
}

QColor ColorPalette::valueColor(const QVariantMap& value) const
{
    const auto color = Colors::colorFromJson(QJsonObject::fromVariantMap(value));
    return color ? QColor::fromRgbF(color->red, color->green, color->blue, color->alpha) : QColor {};
}

QString ColorPalette::validate(const QVariantMap& preferences) const
{
    QString error;
    preferencesFromMap(preferences, error);
    return error;
}

QVariantMap ColorPalette::resolve(const QVariantMap& preferences, const QVariantMap& sources) const
{
    QString error;
    const auto config = preferencesFromMap(preferences, error);
    auto pair = Colors::defaultPair();
    QVariantMap result {{"valid", false}, {"error", error}, {"palettes", qmlPalettes(pair)},
        {"warnings", QStringList {}}, {"sourceReady", false}, {"sourceError", QString {}}};
    if (!config)
        return result;
    QVector<Colors::Rgba> lightAccents, darkAccents;
    bool sourceReady = true;
    if (config->source == "wallpaper") {
        const auto input = QJsonObject::fromVariantMap(sources);
        const auto light = sourceAccents(input["light"]);
        const auto dark = sourceAccents(input["dark"]);
        sourceReady = light.has_value() && dark.has_value();
        if (sourceReady) {
            lightAccents = *light;
            darkAccents = *dark;
        } else
            result["sourceError"] = QStringLiteral("Both source images must be analyzed before the wallpaper palette is ready.");
    }
    const QString preset = config->source == "preset" ? config->preset
        : sourceReady ? QString {} : QStringLiteral("hsd");
    const auto lightSeed = config->source == "custom" ? Colors::parseHex(config->custom.light) : std::nullopt;
    const auto darkSeed = config->source == "custom" ? Colors::parseHex(config->custom.dark) : std::nullopt;
    const auto light = Colors::generate(Colors::Mode::Light, preset, lightSeed, lightAccents, config->lightOverrides, &error);
    const auto dark = Colors::generate(Colors::Mode::Dark, preset, darkSeed, darkAccents, config->darkOverrides, &error);
    if (!light || !dark) {
        result["error"] = error;
        return result;
    }
    pair = {*light, *dark};
    QStringList warnings;
    for (const auto& id : Colors::contrastWarnings(pair.light))
        warnings.push_back("light:" + id);
    for (const auto& id : Colors::contrastWarnings(pair.dark))
        warnings.push_back("dark:" + id);
    result["valid"] = true;
    result["error"] = QString {};
    result["palettes"] = qmlPalettes(pair);
    result["warnings"] = warnings;
    result["sourceReady"] = sourceReady;
    return result;
}

} // namespace HyprShelld
