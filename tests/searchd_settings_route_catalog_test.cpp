#include "searchd/settings_route_catalog.h"

#include <QtTest>

#include <QElapsedTimer>
#include <QSet>

#include <stop_token>
#include <utility>

using namespace HyprShelld::Searchd;

namespace HyprShelld::Searchd {

class SettingsRouteCatalogTestAccess final {
public:
  [[nodiscard]] static SettingsRouteCatalog
  create(QVector<SettingsRouteEntry> entries) {
    return SettingsRouteCatalog(std::move(entries));
  }
};

} // namespace HyprShelld::Searchd

namespace {

[[nodiscard]] QStringList routeManifest(const SettingsRouteCatalog &catalog) {
  QStringList result;
  result.reserve(catalog.entries().size());
  for (const auto &entry : catalog.entries())
    result.append(entry.routeId + QLatin1Char('|') + entry.anchorId);
  return result;
}

[[nodiscard]] QStringList resultIds(const SettingsRouteQueryResult &result) {
  QStringList ids;
  ids.reserve(result.matches.size());
  for (const auto &match : result.matches)
    ids.append(match.route.routeId);
  return ids;
}

[[nodiscard]] QStringList catalogIds(const SettingsRouteCatalog &catalog) {
  QStringList ids;
  ids.reserve(catalog.entries().size());
  for (const auto &entry : catalog.entries())
    ids.append(entry.routeId);
  return ids;
}

[[nodiscard]] QVector<SettingsRouteEntry> mutableBuiltInEntries() {
  return SettingsRouteCatalog::builtIn().entries();
}

} // namespace

