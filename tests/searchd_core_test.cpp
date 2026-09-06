#include "searchd/application_category.h"
#include "searchd/application_ranker.h"
#include "searchd/application_record.h"
#include "searchd/launcher_core.h"

#include <QtTest>

#include <algorithm>
#include <memory>
#include <optional>
#include <random>
#include <utility>

using namespace HyprShelld::Searchd;

namespace {

[[nodiscard]] ApplicationRecord
application(QString id, QString name, QString genericName = {},
            QStringList keywords = {}, QStringList categories = {},
            QVector<ApplicationAction> actions = {}) {
  return ApplicationRecord(ApplicationRecordData{
      .desktopId = std::move(id),
      .name = std::move(name),
      .genericName = std::move(genericName),
      .comment = {},
      .keywords = std::move(keywords),
      .iconName = {},
      .freedesktopCategories = std::move(categories),
      .actions = std::move(actions),
      .terminal = false,
      .dbusActivatable = false,
  });
}

[[nodiscard]] QStringList
rankedIds(const QVector<RankedApplication> &applications) {
  QStringList result;
  result.reserve(applications.size());
  for (const auto &candidate : applications) {
    result.append(candidate.application().desktopId());
  }
  return result;
}

[[nodiscard]] QStringList
applicationIds(const QVector<ApplicationRecord> &applications) {
  QStringList result;
  result.reserve(applications.size());
  for (const auto &candidate : applications) {
    result.append(candidate.desktopId());
  }
  return result;
}

[[nodiscard]] std::shared_ptr<const ApplicationCatalogSnapshot>
catalogSnapshot(const quint64 generation,
                QVector<ApplicationRecord> applications) {
  auto created =
      ApplicationCatalogSnapshot::create(generation, std::move(applications));
  if (!created)
    return {};
  return std::make_shared<ApplicationCatalogSnapshot>(std::move(*created));
}

class FakeCatalog final : public ApplicationCatalogSource {
public:
  std::shared_ptr<const ApplicationCatalogSnapshot> current;

  [[nodiscard]] std::shared_ptr<const ApplicationCatalogSnapshot>
  snapshot() const override {
    return current;
  }
};

class FakeActivation final : public ApplicationActivationBackend {
public:
  QVector<ApplicationActivationRequest> calls;
  ApplicationActivationResult result{ApplicationActivationStatus::Accepted};

  [[nodiscard]] ApplicationActivationResult
  activate(const ApplicationActivationRequest &request) override {
    calls.append(request);
    return result;
  }
};

} // namespace

class SearchdCoreTest final : public QObject {
  Q_OBJECT

private slots:
  void normalizesUnicodeSearchText() {
    QCOMPARE(normalizeApplicationSearchText(
                 QStringView(u"\u00a0\uff26\uff4f\uff4f\tStra\u00dfe  ")),
             QString::fromUtf8("foo stra\xc3\x9f"
                               "e"));
    QCOMPARE(normalizeApplicationSearchText(QStringView(u"Cafe\u0301")),
             QString::fromUtf8("caf\xc3\xa9"));

    const auto record = application(
        QStringLiteral("org.example.Unicode.desktop"),
        QString::fromUtf8("Stra\xc3\x9f"
                          "e"),
        QStringView(u"\uff34\uff45\uff52\uff4d\uff49\uff4e\uff41\uff4c")
            .toString(),
        {QStringView(u"\u00a0Console\tTool ").toString()});
    QCOMPARE(record.normalizedName(), QString::fromUtf8("stra\xc3\x9f"
                                                        "e"));
    QCOMPARE(record.normalizedGenericName(), QStringLiteral("terminal"));
    QCOMPARE(record.normalizedKeywords(),
             QStringList{QStringLiteral("console tool")});
  }

