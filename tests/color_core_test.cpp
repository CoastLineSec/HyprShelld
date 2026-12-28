#include "color/color_core.h"

#include <QJsonDocument>
#include <QSet>
#include <QtTest>

#include <algorithm>
#include <cmath>
#include <limits>

using namespace HyprShelld::Colors;

namespace {
Rgba color(const char* value) { return *parseHex(QString::fromLatin1(value)); }
bool near(double a, double b) { return std::abs(a - b) < 0.00000001; }
}

class ColorCoreTest final : public QObject {
    Q_OBJECT

private slots:
    void strictColorGrammar();
    void explicitChannelOrder();
    void conversionRoundTrips();
    void alphaAndContrast();
    void defaultsPreserveExistingRoles();
    void registryIsComplete();
    void curatedSeedsAndMonochrome();
    void generatedFormula();
    void overridesReanchorAndRemainIndependent();
    void generatedTextAndExactOverrides();
    void rejectsInvalidGeneration();
    void quantizerBoundsAndAlpha();
    void quantizerDeterministic();
    void vibrancyPopulationAndHueSelection();
    void referencesRemainLive();
    void serializationAndExports();
};

void ColorCoreTest::strictColorGrammar()
{
    QVERIFY(parseHex("#aAbBcC"));
    for (const auto& value : {"abc", "#abc", "#12345", "#11223344", "red", "112233", " #112233", "#112233\n", "#gg0000"})
        QVERIFY2(!parseHex(QString::fromLatin1(value)), value);
    const QJsonObject valid {{"rgb", "#123456"}, {"opacity", 0.25}};
    QVERIFY(colorFromJson(valid));
    QVERIFY(!colorFromJson(valid, false));
    QCOMPARE(colorToJson(*colorFromJson(valid)), valid);
    for (const auto& invalid : {
             QJsonObject {{"rgb", "#123456"}},
             QJsonObject {{"rgb", "#123456"}, {"opacity", "1"}},
             QJsonObject {{"rgb", "#123456"}, {"opacity", true}},
             QJsonObject {{"rgb", "#123456"}, {"opacity", -0.01}},
             QJsonObject {{"rgb", "#123456"}, {"opacity", 1.01}},
             QJsonObject {{"rgb", "#123456"}, {"opacity", 1}, {"extra", 1}}})
        QVERIFY(!colorFromJson(invalid));
    QVERIFY(!isValid({0, 0, 0, std::numeric_limits<double>::quiet_NaN()}));
    QVERIFY(!isValid({0, std::numeric_limits<double>::infinity(), 0, 1}));
    QVERIFY(!isValid({-0.1, 0, 0, 1}));
}

void ColorCoreTest::explicitChannelOrder()
{
    const auto value = *parseQtArgb("#80123456");
    QCOMPARE(hex(value), QString("#123456"));
    QCOMPARE(qtArgb(value), QString("#80123456"));
    QCOMPARE(hyprlandRgba(value), QString("rgba(12345680)"));
    QCOMPARE(cssRgb({1, 0, 0.5, 0.5}), QString("rgba(255, 0, 128, 0.5)"));
    QCOMPARE(cssHsl({1, 0, 0, 0.25}), QString("hsla(0, 100%, 50%, 0.25)"));
    QCOMPARE(hsvText({0, 1, 0, 1}), QString("hsva(120, 100%, 100%, 1)"));
    QCOMPARE(cmykText({0, 0, 0, 1}), QString("cmyk(0%, 0%, 0%, 100%)"));
    QCOMPARE(cmykText({1, 1, 1, 1}), QString("cmyk(0%, 0%, 0%, 0%)"));
    for (const auto& value : {"#123456", "80123456", "x80123456", "#zz123456", "#80zz3456"})
        QVERIFY(!parseQtArgb(QString::fromLatin1(value)));
}

void ColorCoreTest::conversionRoundTrips()
{
    for (int red = 0; red <= 255; red += 17) {
        for (int green = 0; green <= 255; green += 17) {
            for (int blue = 0; blue <= 255; blue += 17) {
                const Rgba original {red / 255.0, green / 255.0, blue / 255.0, 0.37};
                const auto a = fromHsl(toHsl(original), original.alpha);
                const auto b = fromHsv(toHsv(original), original.alpha);
                QVERIFY(near(a.red, original.red) && near(a.green, original.green) && near(a.blue, original.blue));
                QVERIFY(near(b.red, original.red) && near(b.green, original.green) && near(b.blue, original.blue));
                QCOMPARE(a.alpha, original.alpha);
                QCOMPARE(b.alpha, original.alpha);
            }
        }
    }
    QCOMPARE(hex(fromHsl({-40, 1, 0.5})), hex(fromHsl({320, 1, 0.5})));
    QCOMPARE(hex(fromHsv({720, 1, 1})), QString("#ff0000"));
    QCOMPARE(toHsl({0.5, 0.5, 0.5, 1}).saturation, 0.0);
    QCOMPARE(toHsv({0, 0, 0, 1}).saturation, 0.0);
    QVERIFY(isValid(fromHsl({std::numeric_limits<double>::infinity(), -1, 3})));
}