class SearchdSettingsRouteCatalogTest final : public QObject {
  Q_OBJECT

private slots:
  void matchesTheExplicitSettingsNavigationManifest() {
    const auto &catalog = SettingsRouteCatalog::builtIn();
    QCOMPARE(catalog.status(), SettingsRouteCatalogStatus::Ready);
    QVERIFY2(catalog.validationError().isEmpty(),
             qPrintable(catalog.validationError()));

    // This independent manifest pins every current logical destination in
    // Main.qml, every visible child tab, and every category/module selector
    // authored by its Hyprland overview/catalog. Navigation additions require
    // an intentional catalog and test update instead of silently disappearing
    // from Full launcher's Settings category.
    const QStringList expected{
        QStringLiteral("settings.bar|"),
        QStringLiteral("settings.dock|"),
        QStringLiteral("settings.frame|"),
        QStringLiteral("settings.notifications|"),
        QStringLiteral("settings.network|"),
        QStringLiteral("settings.network.ip|ip"),
        QStringLiteral("settings.network.firewall|firewall"),
        QStringLiteral("settings.network.traffic|traffic"),
        QStringLiteral("settings.network.vpn|vpn"),
        QStringLiteral("settings.network.hotspot|hotspot"),
        QStringLiteral("settings.bluetooth|"),
        QStringLiteral("settings.screen-sharing|"),
        QStringLiteral("settings.authentication|"),
        QStringLiteral("settings.power|"),
        QStringLiteral("settings.audio|"),
        QStringLiteral("settings.searchd|"),
        QStringLiteral("settings.appearance|"),
        QStringLiteral("settings.time|"),
        QStringLiteral("settings.lock-login|"),
        QStringLiteral("settings.online-accounts|"),
        QStringLiteral("settings.wallpaper|"),
        QStringLiteral("settings.input|"),
        QStringLiteral("settings.displays|"),
        QStringLiteral("settings.windows|"),
        QStringLiteral("settings.workspaces|"),
        QStringLiteral("settings.bindings|"),
        QStringLiteral("settings.rules|"),
        QStringLiteral("settings.advanced|"),
        QStringLiteral("settings.components|"),
        QStringLiteral("settings.components.files|files"),
        QStringLiteral("settings.components.maps|maps"),
        QStringLiteral("settings.hyprland|"),
        QStringLiteral("settings.hyprland.input-devices|"),
        QStringLiteral("settings.hyprland.environment|"),
        QStringLiteral("settings.hyprland.permissions|"),
        QStringLiteral("settings.home|"),
        QStringLiteral("settings.services|"),
        QStringLiteral("settings.lock-login.notification-privacy|notification-privacy"),
        QStringLiteral("settings.network.credentials|credentials"),
        QStringLiteral("settings.components.weather|weather"),
        QStringLiteral("settings.bar.widgets|widgets"),
        QStringLiteral("settings.bar.tray|tray"),
        QStringLiteral("settings.input.layouts|layouts"),
        QStringLiteral("settings.displays.brightness|brightness"),
        QStringLiteral("settings.appearance.typography|typography"),
        QStringLiteral("settings.searchd.experience|experience"),
        QStringLiteral(
            "settings.searchd.open-full-launcher|open-full-launcher"),
        QStringLiteral("settings.searchd.open-search-bar|open-search-bar"),
        QStringLiteral("settings.searchd.applications|applications"),
        QStringLiteral("settings.searchd.files-and-folders|files-and-folders"),
        QStringLiteral("settings.searchd.web|web"),
        QStringLiteral("settings.appearance.visuals|visuals"),
        QStringLiteral("settings.appearance.animations|animations"),
        QStringLiteral("settings.appearance.colors|colors"),
        QStringLiteral("settings.appearance.night-light|night-light"),
        QStringLiteral("settings.input.global|global"),
        QStringLiteral("settings.input.devices|devices"),
        QStringLiteral("settings.input.gestures|gestures"),
        QStringLiteral("settings.windows.dwindle|dwindle"),
        QStringLiteral("settings.windows.master|master"),
        QStringLiteral("settings.windows.scrolling|scrolling"),
        QStringLiteral("settings.workspaces.behavior|behavior"),
        QStringLiteral("settings.workspaces.rules|workspace-rules"),
        QStringLiteral("settings.bindings.shortcuts|shortcuts"),
        QStringLiteral("settings.bindings.submaps|submaps"),
        QStringLiteral("settings.rules.window|window-rules"),
        QStringLiteral("settings.rules.layer|layer-rules"),
        QStringLiteral(
            "settings.hyprland.catalog.appearance|catalog-appearance"),
        QStringLiteral("settings.hyprland.catalog.appearance.animations|"
                       "catalog-appearance-animations"),
        QStringLiteral("settings.hyprland.catalog.appearance.decoration|"
                       "catalog-appearance-decoration"),
        QStringLiteral("settings.hyprland.catalog.appearance.cursor|"
                       "catalog-appearance-cursor"),
        QStringLiteral("settings.hyprland.catalog.input|catalog-input"),
        QStringLiteral("settings.hyprland.catalog.input.defaults|"
                       "catalog-input-defaults"),
        QStringLiteral("settings.hyprland.catalog.input.gestures|"
                       "catalog-input-gestures"),
        QStringLiteral("settings.hyprland.catalog.windows|catalog-windows"),
        QStringLiteral("settings.hyprland.catalog.windows.general|"
                       "catalog-windows-general"),
        QStringLiteral("settings.hyprland.catalog.windows.layout|"
                       "catalog-windows-layout"),
        QStringLiteral("settings.hyprland.catalog.windows.dwindle|"
                       "catalog-windows-dwindle"),
        QStringLiteral("settings.hyprland.catalog.windows.master|"
                       "catalog-windows-master"),
        QStringLiteral("settings.hyprland.catalog.windows.scrolling|"
                       "catalog-windows-scrolling"),
        QStringLiteral("settings.hyprland.catalog.windows.group|"
                       "catalog-windows-group"),
        QStringLiteral("settings.hyprland.catalog.windows.layers|"
                       "catalog-windows-layers"),
        QStringLiteral("settings.hyprland.catalog.shortcuts|catalog-shortcuts"),
        QStringLiteral("settings.hyprland.catalog.shortcuts.binds|"
                       "catalog-shortcuts-binds"),
        QStringLiteral("settings.hyprland.catalog.system|catalog-system"),
        QStringLiteral("settings.hyprland.catalog.system.misc|"
                       "catalog-system-misc"),
        QStringLiteral("settings.hyprland.catalog.system.render|"
                       "catalog-system-render"),
        QStringLiteral("settings.hyprland.catalog.system.xwayland|"
                       "catalog-system-xwayland"),
        QStringLiteral("settings.hyprland.catalog.system.opengl|"
                       "catalog-system-opengl"),
        QStringLiteral("settings.hyprland.catalog.system.quirks|"
                       "catalog-system-quirks"),
        QStringLiteral("settings.hyprland.catalog.system.debug|"
                       "catalog-system-debug"),
        QStringLiteral("settings.hyprland.catalog.system.experimental|"
                       "catalog-system-experimental"),
        QStringLiteral("settings.hyprland.catalog.session|catalog-session"),
        QStringLiteral("settings.hyprland.catalog.session.ecosystem|"
                       "catalog-session-ecosystem"),
    };
    QCOMPARE(routeManifest(catalog), expected);
    QCOMPARE(catalog.entries().size(), 94);

    QSet<QString> ids;
    for (const auto &entry : catalog.entries()) {
      QVERIFY(!ids.contains(entry.routeId));
      ids.insert(entry.routeId);
      QVERIFY(entry.routeId.size() <= maximumSettingsRouteIdCodeUnits);
      QVERIFY(entry.title.size() <= maximumSettingsRouteTitleCodeUnits);
      QVERIFY(entry.subtitle.size() <= maximumSettingsRouteSubtitleCodeUnits);
      QVERIFY(entry.iconName.size() <= maximumSettingsRouteIconNameCodeUnits);
      QVERIFY(!entry.iconName.contains(QLatin1Char('/')));
      QVERIFY(!entry.iconName.contains(QStringLiteral("://")));
      QVERIFY(!entry.title.isEmpty());
      QVERIFY(!entry.subtitle.isEmpty());
      QVERIFY(!entry.keywords.isEmpty());
      QVERIFY(entry.keywords.size() <= maximumSettingsRouteKeywords);
    }
  }

