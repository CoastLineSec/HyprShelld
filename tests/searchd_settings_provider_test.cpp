#include "searchd/launcher_core.h"
#include "searchd/search_service.h"
#include "searchd/search_settings_opener.h"
#include "searchd/settings_route_catalog.h"

#include <QDBusConnection>
#include <QUuid>
#include <QtTest>

#include <memory>

using namespace HyprShelld::Searchd;

namespace {

class EmptyCatalog final : public ApplicationCatalogSource {
public:
  [[nodiscard]] std::shared_ptr<const ApplicationCatalogSnapshot>
  snapshot() const override {
    return {};
  }
};

class RejectingActivation final : public ApplicationActivationBackend {
public:
  [[nodiscard]] ApplicationActivationResult
  activate(const ApplicationActivationRequest &) override {
    return ApplicationActivationResult(
        ApplicationActivationStatus::LaunchRejected);
  }
};

class RecordingSettingsOpener final : public SearchSettingsOpener {
public:
  struct Call final {
    QString routeId;
    QString anchorId;
  };

  SearchSettingsOpenStatus status = SearchSettingsOpenStatus::Accepted;
  QVector<Call> calls;

  [[nodiscard]] SearchSettingsOpenStatus
  open(const QString &routeId, const QString &anchorId) override {
    calls.append({routeId, anchorId});
    return status;
  }
};

struct ServiceFixture final {
  EmptyCatalog catalog;
  RejectingActivation activation;
  LauncherCore core{catalog, activation};
  SearchService service;

  explicit ServiceFixture(
      const SearchServiceRuntimeLimits limits = SearchServiceRuntimeLimits{})
      : service(core, QDBusConnection::sessionBus(), {}, limits) {}
};

[[nodiscard]] QStringList
titles(const HyprShelld::Search1::SettingsResultRows &rows) {
  QStringList result;
  result.reserve(rows.size());
  for (const auto &row : rows)
    result.append(row.title);
  return result;
}

} // namespace

class SearchdSettingsProviderTest final : public QObject {
  Q_OBJECT

private slots:
  void browseAndRankingProjectOnlyOpaquePresentationRows();
  void activationResolvesOnlyTheBoundAuthoredCapability();
  void rejectsMalformedQueryAndActivationBounds();
  void capabilitiesExpireAndRespectPerCallerBounds();
};

void SearchdSettingsProviderTest::
    browseAndRankingProjectOnlyOpaquePresentationRows() {
  ServiceFixture fixture;

  const auto browse =
      fixture.service.QuerySettings(QStringLiteral("browse"), QString{}, 4);
  QCOMPARE(titles(browse),
           QStringList({QStringLiteral("Bar"), QStringLiteral("Searchd"),
                        QStringLiteral("Appearance"),
                        QStringLiteral("Input & Gestures")}));
  for (const auto &row : browse) {
    QVERIFY(!QUuid::fromString(row.resultId).isNull());
    QCOMPARE(row.matchClass, QStringLiteral("browse"));
    QCOMPARE(row.matchField, QStringLiteral("none"));
  }

  const auto ranked = fixture.service.QuerySettings(
      QStringLiteral("ranked"), QStringLiteral("Rendering Options"), 8);
  QVERIFY(!ranked.isEmpty());
  const auto &first = ranked.constFirst();
  QCOMPARE(first.title, QStringLiteral("Rendering Options"));
  QCOMPARE(first.subtitle,
           QStringLiteral("Browse every reviewed scalar option in Hyprland's "
                          "render module."));
  QCOMPARE(first.iconName, QStringLiteral("video-display"));
  QCOMPARE(first.matchClass, QStringLiteral("exact-title"));
  QCOMPARE(first.matchField, QStringLiteral("title"));

  for (const auto &row : ranked) {
    const auto wire = QStringList{row.resultId, row.title,      row.subtitle,
                                  row.iconName, row.matchClass, row.matchField}
                          .join(QLatin1Char('\n'));
    QVERIFY(!wire.contains(QStringLiteral("settings.")));
    QVERIFY(!wire.contains(QStringLiteral("catalog-system-render")));
    QVERIFY(!wire.contains(QStringLiteral("Main.qml")));
    QVERIFY(!wire.contains(QStringLiteral("--route")));
    QVERIFY(!wire.contains(QStringLiteral("--anchor")));
    QVERIFY(!row.resultId.contains(QLatin1Char('/')));
  }
}