  void ranksEveryAcceptedMatchBand() {
    const QVector records{
        application(QStringLiteral("01"), QStringLiteral("Term")),
        application(QStringLiteral("02"), QStringLiteral("Terminal")),
        application(QStringLiteral("03"), QStringLiteral("Open_term")),
        application(QStringLiteral("04"), QStringLiteral("Determine")),
        application(QStringLiteral("05"), QStringLiteral("Console"),
                    QStringLiteral("Terminal emulator")),
        application(QStringLiteral("06"), QStringLiteral("Prompt"), {},
                    {QStringLiteral("xterminal")}),
        application(QStringLiteral("07"), QStringLiteral("T-e-r-m")),
    };

    const auto result =
        ApplicationRanker::rank(records, QStringLiteral("term"), {}, 20);
    QCOMPARE(rankedIds(result), QStringList({
                                    QStringLiteral("01"),
                                    QStringLiteral("02"),
                                    QStringLiteral("03"),
                                    QStringLiteral("04"),
                                    QStringLiteral("05"),
                                    QStringLiteral("06"),
                                    QStringLiteral("07"),
                                }));
    QCOMPARE(result.size(), 7);
    QVERIFY(result.at(0).matchClass() == ApplicationMatchClass::ExactName);
    QVERIFY(result.at(1).matchClass() == ApplicationMatchClass::NamePrefix);
    QVERIFY(result.at(2).matchClass() == ApplicationMatchClass::NameWordPrefix);
    QCOMPARE(result.at(2).matchPosition(), 5);
    QVERIFY(result.at(3).matchClass() == ApplicationMatchClass::NameSubstring);
    QVERIFY(result.at(4).matchClass() ==
            ApplicationMatchClass::GenericOrKeywordPrefix);
    QVERIFY(result.at(4).matchField() == ApplicationMatchField::GenericName);
    QVERIFY(result.at(5).matchClass() ==
            ApplicationMatchClass::GenericOrKeywordSubstring);
    QVERIFY(result.at(5).matchField() == ApplicationMatchField::Keyword);
    QVERIFY(result.at(6).matchClass() ==
            ApplicationMatchClass::OrderedSubsequence);
  }

  void appliesTheLexicographicRankKey() {
    auto result = ApplicationRanker::rank(
        {
            application(QStringLiteral("keyword"), QStringLiteral("Alpha"), {},
                        {QStringLiteral("term tool")}),
            application(QStringLiteral("generic"), QStringLiteral("Zulu"),
                        QStringLiteral("term tool")),
        },
        QStringLiteral("term"));
    QCOMPARE(rankedIds(result), QStringList({QStringLiteral("generic"),
                                             QStringLiteral("keyword")}));

    result = ApplicationRanker::rank(
        {
            application(QStringLiteral("position-two"),
                        QStringLiteral("xxterm")),
            application(QStringLiteral("compact-long"),
                        QStringLiteral("xterm-suffix")),
            application(QStringLiteral("compact-short"),
                        QStringLiteral("xterm")),
        },
        QStringLiteral("term"));
    QCOMPARE(rankedIds(result), QStringList({
                                    QStringLiteral("compact-short"),
                                    QStringLiteral("compact-long"),
                                    QStringLiteral("position-two"),
                                }));

    result = ApplicationRanker::rank(
        {
            application(QStringLiteral("a"), QStringLiteral("Term A")),
            application(QStringLiteral("b"), QStringLiteral("Term B")),
        },
        QStringLiteral("term"), {QStringLiteral("b"), QStringLiteral("a")});
    QCOMPARE(rankedIds(result),
             QStringList({QStringLiteral("b"), QStringLiteral("a")}));

    result = ApplicationRanker::rank(
        {
            application(QStringLiteral("z"), QStringLiteral("Term A")),
            application(QStringLiteral("a"), QStringLiteral("Term A")),
        },
        QStringLiteral("term"));
    QCOMPARE(rankedIds(result),
             QStringList({QStringLiteral("a"), QStringLiteral("z")}));
  }