  void resolvesOnlyExactAuthoredRouteAndAnchorPairs() {
    const auto &catalog = SettingsRouteCatalog::builtIn();

    const auto bar = catalog.exactRoute(QStringLiteral("settings.bar"));
    QVERIFY(bar.has_value());
    QCOMPARE(bar->destination, SettingsRouteDestination::Bar);
    QCOMPARE(bar->anchor, SettingsRouteAnchor::None);

    const auto rendering = catalog.exactRoute(
        QStringLiteral("settings.hyprland.catalog.system.render"),
        QStringLiteral("catalog-system-render"));
    QVERIFY(rendering.has_value());
    QCOMPARE(rendering->destination, SettingsRouteDestination::HyprlandCatalog);
    QCOMPARE(rendering->anchor, SettingsRouteAnchor::CatalogSystemRender);

    QVERIFY(!catalog
                 .exactRoute(
                     QStringLiteral("settings.hyprland.catalog.system.render"))
                 .has_value());
    QVERIFY(!catalog
                 .exactRoute(
                     QStringLiteral("settings.hyprland.catalog.system.render"),
                     QStringLiteral("catalog-system-xwayland"))
                 .has_value());
    QVERIFY(!catalog.exactRoute(QStringLiteral("Settings.Bar")).has_value());
    QVERIFY(!catalog.exactRoute(QStringLiteral("../../Main.qml")).has_value());
    QVERIFY(!catalog.exactRoute(QStringLiteral("https://example.invalid"))
                 .has_value());
    QVERIFY(
        !catalog.exactRoute(QStringLiteral("settings.exec.shell")).has_value());

    for (const auto &entry : catalog.entries()) {
      const auto resolved = catalog.exactRoute(entry.routeId, entry.anchorId);
      QVERIFY2(resolved.has_value(), qPrintable(entry.routeId));
      QCOMPARE(*resolved, entry);
    }
  }