void ColorCoreTest::alphaAndContrast()
{
    const auto result = composite({1, 0, 0, 0.5}, {0, 0, 1, 1});
    QCOMPARE(result, (Rgba {0.5, 0, 0.5, 1}));
    QCOMPARE(composite({1, 0, 0, 0}, {0, 1, 0, 0}), (Rgba {0, 0, 0, 0}));
    QVERIFY(near(contrastRatio(color("#000000"), color("#ffffff")), 21));
    QCOMPARE(contrastRatio({1, 0, 0, 0}, color("#ffffff")), 1.0);
    QCOMPARE(hex(contrastForeground(color("#a855f7"))), QString("#000000"));
    QVERIFY(contrastRatio(color("#000000"), color("#a855f7")) > 5.3);
    QVERIFY(contrastRatio(color("#ffffff"), color("#a855f7")) < 4);
}

void ColorCoreTest::defaultsPreserveExistingRoles()
{
    const auto pair = defaults();
    const QMap<QString, QStringList> expected {
        {"well", {"#eef2f6", "#1a1b1d"}}, {"canvas", {"#fcfdfe", "#222324"}},
        {"card", {"#f3f6f9", "#2c2d2f"}}, {"floating", {"#f4f7fa", "#191a1b"}},
        {"track", {"#cbd0d6", "#494b4e"}}, {"onSurface", {"#172129", "#f4f5f6"}},
        {"onSurfaceMuted", {"#4f5b67", "#bec1c5"}}, {"onSurfaceDisabled", {"#697682", "#a2a7ad"}},
        {"outline", {"#76838c", "#65676b"}}, {"outlineStrong", {"#535e65", "#90949a"}},
        {"primary", {"#007d84", "#40e1d1"}}, {"onPrimary", {"#ffffff", "#092725"}},
        {"primaryContainer", {"#cce9eb", "#19413f"}}, {"onPrimaryContainer", {"#0d4848", "#bbf6f2"}},
        {"success", {"#23643b", "#68d391"}}, {"successContainer", {"#c4e8cf", "#193224"}},
        {"onSuccessContainer", {"#163e27", "#a9e6bc"}}, {"successOutline", {"#397a50", "#568f69"}},
        {"warning", {"#7a4600", "#f6ad55"}}, {"warningContainer", {"#f0d3a8", "#33251a"}},
        {"onWarningContainer", {"#482800", "#ffd5a1"}}, {"warningOutline", {"#8a5311", "#8b6b43"}},
        {"error", {"#9b2439", "#fb7185"}}, {"errorContainer", {"#efc7ce", "#382125"}},
        {"onErrorContainer", {"#5b1422", "#ffb8c3"}}, {"errorOutline", {"#a93a4e", "#9b5360"}},
        {"info", {"#175f84", "#8fd4ff"}}, {"infoContainer", {"#c5e4f2", "#192d39"}},
        {"onInfoContainer", {"#123d54", "#b9e7ff"}}, {"infoOutline", {"#347594", "#4b7890"}}
    };
    for (auto it = expected.cbegin(); it != expected.cend(); ++it) {
        QCOMPARE(hex(pair.light[it.key()]), it.value()[0]);
        QCOMPARE(hex(pair.dark[it.key()]), it.value()[1]);
    }
    QCOMPARE(qtArgb(pair.light["shadow"]), QString("#50000000"));
    QCOMPARE(qtArgb(pair.dark["shadow"]), QString("#a0000000"));
    QCOMPARE(*generate(Mode::Light, "hsd"), pair.light);
    QCOMPARE(*generate(Mode::Dark, "hsd"), pair.dark);
}