  void usesUnicodeScalarPositionsAndBoundsSubsequences() {
    const auto face = QString::fromUcs4(U"\U0001f600");
    auto result = ApplicationRanker::rank(
        {application(QStringLiteral("word"), face + QStringLiteral("_Bolt"))},
        QStringLiteral("bolt"));
    QCOMPARE(result.size(), 1);
    QVERIFY(result.first().matchClass() ==
            ApplicationMatchClass::NameWordPrefix);
    QCOMPARE(result.first().matchPosition(), 2);

    result = ApplicationRanker::rank(
        {application(QStringLiteral("scalar-subsequence"),
                     face + QStringLiteral("-b"))},
        face + QStringLiteral("b"));
    QCOMPARE(result.size(), 1);
    QVERIFY(result.first().matchClass() ==
            ApplicationMatchClass::OrderedSubsequence);
    QCOMPARE(result.first().matchPosition(), 0);
    QCOMPARE(result.first().matchSpan(), 3);

    const auto exactlyBounded = QStringLiteral("a") +
                                QString(254, QLatin1Char('x')) +
                                QStringLiteral("b");
    const auto overBound = QStringLiteral("a") +
                           QString(255, QLatin1Char('x')) + QStringLiteral("b");
    QCOMPARE(ApplicationRanker::rank(
                 {application(QStringLiteral("bounded"), exactlyBounded)},
                 QStringLiteral("ab"))
                 .size(),
             1);
    QVERIFY(ApplicationRanker::rank(
                {application(QStringLiteral("over"), overBound)},
                QStringLiteral("ab"))
                .isEmpty());

    QString query64(64, QLatin1Char('a'));
    QString field64;
    for (qsizetype index = 0; index < query64.size(); ++index) {
      if (index != 0)
        field64.append(QLatin1Char('-'));
      field64.append(QLatin1Char('a'));
    }
    QCOMPARE(ApplicationRanker::rank(
                 {application(QStringLiteral("q64"), field64)}, query64)
                 .size(),
             1);
    const auto query65 = query64 + QLatin1Char('a');
    const auto field65 = field64 + QStringLiteral("-a");
    QVERIFY(ApplicationRanker::rank(
                {application(QStringLiteral("q65"), field65)}, query65)
                .isEmpty());
  }

  void ordersRepeatedScalarSubsequencesByPositionBeforeCompactness() {
    const auto result = ApplicationRanker::rank(
        {
            application(QStringLiteral("earlier-loose"),
                        QStringLiteral("a-----a-b-a-b")),
            application(QStringLiteral("later-tight"),
                        QStringLiteral("x-a-a-b")),
        },
        QStringLiteral("aab"));

    QCOMPARE(rankedIds(result), QStringList({
                                    QStringLiteral("earlier-loose"),
                                    QStringLiteral("later-tight"),
                                }));
    QVERIFY(result.at(0).matchClass() ==
            ApplicationMatchClass::OrderedSubsequence);
    QCOMPARE(result.at(0).matchPosition(), 0);
    QCOMPARE(result.at(0).matchSpan(), 9);
    QCOMPARE(result.at(1).matchPosition(), 2);
    QCOMPARE(result.at(1).matchSpan(), 5);
  }

  void mapsTheFixedProductCategories() {
    QStringList names;
    for (const auto category : fixedApplicationCategories) {
      names.append(applicationCategoryName(category));
    }
    QCOMPARE(names, QStringList({
                        QStringLiteral("All"),
                        QStringLiteral("Favorites"),
                        QStringLiteral("Development"),
                        QStringLiteral("Internet"),
                        QStringLiteral("Office"),
                        QStringLiteral("Graphics"),
                        QStringLiteral("Audio & Video"),
                        QStringLiteral("Games"),
                        QStringLiteral("System"),
                        QStringLiteral("Utilities"),
                        QStringLiteral("Other"),
                    }));

    const auto multi =
        application(QStringLiteral("multi"), QStringLiteral("Multi"), {}, {},
                    {
                        QStringLiteral("Utility"),
                        QStringLiteral("Network"),
                        QStringLiteral("Development"),
                    });
    QCOMPARE(mappedApplicationCategories(multi),
             QVector({
                 ApplicationCategory::Development,
                 ApplicationCategory::Internet,
                 ApplicationCategory::Utilities,
             }));
    const auto unknown =
        application(QStringLiteral("unknown"), QStringLiteral("Unknown"), {},
                    {}, {QStringLiteral("Science")});
    QCOMPARE(mappedApplicationCategories(unknown),
             QVector({ApplicationCategory::Other}));
    QVERIFY(applicationBelongsToCategory(unknown, ApplicationCategory::All));
    QVERIFY(
        !applicationBelongsToCategory(unknown, ApplicationCategory::Favorites));
  }