  void rejectsMalformedOrOpenEndedManifests() {
    {
      auto entries = mutableBuiltInEntries();
      entries[1].routeId = entries[0].routeId;
      const auto catalog =
          SettingsRouteCatalogTestAccess::create(std::move(entries));
      QCOMPARE(catalog.status(), SettingsRouteCatalogStatus::InvalidManifest);
      QCOMPARE(catalog.validationError(), QStringLiteral("duplicate-route-id"));
      QVERIFY(catalog.entries().isEmpty());
    }
    {
      auto entries = mutableBuiltInEntries();
      entries[0].routeId = QStringLiteral("../../Main.qml");
      const auto catalog =
          SettingsRouteCatalogTestAccess::create(std::move(entries));
      QCOMPARE(catalog.validationError(), QStringLiteral("route-id"));
    }
    {
      auto entries = mutableBuiltInEntries();
      entries[0].iconName = QStringLiteral("/tmp/icon.svg");
      const auto catalog =
          SettingsRouteCatalogTestAccess::create(std::move(entries));
      QCOMPARE(catalog.validationError(), QStringLiteral("icon"));
    }
    {
      auto entries = mutableBuiltInEntries();
      entries[0].destination = static_cast<SettingsRouteDestination>(0xffU);
      const auto catalog =
          SettingsRouteCatalogTestAccess::create(std::move(entries));
      QCOMPARE(catalog.validationError(), QStringLiteral("destination"));
    }
    {
      auto entries = mutableBuiltInEntries();
      entries[0].anchor = SettingsRouteAnchor::SearchdWeb;
      entries[0].anchorId = QStringLiteral("web");
      const auto catalog =
          SettingsRouteCatalogTestAccess::create(std::move(entries));
      QCOMPARE(catalog.validationError(), QStringLiteral("anchor"));
    }
    {
      auto entries = mutableBuiltInEntries();
      entries[0].title = QString(1, QChar(0xd800));
      const auto catalog =
          SettingsRouteCatalogTestAccess::create(std::move(entries));
      QCOMPARE(catalog.validationError(), QStringLiteral("title"));
    }
    {
      auto entries = mutableBuiltInEntries();
      entries[0].keywords.append(entries[0].keywords.first());
      const auto catalog =
          SettingsRouteCatalogTestAccess::create(std::move(entries));
      QCOMPARE(catalog.validationError(), QStringLiteral("duplicate-keyword"));
    }
    {
      auto entries = mutableBuiltInEntries();
      while (entries.size() <= maximumSettingsRouteCatalogEntries) {
        auto extra = entries.first();
        extra.routeId = QStringLiteral("settings.test.%1").arg(entries.size());
        entries.append(std::move(extra));
      }
      const auto catalog =
          SettingsRouteCatalogTestAccess::create(std::move(entries));
      QCOMPARE(catalog.validationError(), QStringLiteral("catalog-size"));
    }
  }

  void normalizesNfkcCasefoldAndWhitespace() {
    QCOMPARE(normalizeSettingsRouteQuery(QStringView(
                 u" \uff32\uff45\uff4e\uff44\uff45\uff52\uff49\uff4e\uff47"
                 u"\u00a0\uff2f\uff50\uff54\uff49\uff4f\uff4e\uff53\t")),
             QStringLiteral("rendering options"));
    QCOMPARE(normalizeSettingsRouteQuery(QStringView(u"Cafe\u0301")),
             QString::fromUtf8("caf\xc3\xa9"));
    QCOMPARE(normalizeSettingsRouteQuery(QString::fromUtf8("STRA\xc3\x9f"
                                                           "E")),
             QString::fromUtf8("stra\xc3\x9f"
                               "e"));
    QVERIFY(isValidSettingsRouteQuery(QStringView(u"  \t\n")));
    QVERIFY(normalizeSettingsRouteQuery(QStringView(u"  \t\n")).isEmpty());

    const QString malformed(1, QChar(0xd800));
    QVERIFY(!isValidSettingsRouteQuery(malformed));
    QVERIFY(normalizeSettingsRouteQuery(malformed).isEmpty());

    const QString rawTooLong(maximumSettingsRouteQueryCodeUnits + 1,
                             QLatin1Char('a'));
    QVERIFY(!isValidSettingsRouteQuery(rawTooLong));

    const QString normalizedTooLong(129, QChar(0xfb03));
    QVERIFY(normalizedTooLong.size() <= maximumSettingsRouteQueryCodeUnits);
    QVERIFY(!isValidSettingsRouteQuery(normalizedTooLong));
  }