void ColorCoreTest::registryIsComplete()
{
    const auto pair = defaults();
    QCOMPARE(roles().size(), 52);
    QCOMPARE(pair.light.size(), roles().size());
    QCOMPARE(pair.dark.size(), roles().size());
    QSet<QString> names;
    for (const auto& descriptor : roles()) {
        QVERIFY(!names.contains(descriptor.id));
        names.insert(descriptor.id);
        QVERIFY(!descriptor.label.isEmpty());
        QVERIFY(isRole(descriptor.id));
        QVERIFY(pair.light.contains(descriptor.id));
        QVERIFY(pair.dark.contains(descriptor.id));
        QVERIFY(descriptor.backgroundRole.isEmpty() || isRole(descriptor.backgroundRole));
    }
    QVERIFY(!isRole("background")); // canonical canvas, not an ambiguous alias
    QVERIFY(!isRole("card.color"));
    QCOMPARE(presets().size(), 9);
}

void ColorCoreTest::curatedSeedsAndMonochrome()
{
    for (const auto& preset : presets()) {
        const auto light = generate(Mode::Light, preset.id);
        const auto dark = generate(Mode::Dark, preset.id);
        QVERIFY(light && dark);
        if (preset.id != "monochrome") {
            QCOMPARE(hex(light->value("primary")), hex(preset.lightPrimary));
            QCOMPARE(hex(dark->value("primary")), hex(preset.darkPrimary));
        } else {
            for (const auto* palette : {&*light, &*dark}) {
                for (const auto& name : {"primary", "secondary", "tertiary", "companion", "primaryContainer", "companionContainer"})
                    QCOMPARE(toHsl(palette->value(QString::fromLatin1(name))).saturation, 0.0);
                QVERIFY(toHsl(palette->value("error")).saturation > 0.1);
            }
        }
    }
    const auto custom = generate(Mode::Dark, "monochrome", color("#123456"));
    QCOMPARE(hex(custom->value("primary")), QString("#123456"));
}

void ColorCoreTest::generatedFormula()
{
    for (const auto mode : {Mode::Light, Mode::Dark}) {
        const auto palette = generate(mode);
        QVERIFY(palette);
        const auto primary = toHsl(palette->value("primary"));
        QVERIFY(std::abs(primary.hue - 200) < 0.5);
        QVERIFY(std::abs(primary.saturation - 0.8) < 0.01);
        QVERIFY(std::abs(primary.lightness - (mode == Mode::Light ? 0.5 : 0.52)) < 0.003);
        const auto seed = color("#33ccff");
        const auto seeded = generate(mode, {}, seed);
        QCOMPARE(hex(seeded->value("primary")), QString("#33ccff"));
        const auto comp = toHsl(seeded->value("companion"));
        const auto distance = std::fmod(toHsl(seed).hue - comp.hue + 360, 360.0);
        QVERIFY(std::abs(distance - 40) < 1);
        const auto containerHsl = toHsl(seeded->value("primaryContainer"));
        QVERIFY(std::abs(containerHsl.lightness - (mode == Mode::Dark ? 0.24 : 0.86)) < 0.003);
        const auto selected = generate(mode, {}, seed, {color("#ff0000"), color("#00ff00"), color("#0000ff")});
        QVERIFY(std::abs(toHsl(selected->value("secondary")).hue - 120) < 1);
        QVERIFY(std::abs(toHsl(selected->value("tertiary")).hue - 240) < 1);
        QCOMPARE(selected->value("companion"), seeded->value("companion"));
    }
    QCOMPARE(hex(generate(Mode::Dark, {}, color("#33ccff"))->value("companion")), QString("#42f0a7"));
}

void ColorCoreTest::overridesReanchorAndRemainIndependent()
{
    const auto before = defaults().dark;
    const Palette edits {{"primary", color("#ff8800")}, {"onPrimary", color("#abcdef")},
                         {"surfaceTint", color("#112233")}, {"surfaceContainerHigh", color("#135790")},
                         {"onBackground", color("#246810")}, {"success", color("#22aabb")}};
    const auto after = generate(Mode::Dark, "hsd", {}, {}, edits);
    QVERIFY(after);
    for (auto it = edits.cbegin(); it != edits.cend(); ++it)
        QCOMPARE(after->value(it.key()), it.value());
    QVERIFY(after->value("primaryContainer") != before["primaryContainer"]);
    QVERIFY(after->value("companion") != before["companion"]);
    QVERIFY(after->value("successContainer") != before["successContainer"]);
    QVERIFY(after->value("card") != before["card"]);
    auto explicitSurface = edits;
    explicitSurface["card"] = before["card"];
    QCOMPARE(generate(Mode::Dark, "hsd", {}, {}, explicitSurface)->value("card"), before["card"]);
    QCOMPARE(after->value("onSurface"), before["onSurface"]);
    const auto box = generate(Mode::Dark, "hsd", {}, {}, {{"primaryContainer", color("#ffffff")}});
    QCOMPARE(hex(box->value("onPrimaryContainer")), QString("#000000"));
    QCOMPARE(box->value("primary"), before["primary"]);
}