  void rejectsInvalidCatalogIdentityBeforePublication() {
    auto created = ApplicationCatalogSnapshot::create(
        1, {application({}, QStringLiteral("Empty ID"))});
    QVERIFY(!created.has_value());
    QVERIFY(created.error() ==
            ApplicationCatalogValidationError::InvalidDesktopId);

    created = ApplicationCatalogSnapshot::create(
        1, {
               application(QStringLiteral("duplicate.desktop"),
                           QStringLiteral("First")),
               application(QStringLiteral("duplicate.desktop"),
                           QStringLiteral("Second")),
           });
    QVERIFY(!created.has_value());
    QVERIFY(created.error() ==
            ApplicationCatalogValidationError::DuplicateDesktopId);

    auto controlDesktopId = QStringLiteral("control");
    controlDesktopId.append(QChar::Null);
    created = ApplicationCatalogSnapshot::create(
        1, {application(controlDesktopId, QStringLiteral("Control"))});
    QVERIFY(!created.has_value());
    QVERIFY(created.error() ==
            ApplicationCatalogValidationError::InvalidDesktopId);

    auto unpairedHighDesktopId = QStringLiteral("unpaired-high-");
    unpairedHighDesktopId.append(QChar(static_cast<char16_t>(0xd800)));
    created = ApplicationCatalogSnapshot::create(
        1,
        {application(unpairedHighDesktopId, QStringLiteral("Unpaired high"))});
    QVERIFY(!created.has_value());
    QVERIFY(created.error() ==
            ApplicationCatalogValidationError::InvalidDesktopId);

    auto unpairedLowDesktopId = QStringLiteral("unpaired-low-");
    unpairedLowDesktopId.append(QChar(static_cast<char16_t>(0xdc00)));
    created = ApplicationCatalogSnapshot::create(
        1, {application(unpairedLowDesktopId, QStringLiteral("Unpaired low"))});
    QVERIFY(!created.has_value());
    QVERIFY(created.error() ==
            ApplicationCatalogValidationError::InvalidDesktopId);

    created = ApplicationCatalogSnapshot::create(
        1,
        {application(QString(maximumDesktopIdCodeUnits + 1, QLatin1Char('d')),
                     QStringLiteral("Long"))});
    QVERIFY(!created.has_value());
    QVERIFY(created.error() ==
            ApplicationCatalogValidationError::InvalidDesktopId);

    created = ApplicationCatalogSnapshot::create(
        1, {application(QStringLiteral("empty-action.desktop"),
                        QStringLiteral("Empty action"), {}, {}, {},
                        {ApplicationAction({}, QStringLiteral("Empty"))})});
    QVERIFY(!created.has_value());
    QVERIFY(created.error() ==
            ApplicationCatalogValidationError::InvalidActionId);

    auto unpairedLowActionId = QStringLiteral("unpaired-low-");
    unpairedLowActionId.append(QChar(static_cast<char16_t>(0xdc00)));
    created = ApplicationCatalogSnapshot::create(
        1, {application(QStringLiteral("unpaired-action.desktop"),
                        QStringLiteral("Unpaired action"), {}, {}, {},
                        {ApplicationAction(unpairedLowActionId,
                                           QStringLiteral("Unpaired low"))})});
    QVERIFY(!created.has_value());
    QVERIFY(created.error() ==
            ApplicationCatalogValidationError::InvalidActionId);

    auto unpairedHighActionId = QStringLiteral("unpaired-high-");
    unpairedHighActionId.append(QChar(static_cast<char16_t>(0xd800)));
    created = ApplicationCatalogSnapshot::create(
        1, {application(QStringLiteral("unpaired-high-action.desktop"),
                        QStringLiteral("Unpaired high action"), {}, {}, {},
                        {ApplicationAction(unpairedHighActionId,
                                           QStringLiteral("Unpaired high"))})});
    QVERIFY(!created.has_value());
    QVERIFY(created.error() ==
            ApplicationCatalogValidationError::InvalidActionId);

    created = ApplicationCatalogSnapshot::create(
        1, {application(QStringLiteral("duplicate-action.desktop"),
                        QStringLiteral("Duplicate action"), {}, {}, {},
                        {
                            ApplicationAction(QStringLiteral("new"),
                                              QStringLiteral("New")),
                            ApplicationAction(QStringLiteral("new"),
                                              QStringLiteral("New again")),
                        })});
    QVERIFY(!created.has_value());
    QVERIFY(created.error() ==
            ApplicationCatalogValidationError::DuplicateActionId);

    created = ApplicationCatalogSnapshot::create(
        1, {application(QStringLiteral("valid.desktop"),
                        QStringLiteral("Valid"), {}, {}, {},
                        {ApplicationAction(QString(maximumActionIdCodeUnits + 1,
                                                   QLatin1Char('a')),
                                           QStringLiteral("Long"))})});
    QVERIFY(!created.has_value());
    QVERIFY(created.error() ==
            ApplicationCatalogValidationError::InvalidActionId);

    const auto supplementary = QString::fromUcs4(U"\U0001f600");
    created = ApplicationCatalogSnapshot::create(
        2,
        {application(QStringLiteral("valid-") + supplementary +
                         QStringLiteral(".desktop"),
                     QStringLiteral("Valid"), {}, {}, {},
                     {ApplicationAction(QStringLiteral("new-") + supplementary,
                                        QStringLiteral("New"))})});
    QVERIFY(created.has_value());
    QCOMPARE(created->generation(), 2);
  }