  void ranksLocallyInDeterministicMatchBands() {
    const auto &catalog = SettingsRouteCatalog::builtIn();

    auto result = catalog.query(QStringLiteral("bar"), 10);
    QCOMPARE(result.status, SettingsRouteQueryStatus::Ready);
    QVERIFY(!result.matches.isEmpty());
    QCOMPARE(result.matches.first().route.routeId,
             QStringLiteral("settings.bar"));
    QCOMPARE(result.matches.first().matchClass,
             SettingsRouteMatchClass::ExactTitle);

    result = catalog.query(
        QStringView(u"\uff32\uff25\uff2e\uff24\uff25\uff32\uff29\uff2e\uff27"
                    u"\u00a0\uff2f\uff30\uff34\uff29\uff2f\uff2e\uff33"));
    QCOMPARE(result.status, SettingsRouteQueryStatus::Ready);
    QCOMPARE(result.matches.first().route.routeId,
             QStringLiteral("settings.hyprland.catalog.system.render"));
    QCOMPARE(result.matches.first().matchClass,
             SettingsRouteMatchClass::ExactTitle);

    result = catalog.query(QStringLiteral("xwayland"), 10);
    QCOMPARE(result.matches.first().route.routeId,
             QStringLiteral("settings.hyprland.catalog.system.xwayland"));
    QCOMPARE(result.matches.first().matchClass,
             SettingsRouteMatchClass::TitlePrefix);

    result = catalog.query(QStringLiteral("open full launcher"), 10);
    QCOMPARE(result.matches.first().route.routeId,
             QStringLiteral("settings.searchd.open-full-launcher"));
    QCOMPARE(result.matches.first().matchClass,
             SettingsRouteMatchClass::KeywordExact);

    result = catalog.query(QStringLiteral("open search bar"), 10);
    QCOMPARE(result.matches.first().route.routeId,
             QStringLiteral("settings.searchd.open-search-bar"));
    QCOMPARE(result.matches.first().matchClass,
             SettingsRouteMatchClass::KeywordExact);

    for (const auto *keyword : {"application themes", "system theme", "desktop preference"}) {
      result = catalog.query(QString::fromLatin1(keyword), 10);
      QVERIFY2(!result.matches.isEmpty(), keyword);
      QCOMPARE(result.matches.first().route.routeId, QStringLiteral("settings.appearance"));
    }

    for (const auto *keyword : {"polkit", "hyprpolkitagent", "authentication agent", "password prompt"}) {
      result = catalog.query(QString::fromLatin1(keyword), 10);
      QVERIFY2(!result.matches.isEmpty(), keyword);
      QCOMPARE(result.matches.first().route.routeId, QStringLiteral("settings.authentication"));
    }

    for (const auto *keyword : {"desktop portal", "screenshot", "screen capture", "screencast", "file chooser"}) {
      result = catalog.query(QString::fromLatin1(keyword), 10);
      QVERIFY2(!result.matches.isEmpty(), keyword);
      QCOMPARE(result.matches.first().route.routeId, QStringLiteral("settings.screen-sharing"));
    }

    for (const auto *keyword : {"charging threshold", "battery warnings", "power saver",
                                "battery health", "design capacity", "cycle count"}) {
      result = catalog.query(QString::fromLatin1(keyword), 10);
      QVERIFY2(!result.matches.isEmpty(), keyword);
      QCOMPARE(result.matches.first().route.routeId, QStringLiteral("settings.power"));
    }

    for (const auto *keyword : {"paired devices", "pair a new device", "bluetooth discovery", "scan for devices",
                                "rename bluetooth device", "forget bluetooth device", "unpair", "bluetooth battery",
                                "trust bluetooth device", "trusted devices", "revoke trust",
                                "block bluetooth device", "unblock bluetooth device", "blocked devices",
                                "discoverable", "bluetooth visibility", "bluetooth name"}) {
      result = catalog.query(QString::fromLatin1(keyword));
      QVERIFY2(!result.matches.isEmpty(), keyword);
      QCOMPARE(result.matches.first().route.routeId, QStringLiteral("settings.bluetooth"));
    }

    result = catalog.query(QStringLiteral("wallpaper folders"), 10);
    QVERIFY(!result.matches.isEmpty());
    QCOMPARE(result.matches.first().route.routeId,
             QStringLiteral("settings.wallpaper"));

    result = catalog.query(QStringLiteral("thumbnails"), 10);
    QVERIFY(!result.matches.isEmpty());
    QCOMPARE(result.matches.first().route.routeId,
             QStringLiteral("settings.wallpaper"));

    for (const auto &keyword : {"wallpaper rotation", "daily wallpaper",
                                "wallpaper interval", "pause wallpaper"}) {
      result = catalog.query(QString::fromLatin1(keyword), 10);
      QVERIFY(!result.matches.isEmpty());
      QCOMPARE(result.matches.first().route.routeId,
               QStringLiteral("settings.wallpaper"));
    }

    for (const auto &term : {QStringLiteral("rail thickness"), QStringLiteral("inner corner radius")}) {
      result = catalog.query(term, 10);
      QVERIFY(!result.matches.isEmpty());
      QCOMPARE(result.matches.first().route.routeId, QStringLiteral("settings.frame"));
    }

    result = catalog.query(QStringLiteral("session history"), 10);
    QVERIFY(!result.matches.isEmpty());
    QCOMPARE(result.matches.first().route.routeId, QStringLiteral("settings.notifications"));

    result = catalog.query(QStringLiteral("hotkeys"), 10);
    QVERIFY(result.matches.size() >= 2);
    QCOMPARE(result.matches.first().route.routeId,
             QStringLiteral("settings.bindings.shortcuts"));
    QCOMPARE(result.matches.first().matchClass,
             SettingsRouteMatchClass::KeywordExact);

    const auto first = catalog.query(QStringLiteral("layout"), 20);
    const auto second = catalog.query(QStringLiteral("layout"), 20);
    QCOMPARE(first, second);
    QCOMPARE(first.matches.first().route.routeId,
             QStringLiteral("settings.hyprland.catalog.windows.layout"));

    result = catalog.query(QStringLiteral("rndrng"), 10);
    QVERIFY(!result.matches.isEmpty());
    QCOMPARE(result.matches.first().route.routeId,
             QStringLiteral("settings.hyprland.catalog.system.render"));
    QCOMPARE(result.matches.first().matchClass,
             SettingsRouteMatchClass::OrderedSubsequence);
  }