void ColorCoreTest::generatedTextAndExactOverrides()
{
    const auto palette = generate(Mode::Light, {}, color("#ffff00"));
    QCOMPARE(hex(palette->value("primary")), QString("#ffff00"));
    QVERIFY(contrastRatio(palette->value("accentText"), palette->value("card")) >= 4.5);
    QVERIFY(contrastRatio(palette->value("onPrimary"), palette->value("primary")) >= 4.5);
    const auto overridden = generate(Mode::Light, {}, color("#ffff00"), {}, {{"onPrimary", color("#ffff00")}});
    QCOMPARE(hex(overridden->value("onPrimary")), QString("#ffff00"));
    QVERIFY(contrastWarnings(*overridden).contains("onPrimary"));
    const auto changed = generate(Mode::Dark, "hsd", {}, {}, {{"card", color("#ffffff")}, {"canvas", color("#ffffff")}});
    QVERIFY(contrastRatio(changed->value("onSurface"), changed->value("card")) >= 4.5);
    QVERIFY(contrastRatio(changed->value("onBackground"), changed->value("canvas")) >= 4.5);
    const auto transparent = generate(Mode::Dark, "hsd", {}, {}, {{"secondary", {1, 1, 1, 0}}});
    QCOMPARE(hex(transparent->value("onSecondary")), QString("#ffffff"));
    QVERIFY(!contrastWarnings(*transparent).contains("onSecondary"));
    const auto clearCard = generate(Mode::Dark, "hsd", {}, {}, {{"card", {1, 1, 1, 0}}});
    QVERIFY(!contrastWarnings(*clearCard).contains("onSurface"));
}