  void projectsBrowseCategoriesAndFavorites() {
    FakeCatalog catalog;
    FakeActivation activation;
    catalog.current = catalogSnapshot(
        9, QVector{
               application(QStringLiteral("z.desktop"), QStringLiteral("Zulu"),
                           {}, {}, {QStringLiteral("Network")}),
               application(QStringLiteral("a.desktop"), QStringLiteral("Alpha"),
                           {}, {}, {QStringLiteral("Utility")}),
               application(QStringLiteral("b.desktop"), QStringLiteral("Beta"),
                           {}, {}, {QStringLiteral("Network")}),
           });
    LauncherCore core(catalog, activation);

    const auto all = core.applications(ApplicationCategory::All);
    QVERIFY(all.has_value());
    QCOMPARE(all->catalogGeneration(), 9);
    QCOMPARE(applicationIds(all->applications()),
             QStringList({
                 QStringLiteral("a.desktop"),
                 QStringLiteral("b.desktop"),
                 QStringLiteral("z.desktop"),
             }));
    const auto internet = core.applications(ApplicationCategory::Internet);
    QVERIFY(internet.has_value());
    QCOMPARE(applicationIds(internet->applications()),
             QStringList({
                 QStringLiteral("b.desktop"),
                 QStringLiteral("z.desktop"),
             }));
    const QStringList favorites{
        QStringLiteral("missing.desktop"),
        QStringLiteral("z.desktop"),
        QStringLiteral("a.desktop"),
        QStringLiteral("z.desktop"),
        QStringLiteral("also-missing.desktop"),
        QStringLiteral("missing.desktop"),
    };
    const auto favoriteApplications =
        core.applications(ApplicationCategory::Favorites, favorites);
    QVERIFY(favoriteApplications.has_value());
    QCOMPARE(applicationIds(favoriteApplications->applications()),
             QStringList({
                 QStringLiteral("z.desktop"),
                 QStringLiteral("a.desktop"),
             }));
    QCOMPARE(missingFavoriteDesktopIds(favorites, *catalog.current),
             QStringList({
                 QStringLiteral("missing.desktop"),
                 QStringLiteral("also-missing.desktop"),
             }));
    const auto blankQuery =
        core.query(QStringLiteral("  \t"), ApplicationCategory::All);
    QVERIFY(blankQuery.has_value());
    QCOMPARE(blankQuery->catalogGeneration(), 9);
    QVERIFY(blankQuery->applications().isEmpty());
  }

  void retainsSelectionByDesktopId() {
    const QVector records{
        application(QStringLiteral("first"), QStringLiteral("First")),
        application(QStringLiteral("second"), QStringLiteral("Second")),
    };
    QCOMPARE(selectedApplicationDesktopId(QStringLiteral("second"), records),
             QStringLiteral("second"));
    QCOMPARE(selectedApplicationDesktopId(QStringLiteral("missing"), records),
             QStringLiteral("first"));
    QVERIFY(selectedApplicationDesktopId(QStringLiteral("first"),
                                         QVector<ApplicationRecord>{})
                .isEmpty());

    const auto ranked =
        ApplicationRanker::rank(records, QStringLiteral("second"));
    QCOMPARE(selectedApplicationDesktopId(QStringLiteral("second"), ranked),
             QStringLiteral("second"));
  }

