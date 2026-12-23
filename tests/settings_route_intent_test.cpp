#include "settings_route_intent.h"
#include "settings_search.h"

#include "searchd/settings_route_catalog.h"

#include <QtTest>

#include <QSet>

using namespace HyprShelld::Searchd;
using namespace HyprShelld::Settings;

class SettingsRouteIntentTest final : public QObject {
  Q_OBJECT

private slots:
  void acceptsNormalStartup();
  void resolvesEveryAuthoredCatalogPair();
  void exposesTheSameRoutesInSettings();
  void searchesOnlyAvailableCompositorMetadata();
  void opensFrameSettings();
  void selectsOnePowerWidget();
  void rejectsUntrustedOrAmbiguousArguments_data();
  void rejectsUntrustedOrAmbiguousArguments();
  void providesHelpWithoutLaunching();
};

void SettingsRouteIntentTest::acceptsNormalStartup() {
  const auto result =
      parseSettingsCommandLine({QStringLiteral("hyprshelld-settings")});
  QCOMPARE(result.action, SettingsCommandLineAction::Launch);
  QVERIFY(!result.route.has_value());
  QVERIFY(result.message.isEmpty());
}

void SettingsRouteIntentTest::resolvesEveryAuthoredCatalogPair() {
  const auto &catalog = SettingsRouteCatalog::builtIn();
  QCOMPARE(catalog.status(), SettingsRouteCatalogStatus::Ready);
  QCOMPARE(catalog.entries().size(), 94);

  QSet<int> destinations;
  QSet<int> anchors;
  for (const auto &entry : catalog.entries()) {
    QStringList arguments{
        QStringLiteral("hyprshelld-settings"),
        QStringLiteral("--route"),
        entry.routeId,
    };
    if (!entry.anchorId.isEmpty()) {
      arguments.append(QStringLiteral("--anchor"));
      arguments.append(entry.anchorId);
    }

    const auto result = parseSettingsCommandLine(arguments);
    QCOMPARE(result.action, SettingsCommandLineAction::Launch);
    QVERIFY2(result.route.has_value(), qPrintable(entry.routeId));
    QCOMPARE(result.route->destination, entry.destination);
    QCOMPARE(result.route->anchor, entry.anchor);
    QVERIFY(!result.route->destinationToken.isEmpty());
    QCOMPARE(result.route->anchorToken, entry.anchorId);

    const auto resolved =
        resolveSettingsRouteIntent(entry.routeId, entry.anchorId);
    QVERIFY(resolved.has_value());
    QCOMPARE(*resolved, *result.route);
    destinations.insert(static_cast<int>(entry.destination));
    anchors.insert(static_cast<int>(entry.anchor));
  }

  QCOMPARE(destinations.size(), 31);
  QCOMPARE(anchors.size(), 65);
}

void SettingsRouteIntentTest::exposesTheSameRoutesInSettings() {
  const SettingsSearch search;
  const auto entries = SettingsRouteCatalog::builtIn().entries();
  const auto rows = search.query({});
  QCOMPARE(rows.size(), entries.size());
  for (qsizetype i = 0; i < entries.size(); ++i) {
    const auto row = rows.at(i).toMap();
    const auto &entry = entries.at(i);
    const auto intent = resolveSettingsRouteIntent(entry.routeId, entry.anchorId);
    QVERIFY(intent);
    QCOMPARE(row.value("routeId").toString(), entry.routeId);
    QCOMPARE(row.value("anchorId").toString(), entry.anchorId);
    QCOMPARE(row.value("destination").toString(), intent->destinationToken);
    QCOMPARE(row.value("anchor").toString(), intent->anchorToken);
    QCOMPARE(row.value("title").toString(), entry.title);
    QVERIFY(row.value("optionKey").toString().isEmpty());
  }
  QVERIFY(search.query(QString(257, QLatin1Char('x'))).isEmpty());
}

