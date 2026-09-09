#include "config/color_config.h"

#include <QtTest>

using namespace HyprShelld;

class ColorConfigTest final : public QObject {
  Q_OBJECT

private slots:
  void defaultRoundTripAndClosedPresets() {
    QString error;
    const ColorConfig defaults;
    QVERIFY(isValidColorConfig(defaults));
    QCOMPARE(defaults.source, QStringLiteral("preset"));
    QCOMPARE(defaults.preset, QStringLiteral("hsd"));
    QCOMPARE(*colorConfigFromJson(colorConfigToJson(defaults), error), defaults);
    for (const auto &preset : Colors::presets()) {
      auto config = defaults;
      config.preset = preset.id;
      const auto parsed = colorConfigFromJson(colorConfigToJson(config), error);
      QVERIFY2(parsed, qPrintable(error));
      QCOMPARE(*parsed, config);
    }
  }

  void allRoleOverridesRetainAlphaWhereSupported() {
    ColorConfig config;
    for (const auto &role : Colors::roles()) {
      const auto color = *Colors::parseHex(QStringLiteral("#abcdef"));
      config.lightOverrides.insert(role.id, color);
      auto dark = color;
      dark.alpha = role.alphaAllowed ? 0.375 : 1;
      config.darkOverrides.insert(role.id, dark);
    }
    QString error;
    const auto parsed = colorConfigFromJson(colorConfigToJson(config), error);
    QVERIFY2(parsed, qPrintable(error));
    QCOMPARE(*parsed, config);
    auto invalid = config;
    invalid.darkOverrides[QStringLiteral("primary")].alpha = 0.5;
    QVERIFY(!isValidColorConfig(invalid));
    QVERIFY(!colorConfigFromJson(colorConfigToJson(invalid), error));
    invalid = config;
    invalid.lightOverrides.insert(QStringLiteral("arbitrary"), {});
    QVERIFY(!colorConfigFromJson(colorConfigToJson(invalid), error));
  }

  void inactiveChoicesAndOfflinePathsRemainSaved() {
    ColorConfig config;
    config.preset = QStringLiteral("purple");
    config.custom = {QStringLiteral("#123456"), QStringLiteral("#aabbcc")};
    config.wallpaper = {QStringLiteral("images"), QStringLiteral("DP-99"),
                        QStringLiteral("/missing/雪, image.png"), QStringLiteral("/missing/night.jpg")};
    QString error;
    for (const auto &source : {QStringLiteral("preset"), QStringLiteral("custom"), QStringLiteral("wallpaper")}) {
      config.source = source;
      const auto parsed = colorConfigFromJson(colorConfigToJson(config), error);
      QVERIFY2(parsed, qPrintable(error));
      QCOMPARE(*parsed, config);
    }
    config.wallpaper.darkPath.clear();
    QVERIFY(!isValidColorConfig(config));
    config.source = QStringLiteral("custom");
    QVERIFY(isValidColorConfig(config));
    config.wallpaper.lightPath = QStringLiteral("relative.png");
    QVERIFY(!isValidColorConfig(config));
  }

  void rejectsMalformedGrammar_data() {
    QTest::addColumn<QString>("json");
    const auto defaults = colorConfigToObject({});
    const auto encode = [](const QJsonObject &object) {
      return QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact));
    };
    for (const auto &key : defaults.keys()) {
      auto object = defaults;
      object.remove(key);
      QTest::newRow(qPrintable(QStringLiteral("missing-") + key)) << encode(object);
      object = defaults;
      object.insert(key, QJsonValue(QJsonValue::Null));
      QTest::newRow(qPrintable(QStringLiteral("null-") + key)) << encode(object);
    }
    auto object = defaults;
    object.insert(QStringLiteral("theme"), QStringLiteral("anything"));
    QTest::newRow("unknown") << encode(object);
    object = defaults;
    object.insert(QStringLiteral("preset"), QStringLiteral("not-a-preset"));
    QTest::newRow("unknown-preset") << encode(object);
    object = defaults;
    object.insert(QStringLiteral("source"), QStringLiteral("dynamic"));
    QTest::newRow("unknown-source") << encode(object);
    for (const auto &seed : {QStringLiteral("#abc"), QStringLiteral("red"), QStringLiteral("#80112233"), QStringLiteral("112233")}) {
      object = defaults;
      object.insert(QStringLiteral("custom"), QJsonObject{{QStringLiteral("light"), seed}, {QStringLiteral("dark"), QStringLiteral("#112233")}});
      QTest::newRow(qPrintable(QStringLiteral("seed-") + seed)) << encode(object);
    }
    auto duplicate = encode(defaults);
    duplicate.insert(1, QStringLiteral("\"source\":\"custom\","));
    QTest::newRow("duplicate") << duplicate;
    duplicate = encode(defaults);
    duplicate.replace(QStringLiteral("\"overrides\":{\"dark\":{}"),
                      QStringLiteral("\"overrides\":{\"dark\":{},\"dark\":{}"));
    QTest::newRow("nested-duplicate") << duplicate;
    QTest::newRow("size") << QString(ColorSettings::maximumJsonBytes + 1, u' ');
    auto malformed = encode(defaults);
    malformed.insert(1, QChar(0xd800));
    QTest::newRow("malformed-unicode") << malformed;
  }

  void rejectsMalformedGrammar() {
    QFETCH(QString, json);
    QString error;
    QVERIFY(!colorConfigFromJson(json, error));
    QVERIFY(!error.isEmpty());
  }

  void strictRecentGrammarAndDeduplication() {
    RecentColors recent;
    QString error;
    for (int index = 0; index < 8; ++index) {
      const auto color = *Colors::parseHex(QStringLiteral("#%1").arg(index, 6, 16, u'0'));
      recent = withRecentColor(recent, color);
      QVERIFY(isValidRecentColors(recent));
      QCOMPARE(recent.size(), qMin(index + 1, 5));
      QCOMPARE(*recentColorsFromJson(recentColorsToJson(recent), error), recent);
    }
    const auto prior = recent;
    QCOMPARE(withRecentColor(recent, recent.first()), prior);
    recent = withRecentColor(recent, recent.last());
    QCOMPARE(recent.first(), prior.last());
    QCOMPARE(recent.size(), 5);
    auto translucent = recent.first();
    translucent.alpha = 0.5;
    recent = withRecentColor(recent, translucent);
    QCOMPARE(recent.first().alpha, 0.5);
    QCOMPARE(recent.at(1).alpha, 1.0);
    for (const auto &json : {QStringLiteral("{}"), QStringLiteral("[null]"),
                            QStringLiteral("[{\"rgb\":\"#aabbcc\",\"opacity\":true}]"),
                            QStringLiteral("[{\"rgb\":\"#aabbcc\",\"opacity\":1,\"opacity\":0.5}]"),
                            QStringLiteral("[{\"rgb\":\"#aabbcc\",\"opacity\":1},{\"rgb\":\"#AABBCC\",\"opacity\":1}]")})
      QVERIFY(!recentColorsFromJson(json, error));
    QVERIFY(!colorValueFromJson(QStringLiteral("{\"rgb\":\"#aabbcc\",\"opacity\":1.01}"), error));
    QVERIFY(!colorValueFromJson(QStringLiteral("{\"rgb\":\"#aabbcc\",\"opacity\":1,\"extra\":0}"), error));
    QVERIFY(colorValueFromJson(QStringLiteral("{\"rgb\":\"#aabbcc\",\"opacity\":0.25}"), error));
  }
};

QTEST_GUILESS_MAIN(ColorConfigTest)
#include "color_config_test.moc"