  void enforcesQueryResultAndCatalogBounds() {
    const auto &catalog = SettingsRouteCatalog::builtIn();

    auto result = catalog.query({}, 1);
    QCOMPARE(result.status, SettingsRouteQueryStatus::Ready);
    QCOMPARE(result.matches.size(), 1);
    QCOMPARE(result.matches.first().route.routeId,
             QStringLiteral("settings.bar"));
    QCOMPARE(result.matches.first().matchClass,
             SettingsRouteMatchClass::Browse);

    result = catalog.query({}, maximumSettingsRouteResults);
    QCOMPARE(result.status, SettingsRouteQueryStatus::Ready);
    QCOMPARE(resultIds(result), catalogIds(catalog));

    QCOMPARE(catalog.query(QStringLiteral("bar"), 0).status,
             SettingsRouteQueryStatus::InvalidLimit);
    QCOMPARE(
        catalog.query(QStringLiteral("bar"), maximumSettingsRouteResults + 1)
            .status,
        SettingsRouteQueryStatus::InvalidLimit);

    const QString tooLong(maximumSettingsRouteQueryCodeUnits + 1,
                          QLatin1Char('x'));
    result = catalog.query(tooLong, 10);
    QCOMPARE(result.status, SettingsRouteQueryStatus::InvalidQuery);
    QVERIFY(result.matches.isEmpty());
  }