void SettingsRouteIntentTest::searchesOnlyAvailableCompositorMetadata() {
  const SettingsSearch search;
  const QVariantList options{
      QVariantMap{{"id", "hyprland.decoration.blur.glass.refraction"},
                  {"module", "decoration"}, {"description", "Visible distortion"},
                  {"defaultValue", "private-text"}, {"value", "private-text"}},
      QVariantMap{{"id", "hyprland.debug.manual_crash"}, {"module", "debug"}},
      QVariantMap{{"id", "hyprland.invalid.fake_option"}, {"module", "missing"}},
      QVariantMap{{"id", "hyprland.layers.layers_hog_keyboard_focus"},
                  {"module", "layers"}},
  };
  for (const auto *term : {"decoration.blur.glass.refraction",
                           "decoration:blur:glass:refraction", "Visible distortion"}) {
    const auto rows = search.query(QString::fromLatin1(term), options);
    QVERIFY(!rows.isEmpty());
    const auto first = rows.first().toMap();
    QCOMPARE(first.value("destination").toString(), "hyprland-catalog");
    QCOMPARE(first.value("anchor").toString(), "catalog-appearance-decoration");
    QCOMPARE(first.value("optionKey").toString(), "hyprland.decoration.blur.glass.refraction");
    QVERIFY(!first.contains("defaultValue"));
    QVERIFY(!first.contains("value"));
  }
  const auto layer = search.query("layers.layers_hog_keyboard_focus", options);
  QVERIFY(!layer.isEmpty());
  QCOMPARE(layer.first().toMap().value("anchor").toString(), "catalog-windows-layers");
  QVERIFY(search.query("Visible distortion", {}).isEmpty());
  for (const auto *term : {"private-text", "manual_crash", "fake_option"})
    QVERIFY(search.query(QString::fromLatin1(term), options).isEmpty());
}

void SettingsRouteIntentTest::selectsOnePowerWidget() {
  const QString uuid = QStringLiteral("25b684de-52f8-40be-9e46-e78b40e0b69a");
  const QStringList options = {"hyprshelld-settings", "--route", "settings.power", "--power-widget"};
  const auto result = parseSettingsCommandLine(options + QStringList{uuid});
  QCOMPARE(result.action, SettingsCommandLineAction::Launch);
  QVERIFY(result.route);
  QCOMPARE(result.route->destinationToken, QStringLiteral("power"));
  QCOMPARE(result.route->powerWidgetId, uuid);
  for (const auto &invalid : {uuid.toUpper(), uuid + QLatin1Char('\n'), QStringLiteral("widget"), QString{}}) {
    QCOMPARE(parseSettingsCommandLine(options + QStringList{invalid}).action, SettingsCommandLineAction::Error);
  }
  const QStringList selector = {"--power-widget", uuid};
  for (const QStringList &bad : {
        QStringList{"hyprshelld-settings"} + selector,
        QStringList{"hyprshelld-settings", "--route", "settings.bar"} + selector,
        options + QStringList{uuid, "--anchor", "invalid"},
        options + QStringList{uuid} + selector}) {
    QCOMPARE(parseSettingsCommandLine(bad).action, SettingsCommandLineAction::Error);
  }
}

void SettingsRouteIntentTest::opensFrameSettings() {
  const auto result = parseSettingsCommandLine(
      {QStringLiteral("hyprshelld-settings"), QStringLiteral("--route"),
       QStringLiteral("settings.frame")});
  QCOMPARE(result.action, SettingsCommandLineAction::Launch);
  QVERIFY(result.route.has_value());
  QCOMPARE(result.route->destination, SettingsRouteDestination::Frame);
  QCOMPARE(result.route->destinationToken, QStringLiteral("frame"));
  QCOMPARE(result.route->anchor, SettingsRouteAnchor::None);
  QVERIFY(result.route->anchorToken.isEmpty());
}