  void rejectsStaleOrUntypedActivationBeforeTheBackend() {
    FakeCatalog catalog;
    FakeActivation activation;
    catalog.current = catalogSnapshot(
        7, QVector{
               application(QStringLiteral("org.example.App.desktop"),
                           QStringLiteral("App"), {}, {}, {},
                           {ApplicationAction(QStringLiteral("new-window"),
                                              QStringLiteral("New Window"))})});
    LauncherCore core(catalog, activation);

    const auto generationSevenResult = core.query(QStringLiteral("app"));
    QVERIFY(generationSevenResult.has_value());
    QCOMPARE(generationSevenResult->catalogGeneration(), 7);
    QCOMPARE(generationSevenResult->applications().size(), 1);

    auto result = core.activate(ApplicationActivationRequest(
        7, QString(maximumDesktopIdCodeUnits + 1, QLatin1Char('d'))));
    QVERIFY(result.status() == ApplicationActivationStatus::EntryUnavailable);
    QVERIFY(activation.calls.isEmpty());

    auto unpairedHighDesktopId = QStringLiteral("unpaired-high-");
    unpairedHighDesktopId.append(QChar(static_cast<char16_t>(0xd800)));
    result =
        core.activate(ApplicationActivationRequest(7, unpairedHighDesktopId));
    QVERIFY(result.status() == ApplicationActivationStatus::EntryUnavailable);
    QVERIFY(activation.calls.isEmpty());

    result = core.activate(ApplicationActivationRequest(
        7, QStringLiteral("org.example.App.desktop"),
        QString(maximumActionIdCodeUnits + 1, QLatin1Char('a'))));
    QVERIFY(result.status() == ApplicationActivationStatus::ActionUnavailable);
    QVERIFY(activation.calls.isEmpty());

    auto unpairedLowActionId = QStringLiteral("unpaired-low-");
    unpairedLowActionId.append(QChar(static_cast<char16_t>(0xdc00)));
    result = core.activate(ApplicationActivationRequest(
        7, QStringLiteral("org.example.App.desktop"), unpairedLowActionId));
    QVERIFY(result.status() == ApplicationActivationStatus::ActionUnavailable);
    QVERIFY(activation.calls.isEmpty());

    auto invalidToken = QStringLiteral("token");
    invalidToken.append(QChar::Null);
    result = core.activate(ApplicationActivationRequest(
        7, QStringLiteral("org.example.App.desktop"), std::nullopt,
        invalidToken));
    QVERIFY(result.status() ==
            ApplicationActivationStatus::ActivationContextUnavailable);
    QVERIFY(activation.calls.isEmpty());

    auto unpairedHighToken = QStringLiteral("token-");
    unpairedHighToken.append(QChar(static_cast<char16_t>(0xd800)));
    result = core.activate(ApplicationActivationRequest(
        7, QStringLiteral("org.example.App.desktop"), std::nullopt,
        unpairedHighToken));
    QVERIFY(result.status() ==
            ApplicationActivationStatus::ActivationContextUnavailable);
    QVERIFY(activation.calls.isEmpty());

    auto unpairedLowToken = QStringLiteral("token-");
    unpairedLowToken.append(QChar(static_cast<char16_t>(0xdc00)));
    result = core.activate(ApplicationActivationRequest(
        7, QStringLiteral("org.example.App.desktop"), std::nullopt,
        unpairedLowToken));
    QVERIFY(result.status() ==
            ApplicationActivationStatus::ActivationContextUnavailable);
    QVERIFY(activation.calls.isEmpty());

    result = core.activate(ApplicationActivationRequest(
        6, QStringLiteral("org.example.App.desktop")));
    QVERIFY(result.status() == ApplicationActivationStatus::StaleCatalog);
    QVERIFY(activation.calls.isEmpty());

    result = core.activate(ApplicationActivationRequest(
        7, QStringLiteral("org.example.Missing.desktop")));
    QVERIFY(result.status() == ApplicationActivationStatus::EntryUnavailable);
    QVERIFY(activation.calls.isEmpty());

    result = core.activate(ApplicationActivationRequest(
        7, QStringLiteral("org.example.App.desktop"),
        QStringLiteral("undeclared")));
    QVERIFY(result.status() == ApplicationActivationStatus::ActionUnavailable);
    QVERIFY(activation.calls.isEmpty());

    const ApplicationActivationRequest request(
        7, QStringLiteral("org.example.App.desktop"),
        QStringLiteral("new-window"),
        QStringLiteral("wayland-token-") + QString::fromUcs4(U"\U0001f600"));
    result = core.activate(request);
    QVERIFY(result.status() == ApplicationActivationStatus::Accepted);
    QCOMPARE(activation.calls, QVector({request}));

    catalog.current = catalogSnapshot(8, catalog.current->applications());
    QCOMPARE(generationSevenResult->catalogGeneration(), 7);
    QCOMPARE(
        generationSevenResult->applications().first().application().desktopId(),
        QStringLiteral("org.example.App.desktop"));
    result = core.activate(request);
    QVERIFY(result.status() == ApplicationActivationStatus::StaleCatalog);
    QCOMPARE(activation.calls.size(), 1);

    catalog.current.reset();
    result = core.activate(request);
    QVERIFY(result.status() == ApplicationActivationStatus::CatalogUnavailable);
    QCOMPARE(activation.calls.size(), 1);
    QVERIFY(!core.query(QStringLiteral("app")).has_value());
  }