void ColorCoreTest::rejectsInvalidGeneration()
{
    QString error;
    QVERIFY(!generate(Mode::Dark, "invalid", {}, {}, {}, &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(!generate(Mode::Dark, {}, Rgba {0, 0, 0, 0.5}));
    QVERIFY(!generate(Mode::Dark, {}, {}, {}, {{"unsupported", color("#123456")}}));
    QVERIFY(!generate(Mode::Dark, {}, {}, {}, {{"primary", {0, 0, 0, 0.5}}}));
    QVERIFY(!generate(Mode::Dark, {}, {}, QVector<Rgba>(4)));
    QVERIFY(!generate(Mode::Dark, {}, {}, {{0, 0, 0, 0.5}}));
    QVERIFY(generate(Mode::Dark, "hsd", {}, {}, {}, &error));
    QVERIFY(error.isEmpty());
}

void ColorCoreTest::quantizerBoundsAndAlpha()
{
    QCOMPARE(quantize({{{1, 0, 0, 0}, 1}, {{0, 1, 0, 0.5}, 2}}),
             (QVector<HistogramColor> {{{0, 1, 0, 1}, 1}}));
    QVERIFY(quantize(QVector<HistogramColor>(MaximumSamples + 1)).isEmpty());
    QVERIFY(quantize({{color("#ff0000"), MaximumSamples + 1.0}}).isEmpty());
    QVERIFY(quantize({{color("#ff0000"), -1}}).isEmpty());
    QVERIFY(quantize({{color("#ff0000"), std::numeric_limits<double>::infinity()}}).isEmpty());
    QVERIFY(quantize({{color("#ff0000"), 1}}, 0).isEmpty());
    QVERIFY(quantize({{color("#ff0000"), 1}}, 33).isEmpty());
    QVERIFY(quantize({{{1, 0, 0, 0}, 1}}).isEmpty());
    const auto mixed = quantize({{color("#ff0000"), 3}, {color("#0000ff"), 1}}, 1);
    QCOMPARE(mixed.size(), 1);
    QCOMPARE(hex(mixed[0].color), QString("#bf0040"));
    QCOMPARE(mixed[0].population, 4.0);
}

void ColorCoreTest::quantizerDeterministic()
{
    QVector<HistogramColor> samples;
    for (int i = 0; i < 600; ++i)
        samples.push_back({{(i % 251) / 250.0, (i % 173) / 172.0, (i % 97) / 96.0, (i % 7) / 6.0}, 1});
    const auto result = quantize(samples);
    QCOMPARE(result.size(), 32);
    std::reverse(samples.begin(), samples.end());
    QCOMPARE(quantize(samples), result);
    double population = 0;
    for (const auto& item : result) {
        population += item.population;
        QVERIFY(isValid(item.color));
        QCOMPARE(item.color.alpha, 1.0);
    }
    double expected = 0;
    for (const auto& item : samples)
        expected += item.color.alpha;
    QVERIFY(std::abs(population - expected) < 0.0000001);
}

void ColorCoreTest::vibrancyPopulationAndHueSelection()
{
    auto result = selectAccents({{color("#777777"), 9990}, {color("#ff3333"), 10}});
    QCOMPARE(result.size(), 1);
    QCOMPARE(hex(result[0]), QString("#ff3333"));
    QVERIFY(selectAccents({{color("#777777"), 9999}, {color("#ff3333"), 1}}).isEmpty());
    result = selectAccents({{fromHsl({0, 0.8, 0.55}), 100}, {fromHsl({30, 0.8, 0.55}), 100},
                            {fromHsl({120, 0.8, 0.55}), 100}});
    QCOMPARE(result.size(), 3); // relaxed second pass admits 30-degree neighbor
    auto separated = selectAccents({{fromHsl({359, 0.8, 0.55}), 100}, {fromHsl({1, 0.8, 0.55}), 100}});
    QCOMPARE(separated.size(), 1);
    const QVector<HistogramColor> ties {{color("#ff0000"), 10}, {color("#00ff00"), 10}, {color("#0000ff"), 10}};
    auto reverse = ties;
    std::reverse(reverse.begin(), reverse.end());
    QCOMPARE(selectAccents(ties), selectAccents(reverse));
    QVERIFY(selectAccents(QVector<HistogramColor>(33)).isEmpty());
    QVERIFY(selectAccents({{color("#ff0000"), 1}}, 4).isEmpty());
    QVERIFY(selectAccents({{color("#ff0000"), 0}}).isEmpty());
}

void ColorCoreTest::referencesRemainLive()
{
    const auto ref = referenceFromJson({{"kind", "role"}, {"role", "companion"}});
    QVERIFY(ref);
    const auto first = generate(Mode::Dark, "blue"), second = generate(Mode::Dark, "orange");
    QVERIFY(resolveReference(*ref, *first) != resolveReference(*ref, *second));
    const auto literal = referenceFromJson({{"kind", "literal"}, {"color", colorToJson(color("#123456"))}});
    QVERIFY(literal);
    QCOMPARE(resolveReference(*literal, *first), resolveReference(*literal, *second));
    QCOMPARE(referenceFromJson(referenceToJson(*ref)), ref);
    QCOMPARE(referenceFromJson(referenceToJson(*literal)), literal);
    QVERIFY(!referenceFromJson({{"kind", "role"}, {"role", "missing"}}));
    QVERIFY(!referenceFromJson({{"kind", "role"}, {"role", "primary"}, {"color", QJsonObject {}}}));
    QVERIFY(!resolveReference(*ref, {}));
}

void ColorCoreTest::serializationAndExports()
{
    auto pair = defaults();
    QCOMPARE(pairFromObject(pairToObject(pair)), std::optional<PalettePair>(pair));
    auto broken = pairToObject(pair);
    broken["extra"] = 1;
    QVERIFY(!pairFromObject(broken));
    auto missing = paletteToJson(pair.light);
    missing.remove("outline");
    QVERIFY(!paletteFromJson(missing));
    pair.dark = *generate(Mode::Dark, "purple", {}, {},
        {{"onPrimary", color("#123456")}, {"surfaceTint", color("#aabbcc")}, {"outline", {1, 0, 0, 0.5}}});
    const auto app = applicationColors(pair, Mode::Dark);
    QCOMPARE(app.size(), 54);
    QCOMPARE(app["onPrimary"].toString(), QString("#123456"));
    QCOMPARE(app["tint"].toString(), QString("#aabbcc"));
    QCOMPARE(app["line"].toString(), QString("#98181c"));
    for (auto it = app.constBegin(); it != app.constEnd(); ++it)
        QVERIFY(parseHex(it.value().toString()));
    const auto ansi = ansiColors(pair.dark, Mode::Dark);
    QCOMPARE(ansi.size(), 16);
    QCOMPARE(ansi["color6"].toString(), hex(pair.dark["primary"]));
    const auto exported = exportData(pair, Mode::Light);
    const auto names = exported["colors"].toObject();
    QCOMPARE(names["current"], names["light"]);
    QCOMPARE(paletteToQtJson(pair.light)["shadow"].toString(), QString("#50000000"));
    const auto lightApp = applicationColors(pair, Mode::Light);
    QCOMPARE(app["primaryFixed"], lightApp["primaryFixed"]);
}

QTEST_GUILESS_MAIN(ColorCoreTest)
#include "color_core_test.moc"