void SettingsRouteIntentTest::rejectsUntrustedOrAmbiguousArguments_data() {
  QTest::addColumn<QStringList>("arguments");

  QTest::newRow("missing-executable") << QStringList{};
  QTest::newRow("unknown-option")
      << QStringList{QStringLiteral("hyprshelld-settings"),
                     QStringLiteral("--execute"), QStringLiteral("Main.qml")};
  QTest::newRow("positional") << QStringList{
      QStringLiteral("hyprshelld-settings"), QStringLiteral("settings.bar")};
  QTest::newRow("anchor-without-route")
      << QStringList{QStringLiteral("hyprshelld-settings"),
                     QStringLiteral("--anchor"), QStringLiteral("web")};
  QTest::newRow("duplicate-route") << QStringList{
      QStringLiteral("hyprshelld-settings"), QStringLiteral("--route"),
      QStringLiteral("settings.bar"), QStringLiteral("--route"),
      QStringLiteral("settings.searchd")};
  QTest::newRow("duplicate-anchor")
      << QStringList{QStringLiteral("hyprshelld-settings"),
                     QStringLiteral("--route"),
                     QStringLiteral("settings.searchd.web"),
                     QStringLiteral("--anchor"),
                     QStringLiteral("web"),
                     QStringLiteral("--anchor"),
                     QStringLiteral("web")};
  QTest::newRow("unknown-route") << QStringList{
      QStringLiteral("hyprshelld-settings"), QStringLiteral("--route"),
      QStringLiteral("settings.exec.shell")};
  QTest::newRow("qml-path") << QStringList{
      QStringLiteral("hyprshelld-settings"), QStringLiteral("--route"),
      QStringLiteral("../../Main.qml")};
  QTest::newRow("url") << QStringList{
      QStringLiteral("hyprshelld-settings"), QStringLiteral("--route"),
      QStringLiteral("https://example.invalid")};
  QTest::newRow("wrong-case")
      << QStringList{QStringLiteral("hyprshelld-settings"),
                     QStringLiteral("--route"), QStringLiteral("Settings.Bar")};
  QTest::newRow("missing-required-anchor") << QStringList{
      QStringLiteral("hyprshelld-settings"), QStringLiteral("--route"),
      QStringLiteral("settings.searchd.web")};
  QTest::newRow("unexpected-anchor")
      << QStringList{QStringLiteral("hyprshelld-settings"),
                     QStringLiteral("--route"), QStringLiteral("settings.bar"),
                     QStringLiteral("--anchor"), QStringLiteral("web")};
  QTest::newRow("mismatched-anchor") << QStringList{
      QStringLiteral("hyprshelld-settings"), QStringLiteral("--route"),
      QStringLiteral("settings.hyprland.catalog.system.render"),
      QStringLiteral("--anchor"), QStringLiteral("catalog-system-xwayland")};
  QTest::newRow("empty-route") << QStringList{
      QStringLiteral("hyprshelld-settings"), QStringLiteral("--route=")};
}

void SettingsRouteIntentTest::rejectsUntrustedOrAmbiguousArguments() {
  QFETCH(QStringList, arguments);
  const auto result = parseSettingsCommandLine(arguments);
  QCOMPARE(result.action, SettingsCommandLineAction::Error);
  QVERIFY(!result.route.has_value());
  QVERIFY(!result.message.isEmpty());
}

void SettingsRouteIntentTest::providesHelpWithoutLaunching() {
  const auto result = parseSettingsCommandLine(
      {QStringLiteral("hyprshelld-settings"), QStringLiteral("--help")});
  QCOMPARE(result.action, SettingsCommandLineAction::ShowHelp);
  QVERIFY(!result.route.has_value());
  QVERIFY(result.message.contains(QStringLiteral("--route")));
  QVERIFY(result.message.contains(QStringLiteral("--anchor")));
}

QTEST_GUILESS_MAIN(SettingsRouteIntentTest)

#include "settings_route_intent_test.moc"