  void isShuffleAndTopKDeterministicWithoutPretruncation() {
    QVector<ApplicationRecord> records;
    records.reserve(300);
    for (int index = 299; index >= 0; --index) {
      records.append(application(QStringLiteral("org.example.%1.desktop")
                                     .arg(index, 3, 10, QLatin1Char('0')),
                                 QStringLiteral("Tool")));
    }

    const auto expected = rankedIds(
        ApplicationRanker::rank(records, QStringLiteral("tool"), {}, 5));
    QCOMPARE(expected, QStringList({
                           QStringLiteral("org.example.000.desktop"),
                           QStringLiteral("org.example.001.desktop"),
                           QStringLiteral("org.example.002.desktop"),
                           QStringLiteral("org.example.003.desktop"),
                           QStringLiteral("org.example.004.desktop"),
                       }));

    std::mt19937 generator(42);
    for (int iteration = 0; iteration < 10; ++iteration) {
      std::shuffle(records.begin(), records.end(), generator);
      QCOMPARE(rankedIds(ApplicationRanker::rank(
                   records, QStringLiteral("tool"), {}, 5)),
               expected);
    }
    const auto capped =
        ApplicationRanker::rank(records, QStringLiteral("tool"), {}, 1000);
    QCOMPARE(capped.size(), maximumRankedApplications);
    QCOMPARE(capped.first().application().desktopId(),
             QStringLiteral("org.example.000.desktop"));
    QCOMPARE(capped.last().application().desktopId(),
             QStringLiteral("org.example.255.desktop"));

    QVector<ApplicationRecord> largeCatalog;
    largeCatalog.reserve(10'001);
    for (int index = 0; index < 10'000; ++index) {
      largeCatalog.append(
          application(QStringLiteral("org.example.app-%1.desktop").arg(index),
                      QStringLiteral("App %1").arg(index)));
    }
    largeCatalog.append(
        application(QStringLiteral("org.example.needle.desktop"),
                    QStringLiteral("Needle")));
    FakeCatalog catalog;
    FakeActivation activation;
    catalog.current = catalogSnapshot(11, largeCatalog);
    LauncherCore core(catalog, activation);
    const auto all = core.applications(ApplicationCategory::All);
    QVERIFY(all.has_value());
    QCOMPARE(all->applications().size(), largeCatalog.size());
    const auto needle = core.query(QStringLiteral("needle"));
    QVERIFY(needle.has_value());
    QCOMPARE(rankedIds(needle->applications()),
             QStringList({QStringLiteral("org.example.needle.desktop")}));
  }
};

QTEST_APPLESS_MAIN(SearchdCoreTest)

#include "searchd_core_test.moc"