void SearchdSettingsProviderTest::
    activationResolvesOnlyTheBoundAuthoredCapability() {
  ServiceFixture fixture;
  const auto first = fixture.service.QuerySettings(
      QStringLiteral("first"), QStringLiteral("Rendering Options"), 1);
  const auto other = fixture.service.QuerySettings(QStringLiteral("other"),
                                                   QStringLiteral("Bar"), 1);
  QCOMPARE(first.size(), 1);
  QCOMPARE(other.size(), 1);

  QCOMPARE(fixture.service.ActivateSettingsResult(
               QStringLiteral("first"), QStringLiteral("../../Main.qml")),
           QStringLiteral("result-unavailable"));
  QCOMPARE(fixture.service.ActivateSettingsResult(QStringLiteral("first"),
                                                  other.first().resultId),
           QStringLiteral("result-unavailable"));
  QCOMPARE(fixture.service.ActivateSettingsResult(QStringLiteral("first"),
                                                  first.first().resultId),
           QStringLiteral("handler-unavailable"));

  RecordingSettingsOpener opener;
  fixture.service.setSettingsOpener(&opener);
  QCOMPARE(fixture.service.ActivateSettingsResult(QStringLiteral("first"),
                                                  first.first().resultId),
           QStringLiteral("accepted"));
  QCOMPARE(opener.calls.size(), 1);
  QCOMPARE(opener.calls.first().routeId,
           QStringLiteral("settings.hyprland.catalog.system.render"));
  QCOMPARE(opener.calls.first().anchorId,
           QStringLiteral("catalog-system-render"));

  const auto replaced = fixture.service.QuerySettings(
      QStringLiteral("first"), QStringLiteral("Searchd"), 1);
  QCOMPARE(replaced.size(), 1);
  QCOMPARE(fixture.service.ActivateSettingsResult(QStringLiteral("first"),
                                                  first.first().resultId),
           QStringLiteral("result-unavailable"));

  opener.status = SearchSettingsOpenStatus::Rejected;
  QCOMPARE(fixture.service.ActivateSettingsResult(QStringLiteral("first"),
                                                  replaced.first().resultId),
           QStringLiteral("rejected"));
  QCOMPARE(opener.calls.constLast().routeId,
           QStringLiteral("settings.searchd"));
  QVERIFY(opener.calls.constLast().anchorId.isEmpty());
}

void SearchdSettingsProviderTest::rejectsMalformedQueryAndActivationBounds() {
  ServiceFixture fixture;
  const QString tooLongQuery(maximumSettingsRouteQueryCodeUnits + 1,
                             QLatin1Char('x'));
  const QString expandsPastNormalizedLimit(129, QChar(0xfb03));
  const QString malformedUtf16(1, QChar(0xd800));

  QVERIFY(fixture.service.QuerySettings(QString{}, QStringLiteral("bar"), 1)
              .isEmpty());
  QVERIFY(fixture.service
              .QuerySettings(QStringLiteral("bad/request"),
                             QStringLiteral("bar"), 1)
              .isEmpty());
  QVERIFY(fixture.service
              .QuerySettings(QStringLiteral("too-long-query"), tooLongQuery, 1)
              .isEmpty());
  QVERIFY(fixture.service
              .QuerySettings(QStringLiteral("expanded-query"),
                             expandsPastNormalizedLimit, 1)
              .isEmpty());
  QVERIFY(
      fixture.service
          .QuerySettings(QStringLiteral("malformed-query"), malformedUtf16, 1)
          .isEmpty());
  QVERIFY(
      fixture.service
          .QuerySettings(QStringLiteral("zero-limit"), QStringLiteral("bar"), 0)
          .isEmpty());
  QVERIFY(fixture.service
              .QuerySettings(QStringLiteral("large-limit"),
                             QStringLiteral("bar"),
                             maximumSettingsRouteResults + 1)
              .isEmpty());

  QVERIFY(fixture.service
              .ActivateSettingsResult(QString{}, QStringLiteral("result"))
              .isEmpty());
  QVERIFY(fixture.service
              .ActivateSettingsResult(QStringLiteral("bad/request"),
                                      QStringLiteral("result"))
              .isEmpty());
  QVERIFY(fixture.service
              .ActivateSettingsResult(QStringLiteral("activation"),
                                      QString(129, QLatin1Char('x')))
              .isEmpty());
}

void SearchdSettingsProviderTest::
    capabilitiesExpireAndRespectPerCallerBounds() {
  {
    ServiceFixture expiring(SearchServiceRuntimeLimits{
        .filesystemCapabilityLifetimeMilliseconds = 60000,
        .settingsCapabilityLifetimeMilliseconds = 20,
    });
    RecordingSettingsOpener opener;
    expiring.service.setSettingsOpener(&opener);
    const auto rows = expiring.service.QuerySettings(QStringLiteral("expiry"),
                                                     QStringLiteral("Bar"), 1);
    QCOMPARE(rows.size(), 1);
    QTest::qWait(35);
    QCOMPARE(expiring.service.ActivateSettingsResult(QStringLiteral("expiry"),
                                                     rows.first().resultId),
             QStringLiteral("result-unavailable"));
    QVERIFY(opener.calls.isEmpty());
  }

  ServiceFixture bounded;
  RecordingSettingsOpener opener;
  bounded.service.setSettingsOpener(&opener);
  QString oldestResult;
  QString newestResult;
  for (int index = 0; index < 129; ++index) {
    const auto requestId = QStringLiteral("bound-%1").arg(index);
    const auto rows =
        bounded.service.QuerySettings(requestId, QStringLiteral("Bar"), 1);
    QCOMPARE(rows.size(), 1);
    if (index == 0)
      oldestResult = rows.first().resultId;
    if (index == 128)
      newestResult = rows.first().resultId;
  }
  QCOMPARE(bounded.service.ActivateSettingsResult(QStringLiteral("bound-0"),
                                                  oldestResult),
           QStringLiteral("result-unavailable"));
  QCOMPARE(bounded.service.ActivateSettingsResult(QStringLiteral("bound-128"),
                                                  newestResult),
           QStringLiteral("accepted"));
  QCOMPARE(opener.calls.size(), 1);
  QCOMPARE(opener.calls.first().routeId, QStringLiteral("settings.bar"));
  QVERIFY(opener.calls.first().anchorId.isEmpty());
}

QTEST_GUILESS_MAIN(SearchdSettingsProviderTest)

#include "searchd_settings_provider_test.moc"