  void loginSharingAndStartupHaveOneDestination() {
    const auto &catalog = SettingsRouteCatalog::builtIn();
    for (const auto *keyword : {"login appearance", "published login",
                               "share automatically", "share manually",
                               "display manager", "restore login"}) {
      const auto result = catalog.query(QString::fromLatin1(keyword), 10);
      QCOMPARE(result.status, SettingsRouteQueryStatus::Ready);
      QVERIFY2(!result.matches.isEmpty(), keyword);
      QCOMPARE(result.matches.first().route.routeId,
               QStringLiteral("settings.lock-login"));
      QCOMPARE(result.matches.first().route.destination,
               SettingsRouteDestination::LockLogin);
      QCOMPARE(result.matches.first().route.anchor, SettingsRouteAnchor::None);
    }
  }

  void timeFormattingAndSecondsShareOneDestination() {
    const auto &catalog = SettingsRouteCatalog::builtIn();
    const auto time = catalog.exactRoute(QStringLiteral("settings.time"));
    QVERIFY(time.has_value());
    QCOMPARE(time->destination, SettingsRouteDestination::Time);
    QCOMPARE(time->anchor, SettingsRouteAnchor::None);
    QVERIFY(time->subtitle.contains(QStringLiteral("seconds")));

    for (const auto *keyword : {"clock", "12 hour", "24 hour", "AM PM",
                               "leading zero", "regional time", "hour format",
                               "seconds", "show seconds", "time zone", "timezone",
                               "automatic time zone", "daylight saving", "world map",
                               "network time", "set time automatically", "clock synchronization", "NTP",
                               "set time manually", "set date", "change date and time", "manual clock",
                               "system date and time format", "regional time format", "system locale", "LC_TIME",
                               "share time format", "compatible apps"}) {
      const auto result = catalog.query(QString::fromLatin1(keyword), 10);
      QCOMPARE(result.status, SettingsRouteQueryStatus::Ready);
      QVERIFY2(!result.matches.isEmpty(), keyword);
      QCOMPARE(result.matches.first().route.routeId,
               QStringLiteral("settings.time"));
    }
    QVERIFY(!catalog.exactRoute(QStringLiteral("settings.bar.time"))
                 .has_value());
  }

  void onlineAccountsHasOneAuthoredIdentityDestination() {
    const auto &catalog = SettingsRouteCatalog::builtIn();
    const auto account = catalog.exactRoute(QStringLiteral("settings.online-accounts"));
    QVERIFY(account.has_value());
    QCOMPARE(account->destination, SettingsRouteDestination::OnlineAccounts);
    QCOMPARE(account->anchor, SettingsRouteAnchor::None);
    for (const auto *keyword : {"nextcloud", "keyring", "reconnect", "sign in"}) {
      const auto result = catalog.query(QString::fromLatin1(keyword), 10);
      QVERIFY(!result.matches.isEmpty());
      QCOMPARE(result.matches.first().route.routeId, QStringLiteral("settings.online-accounts"));
    }
    QVERIFY(!catalog.exactRoute(QStringLiteral("settings.online-accounts.calendar")).has_value());
  }

  void findsEveryPublicNameAndIdentifier() {
    const auto &catalog = SettingsRouteCatalog::builtIn();
    for (const auto &entry : catalog.entries()) {
      for (const auto &term : {entry.title, entry.routeId}) {
        const auto result = catalog.query(term);
        QVERIFY2(!result.matches.isEmpty(), qPrintable(term));
        QCOMPARE(result.matches.first().route.routeId, entry.routeId);
      }
    }
  }

  void findsCommonTasksWithoutIncidentalMatches() {
    const auto &catalog = SettingsRouteCatalog::builtIn();
    const auto expect = [&catalog](const char *id,
                                   std::initializer_list<const char *> terms) {
      for (const auto *term : terms) {
        const auto rows = catalog.query(QString::fromLatin1(term)).matches;
        QVERIFY2(!rows.isEmpty(), term);
        QCOMPARE(rows.first().route.routeId, QString::fromLatin1(id));
      }
    };
    expect("settings.network.credentials",
           {"saved credentials", "credential", "credentials", "passwords"});
    expect("settings.components.files", {"SMB", "NAS"});
    expect("settings.online-accounts", {"Fastmail", "iCloud", "Google", "Nextcloud",
                                       "Gmail", "email", "account", "calendar"});
    expect("settings.input.layouts",
           {"keyboard layout", "keyboard layouts", "keyboard", "num lock"});
    expect("settings.appearance.night-light", {"night light"});
    expect("settings.dock", {"pin", "dock", "autohide", "auto hide"});
    expect("settings.components.weather", {"weather"});
    expect("settings.components.maps", {"maps", "default maps", "location"});
    expect("settings.power", {"battery"});
    expect("settings.authentication", {"fingerprint"});
    expect("settings.lock-login", {"login"});
    expect("settings.lock-login.notification-privacy",
           {"lock screen notifications", "hide notifications", "notification privacy"});
    expect("settings.bar.tray", {"tray"});
    expect("settings.bar.widgets", {"scratch pad", "widgets", "weather widget"});
    expect("settings.time", {"clock", "date", "time"});
    expect("settings.appearance.typography", {"font", "text size", "accessibility"});
    expect("settings.appearance", {"dark mode"});
    expect("settings.displays", {"resolution", "scaling", "display scaling", "monitor"});
    expect("settings.displays.brightness", {"brightness", "display brightness", "backlight"});
    expect("settings.network", {"wifi", "ssh"});
    expect("settings.bluetooth", {"Bluetooth"});
    expect("settings.input.gestures", {"touchpad", "gesture"});
    expect("settings.input.global", {"mouse"});
    expect("settings.appearance.animations", {"animations"});
    expect("settings.windows", {"fullscreen"});
    expect("settings.wallpaper", {"wallpaper"});
    expect("settings.rules", {"rules"});
    expect("settings.hyprland.permissions", {"app permissions"});
    expect("settings.audio", {"microphone"});
    expect("settings.searchd", {"launcher", "searchd"});
    expect("settings.screen-sharing", {"screen recording", "video call", "screenshot"});
    expect("settings.services", {"restart shell", "services"});
    expect("settings.components", {"plugins"});
    expect("settings.bindings.shortcuts", {"keybinds"});
    expect("settings.appearance.visuals", {"gaps"});
    expect("settings.appearance.colors", {"contrast"});
    expect("settings.network.vpn", {"VPN"});
    expect("settings.hyprland.catalog.windows.layers", {"layers.layers_hog_keyboard_focus"});
    expect("settings.hyprland.catalog.appearance.decoration",
           {"decoration.blur.glass", "hyprland.decoration.blur.glass.refraction",
            "decoration:blur:glass:refraction"});
    expect("settings.hyprland.catalog.input.defaults",
           {"input_capture.capture_modifiers", "input-capture:capture_modifiers",
            "hyprland.input-capture.capture_modifiers"});
    for (const auto *term : {"NAS", "SMB", "tray", "maps"})
      QCOMPARE(catalog.query(QString::fromLatin1(term)).matches.size(), 1);
  }

  void honorsCancellationWithoutPublishingPartialRows() {
    const auto &catalog = SettingsRouteCatalog::builtIn();
    std::stop_source source;
    source.request_stop();

    const auto result =
        catalog.query(QStringLiteral("settings"), 20, source.get_token());
    QCOMPARE(result.status, SettingsRouteQueryStatus::Cancelled);
    QVERIFY(result.matches.isEmpty());
  }

  void keepsRepresentativeQueriesCheapAndBounded() {
    const auto &catalog = SettingsRouteCatalog::builtIn();
    QElapsedTimer timer;
    timer.start();
    for (int iteration = 0; iteration < 200; ++iteration) {
      const auto result =
          catalog.query(iteration % 2 == 0 ? QStringView(u"render")
                                           : QStringView(u"workspace rules"),
                        20);
      QCOMPARE(result.status, SettingsRouteQueryStatus::Ready);
    }
    // A very loose regression ceiling: the immutable catalog is at most 96
    // rows and must never turn into an unbounded external or filesystem scan.
    QVERIFY2(timer.elapsed() < 5000,
             qPrintable(QStringLiteral("elapsed %1 ms").arg(timer.elapsed())));
  }
};

QTEST_APPLESS_MAIN(SearchdSettingsRouteCatalogTest)

#include "searchd_settings_route_catalog_test.moc"
