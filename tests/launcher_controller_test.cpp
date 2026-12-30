#include "dock_settings_launcher.h"
#include "launcher_controller.h"
#include "searchd/search1_dbus_types.h"

#include <QDBusConnection>
#include <QDBusContext>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <QSignalSpy>
#include <QtTest>

#include <algorithm>
#include <utility>

namespace {

using HyprShelld::Search1::ApplicationActionRow;
using HyprShelld::Search1::ApplicationActionRows;
using HyprShelld::Search1::ApplicationQueryRow;
using HyprShelld::Search1::ApplicationQueryRows;
using HyprShelld::Search1::ApplicationRow;
using HyprShelld::Search1::ApplicationRows;

const QString serviceName = QStringLiteral("org.hyprshelld.Search1");
const QString objectPath = QStringLiteral("/org/hyprshelld/Search1");
const QString staleError =
    QStringLiteral("org.hyprshelld.Search1.Error.StaleCatalog");
const QString canceledError =
    QStringLiteral("org.hyprshelld.Search1.Error.RequestCanceled");

ApplicationRow application(const int index, const bool hasActions = false) {
  return {
      .desktopId = QStringLiteral("org.example.App%1.desktop")
                       .arg(index, 3, 10, QLatin1Char('0')),
      .name = QStringLiteral("Application %1").arg(index),
      .genericName = QStringLiteral("Tool %1").arg(index),
      .comment = QStringLiteral("A safe application number %1").arg(index),
      .iconName = QStringLiteral("application-x-executable"),
      .hasActions = hasActions,
  };
}

ApplicationQueryRow queryRow(const ApplicationRow &row,
                             const QString &matchClass) {
  return {
      .desktopId = row.desktopId,
      .name = row.name,
      .genericName = row.genericName,
      .comment = row.comment,
      .iconName = row.iconName,
      .hasActions = row.hasActions,
      .matchClass = matchClass,
      .matchField = QStringLiteral("name"),
  };
}

QSet<QString> keySet(const QVariantMap &map) {
  const auto keys = map.keys();
  return QSet<QString>(keys.cbegin(), keys.cend());
}

class FakeSearch final : public QObject, protected QDBusContext {
  Q_OBJECT
  Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.Search1")

public:
  enum class RowFault {
    None,
    Duplicate,
    Malformed,
    Oversized,
    BadGeneration,
    StuckPage,
    OutOfContractNextOffset,
  };

  explicit FakeSearch(QDBusConnection connection)
      : connection_(std::move(connection)) {}

  bool start() {
    if (running_)
      return true;
    running_ = connection_.registerService(serviceName);
    return running_;
  }

  void stop() {
    if (!running_)
      return;
    connection_.unregisterService(serviceName);
    running_ = false;
  }

  void reset() {
    stop();
    status_ = QStringLiteral("ready");
    generation_ = 1;
    errorCode_ = QStringLiteral("none");
    applications_.clear();
    actions_.clear();
    rowFault_ = RowFault::None;
    actionFault_ = RowFault::None;
    holdQueries_ = false;
    ignoreCancellation_ = false;
    heldQueries_.clear();
    holdBrowse_ = false;
    heldBrowse_ = {};
    queryRequests_.clear();
    canceledRequests_.clear();
    browseOffsets_.clear();
    maximumHeldQueries_ = 0;
    activationStatus_ = QStringLiteral("accepted");
    activationDesktopId_.clear();
    activationActionId_.clear();
    activationToken_.clear();
    refreshCount_ = 0;
  }

  void setApplications(ApplicationRows applications) {
    applications_ = std::move(applications);
  }

  void setActions(const QString &desktopId, ApplicationActionRows actions) {
    actions_.insert(desktopId, std::move(actions));
  }

  void setState(QString status, const qulonglong generation, QString errorCode,
                const bool publish = true) {
    status_ = std::move(status);
    generation_ = generation;
    errorCode_ = std::move(errorCode);
    if (publish && running_) {
      emit ApplicationCatalogChanged(status_, generation_, errorCode_);
    }
  }

  void setRowFault(const RowFault fault) { rowFault_ = fault; }

  void setActionFault(const RowFault fault) { actionFault_ = fault; }

  void setHoldQueries(const bool hold, const bool ignoreCancellation = false) {
    holdQueries_ = hold;
    ignoreCancellation_ = ignoreCancellation;
  }

  void holdBrowse() { holdBrowse_ = true; }

  bool releaseBrowse() {
    holdBrowse_ = false;
    return connection_.send(heldBrowse_);
  }

  [[nodiscard]] QStringList queryRequests() const { return queryRequests_; }

  [[nodiscard]] QStringList canceledRequests() const {
    return canceledRequests_;
  }

  [[nodiscard]] QList<uint> browseOffsets() const { return browseOffsets_; }

  [[nodiscard]] int heldQueryCount() const { return heldQueries_.size(); }

  [[nodiscard]] int maximumHeldQueries() const { return maximumHeldQueries_; }

  bool completeHeldQuery(const QString &requestId, ApplicationQueryRows rows,
                         const qulonglong generation) {
    const auto found = heldQueries_.find(requestId);
    if (found == heldQueries_.end())
      return false;
    const auto request = found.value();
    heldQueries_.erase(found);
    return connection_.send(request.createReply({
        QVariant::fromValue(std::move(rows)),
        QVariant::fromValue(generation),
    }));
  }

  void setActivationStatus(QString status) {
    activationStatus_ = std::move(status);
  }

  [[nodiscard]] QString activationDesktopId() const {
    return activationDesktopId_;
  }

  [[nodiscard]] QString activationActionId() const {
    return activationActionId_;
  }

  [[nodiscard]] QString activationToken() const { return activationToken_; }

  [[nodiscard]] int refreshCount() const { return refreshCount_; }

public slots:
  QString GetApplicationCatalogState(qulonglong &generation,
                                     QString &errorCode) {
    generation = generation_;
    errorCode = errorCode_;
    return status_;
  }

  QString RefreshApplicationCatalog(qulonglong &generation,
                                    QString &errorCode) {
    ++refreshCount_;
    generation = generation_;
    errorCode = errorCode_;
    return status_;
  }

  ApplicationRows ListApplications(const qulonglong expectedGeneration,
                                   const QString &category, const uint offset,
                                   const uint limit, qulonglong &generation,
                                   uint &nextOffset, bool &hasMore) {
    Q_UNUSED(category)
    browseOffsets_.append(offset);
    generation =
        rowFault_ == RowFault::BadGeneration ? generation_ + 1 : generation_;
    if (expectedGeneration != generation_) {
      sendErrorReply(staleError, QStringLiteral("stale"));
      return {};
    }

    const auto first = std::min<qsizetype>(offset, applications_.size());
    const auto last = std::min<qsizetype>(first + static_cast<qsizetype>(limit),
                                          applications_.size());
    ApplicationRows rows;
    rows.reserve(last - first + 1);
    for (auto index = first; index < last; ++index) {
      rows.append(applications_.at(index));
    }
    nextOffset = static_cast<uint>(last);
    hasMore = last < applications_.size();

    if (rowFault_ == RowFault::Duplicate && offset > 0 && !rows.isEmpty()) {
      rows[0] = applications_.constFirst();
    } else if (rowFault_ == RowFault::Malformed && !rows.isEmpty()) {
      rows[0].name = QStringLiteral("unsafe\nname");
    } else if (rowFault_ == RowFault::Oversized) {
      rows.append(application(999));
    } else if (rowFault_ == RowFault::StuckPage) {
      hasMore = true;
      nextOffset = offset;
    } else if (rowFault_ == RowFault::OutOfContractNextOffset) {
      hasMore = true;
      nextOffset = 65536U;
    }
    if (holdBrowse_) {
      setDelayedReply(true);
      heldBrowse_ = message().createReply(
          {QVariant::fromValue(rows), QVariant::fromValue(generation),
           QVariant::fromValue(nextOffset), QVariant::fromValue(hasMore)});
      return {};
    }
    return rows;
  }

  ApplicationQueryRows QueryApplications(const QString &requestId,
                                         const qulonglong expectedGeneration,
                                         const QString &query,
                                         const QString &category,
                                         const uint limit,
                                         qulonglong &generation) {
    Q_UNUSED(category)
    queryRequests_.append(requestId);
    if (expectedGeneration != generation_) {
      sendErrorReply(staleError, QStringLiteral("stale"));
      generation = 0;
      return {};
    }

    ApplicationQueryRows rows;
    for (const auto &row : applications_) {
      if (!row.name.contains(query, Qt::CaseInsensitive))
        continue;
      rows.append(queryRow(row, QStringLiteral("name-substring")));
      if (rows.size() == limit)
        break;
    }
    generation = generation_;

    if (rowFault_ == RowFault::Duplicate && !rows.isEmpty()) {
      rows.append(rows.constFirst());
    } else if (rowFault_ == RowFault::Malformed && !rows.isEmpty()) {
      rows[0].matchClass = QStringLiteral("invented-match");
    } else if (rowFault_ == RowFault::Oversized) {
      while (rows.size() <= limit) {
        rows.append(queryRow(application(900 + rows.size()),
                             QStringLiteral("name-prefix")));
      }
    } else if (rowFault_ == RowFault::BadGeneration) {
      generation = generation_ + 1;
    }

    if (!holdQueries_)
      return rows;
    setDelayedReply(true);
    heldQueries_.insert(requestId, message());
    maximumHeldQueries_ =
        std::max(maximumHeldQueries_, static_cast<int>(heldQueries_.size()));
    return {};
  }

  void CancelQuery(const QString &requestId) {
    canceledRequests_.append(requestId);
    if (ignoreCancellation_)
      return;
    const auto found = heldQueries_.find(requestId);
    if (found == heldQueries_.end())
      return;
    connection_.send(found.value().createErrorReply(
        canceledError, QStringLiteral("canceled")));
    heldQueries_.erase(found);
  }

  ApplicationActionRows
  ListApplicationActions(const qulonglong expectedGeneration,
                         const QString &desktopId, qulonglong &generation) {
    generation =
        actionFault_ == RowFault::BadGeneration ? generation_ + 1 : generation_;
    if (expectedGeneration != generation_) {
      sendErrorReply(staleError, QStringLiteral("stale"));
      return {};
    }
    auto rows = actions_.value(desktopId);
    if (actionFault_ == RowFault::Duplicate && !rows.isEmpty()) {
      rows.append(rows.constFirst());
    } else if (actionFault_ == RowFault::Malformed && !rows.isEmpty()) {
      rows[0].id = QStringLiteral("bad\nidentifier");
    } else if (actionFault_ == RowFault::Oversized) {
      while (rows.size() <= 64) {
        rows.append({
            .id = QStringLiteral("action-%1").arg(rows.size()),
            .name = QStringLiteral("Action %1").arg(rows.size()),
            .iconName = {},
        });
      }
    }
    return rows;
  }

  QString ActivateApplication(const qulonglong expectedGeneration,
                              const QString &desktopId, const QString &actionId,
                              const QString &activationToken) {
    activationDesktopId_ = desktopId;
    activationActionId_ = actionId;
    activationToken_ = activationToken;
    return expectedGeneration == generation_ ? activationStatus_
                                             : QStringLiteral("stale-catalog");
  }

signals:
  void ApplicationCatalogChanged(const QString &status, qulonglong generation,
                                 const QString &errorCode);

private:
  QDBusConnection connection_;
  QString status_ = QStringLiteral("ready");
  qulonglong generation_ = 1;
  QString errorCode_ = QStringLiteral("none");
  ApplicationRows applications_;
  QHash<QString, ApplicationActionRows> actions_;
  RowFault rowFault_ = RowFault::None;
  RowFault actionFault_ = RowFault::None;
  bool holdQueries_ = false;
  bool holdBrowse_ = false;
  QDBusMessage heldBrowse_;
  bool ignoreCancellation_ = false;
  QHash<QString, QDBusMessage> heldQueries_;
  QStringList queryRequests_;
  QStringList canceledRequests_;
  QList<uint> browseOffsets_;
  int maximumHeldQueries_ = 0;
  QString activationStatus_ = QStringLiteral("accepted");
  QString activationDesktopId_;
  QString activationActionId_;
  QString activationToken_;
  int refreshCount_ = 0;
  bool running_ = false;
};

} // namespace

class LauncherControllerTest final : public QObject {
  Q_OBJECT

private slots:
  void initTestCase() {
    qDBusRegisterMetaType<ApplicationRow>();
    qDBusRegisterMetaType<ApplicationRows>();
    qDBusRegisterMetaType<ApplicationQueryRow>();
    qDBusRegisterMetaType<ApplicationQueryRows>();
    qDBusRegisterMetaType<ApplicationActionRow>();
    qDBusRegisterMetaType<ApplicationActionRows>();

    QVERIFY2(clientBus_.isConnected(),
             qPrintable(clientBus_.lastError().message()));
    QVERIFY2(serviceBus_.isConnected(),
             qPrintable(serviceBus_.lastError().message()));
    QVERIFY2(replacementBus_.isConnected(),
             qPrintable(replacementBus_.lastError().message()));
    QVERIFY(serviceBus_.registerObject(objectPath, &service_,
                                       QDBusConnection::ExportAllSlots |
                                           QDBusConnection::ExportAllSignals));
    QVERIFY(replacementBus_.registerObject(
        objectPath, &replacement_,
        QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals));
  }

  void cleanup() {
    service_.reset();
    replacement_.reset();
  }

  void dockLaunchUsesTheCurrentOwnerAndExactSettingsEntry() {
    HyprShelld::DockSettingsLauncher dock(clientBus_, nullptr);
    QVERIFY(!dock.available());
    dock.openSettings();
    QVERIFY(!dock.busy());

    QVERIFY(service_.start());
    QTRY_VERIFY(dock.available());
    service_.setState(QStringLiteral("initializing"), 0, QStringLiteral("none"));
    dock.openSettings();
    QTRY_VERIFY(!dock.busy());
    QVERIFY(!dock.errorText().isEmpty());
    QVERIFY(service_.activationDesktopId().isEmpty());

    service_.setState(QStringLiteral("ready"), 17, QStringLiteral("none"));
    dock.openSettings();
    QVERIFY(dock.busy());
    QTRY_VERIFY(!dock.busy());
    QVERIFY(dock.errorText().isEmpty());
    QCOMPARE(service_.activationDesktopId(), QStringLiteral("io.github.CoastLineSec.HyprShelld.Settings.desktop"));
    QVERIFY(service_.activationActionId().isEmpty());
    QVERIFY(service_.browseOffsets().isEmpty());

    const auto pin = QStringLiteral("example-editor.desktop");
    dock.openPinnedApplication(QStringLiteral("/not-a-desktop-entry"));
    QVERIFY(!dock.busy());
    dock.openPinnedApplication(pin);
    QTRY_VERIFY(!dock.busy());
    QCOMPARE(service_.activationDesktopId(), pin);
    QCOMPARE(service_.activationActionId(), QString());
    QVERIFY(dock.errorDesktopId().isEmpty());

    service_.stop();
    QTRY_VERIFY(!dock.available());
    replacement_.setState(QStringLiteral("degraded"), 42, QStringLiteral("monitor-unavailable"));
    replacement_.setActivationStatus(QStringLiteral("entry-unavailable"));
    QVERIFY(replacement_.start());
    QTRY_VERIFY(dock.available());
    dock.openSettings();
    QTRY_VERIFY(!dock.busy());
    QVERIFY(!dock.errorText().isEmpty());
    QCOMPARE(replacement_.activationDesktopId(), QStringLiteral("io.github.CoastLineSec.HyprShelld.Settings.desktop"));
    QCOMPARE(dock.errorDesktopId(), replacement_.activationDesktopId());
    dock.openPinnedApplication(pin);
    QTRY_VERIFY(!dock.busy());
    QCOMPARE(dock.errorDesktopId(), pin);
    QCOMPARE(replacement_.activationDesktopId(), pin);
  }

  void fixedCategoriesAndUnavailableStartup() {
    HyprShelld::LauncherController controller(clientBus_, nullptr);
    QTRY_COMPARE_WITH_TIMEOUT(controller.catalogStatus(),
                              QStringLiteral("unavailable"), 3000);
    QCOMPARE(controller.catalogErrorCode(),
             QStringLiteral("source-unavailable"));
    QCOMPARE(controller.catalogUsable(), false);
    QCOMPARE(controller.categoryModel()->count(), 11);
    const QStringList expected{
        QStringLiteral("all"),         QStringLiteral("favorites"),
        QStringLiteral("development"), QStringLiteral("internet"),
        QStringLiteral("office"),      QStringLiteral("graphics"),
        QStringLiteral("audio-video"), QStringLiteral("games"),
        QStringLiteral("system"),      QStringLiteral("utilities"),
        QStringLiteral("other"),
    };
    for (int index = 0; index < expected.size(); ++index) {
      const auto row = controller.categoryModel()->get(index);
      QCOMPARE(row.value(QStringLiteral("categoryId")).toString(),
               expected.at(index));
      QVERIFY(!row.value(QStringLiteral("name")).toString().isEmpty());
      QCOMPARE(keySet(row), QSet<QString>({QStringLiteral("categoryId"),
                                           QStringLiteral("name"),
                                           QStringLiteral("iconSource")}));
    }
    controller.selectCategory(QStringLiteral("invented"));
    QCOMPARE(controller.selectedCategoryId(), QStringLiteral("all"));
  }

  void pagesBrowsePreservesIdentityAndProvidesSafeLookup() {
    ApplicationRows rows;
    for (int index = 0; index < 130; ++index) {
      rows.append(application(index, index == 70));
    }
    service_.setApplications(rows);
    QVERIFY(service_.start());

    HyprShelld::LauncherController controller(clientBus_, nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(controller.catalogUsable(), 3000);
    QCOMPARE(controller.applicationModel()->count(), 130);
    QCOMPARE(service_.browseOffsets(), QList<uint>({0U, 64U, 128U}));

    const auto chosen = rows.at(70).desktopId;
    controller.selectApplication(chosen);
    QCOMPARE(controller.selectedDesktopId(), chosen);
    QCOMPARE(controller.selectedApplicationIndex(), 70);

    const auto found =
        controller.applicationModel()->applicationByDesktopId(chosen);
    QCOMPARE(found.value(QStringLiteral("desktopId")).toString(), chosen);
    QCOMPARE(found.value(QStringLiteral("name")).toString(),
             QStringLiteral("Application 70"));
    QCOMPARE(found.value(QStringLiteral("hasActions")).toBool(), true);
    const QSet<QString> allowedKeys{
        QStringLiteral("desktopId"),   QStringLiteral("name"),
        QStringLiteral("genericName"), QStringLiteral("comment"),
        QStringLiteral("iconSource"),  QStringLiteral("hasActions"),
        QStringLiteral("matchClass"),  QStringLiteral("matchField"),
    };
    QCOMPARE(keySet(found), allowedKeys);
    auto preview = controller.applicationModel()->get(70);
    QCOMPARE(preview.take(QStringLiteral("iconName")).toString(), rows.at(70).iconName);
    QCOMPARE(preview, found);
    QVERIFY(!found.contains(QStringLiteral("exec")));
    QVERIFY(!found.contains(QStringLiteral("path")));
    QVERIFY(!found.contains(QStringLiteral("activationToken")));
    QVERIFY(controller.applicationModel()
                ->applicationByDesktopId(QStringLiteral("missing.desktop"))
                .isEmpty());

    std::rotate(rows.begin(), rows.begin() + 65, rows.end());
    service_.setApplications(rows);
    service_.setState(QStringLiteral("ready"), 2, QStringLiteral("none"));
    QTRY_COMPARE_WITH_TIMEOUT(controller.catalogGeneration(), 2ULL, 3000);
    QTRY_VERIFY_WITH_TIMEOUT(controller.catalogUsable(), 3000);
    QCOMPARE(controller.selectedDesktopId(), chosen);
    QCOMPARE(controller.selectedApplicationIndex(), 5);
  }

  void pagesTenThousandApplicationsWithinTheOffsetContract() {
    constexpr int applicationCount = 10000;
    ApplicationRows rows;
    rows.reserve(applicationCount);
    for (int index = 0; index < applicationCount; ++index)
      rows.append(application(index));
    service_.setApplications(rows);
    QVERIFY(service_.start());

    HyprShelld::LauncherController controller(clientBus_, nullptr);
    QTRY_COMPARE_WITH_TIMEOUT(controller.applicationModel()->count(),
                              applicationCount, 15000);
    QVERIFY(controller.catalogUsable());

    const auto offsets = service_.browseOffsets();
    QCOMPARE(offsets.size(), 157);
    QCOMPARE(offsets.constFirst(), 0U);
    QCOMPARE(offsets.constLast(), 9984U);
    for (const auto offset : offsets)
      QVERIFY(offset <= 65535U);

    const auto lastDesktopId = rows.constLast().desktopId;
    const auto lastApplication =
        controller.applicationModel()->applicationByDesktopId(lastDesktopId);
    QCOMPARE(lastApplication.value(QStringLiteral("desktopId")).toString(),
             lastDesktopId);
    QCOMPARE(lastApplication.value(QStringLiteral("name")).toString(),
             QStringLiteral("Application 9999"));
    controller.selectApplication(lastDesktopId);
    QCOMPARE(controller.selectedApplicationIndex(), applicationCount - 1);
  }

  void newTextSelectsFirstMatchWhileOtherChangesKeepIdentity() {
    service_.setApplications({application(1), application(2), application(3)});
    QVERIFY(service_.start());
    HyprShelld::LauncherController controller(clientBus_, nullptr);
    QTRY_VERIFY(controller.catalogUsable());

    controller.selectApplication(application(3).desktopId);
    controller.requestFilter("App");
    QTRY_VERIFY(!controller.queryPending());
    QCOMPARE(controller.selectedDesktopId(), application(1).desktopId);
    QCOMPARE(controller.selectedApplicationIndex(), 0);

    controller.selectApplication(application(2).desktopId);
    service_.setApplications({application(3), application(1), application(2)});
    service_.setState("ready", 2, "none");
    QTRY_COMPARE(controller.catalogGeneration(), 2ULL);
    QTRY_VERIFY(!controller.queryPending());
    QCOMPARE(controller.selectedDesktopId(), application(2).desktopId);
    QCOMPARE(controller.selectedApplicationIndex(), 2);
    controller.requestFilter("");
    QTRY_VERIFY(!controller.queryPending());
    QCOMPARE(controller.selectedDesktopId(), application(2).desktopId);

    controller.selectCategory("utilities");
    QTRY_VERIFY(!controller.queryPending());
    QCOMPARE(controller.selectedDesktopId(), application(2).desktopId);
    service_.setApplications({application(3), application(1)});
    controller.selectCategory("development");
    QTRY_VERIFY(!controller.queryPending());
    QCOMPARE(controller.selectedDesktopId(), application(3).desktopId);
    QCOMPARE(controller.selectedApplicationIndex(), 0);
  }

  void successfulRetrySelectsFirstMatch() {
    service_.setApplications({application(1), application(2), application(3)});
    QVERIFY(service_.start());
    HyprShelld::LauncherController controller(clientBus_, nullptr);
    QTRY_VERIFY(controller.catalogUsable());
    controller.selectApplication(application(3).desktopId);
    service_.setRowFault(FakeSearch::RowFault::Malformed);
    controller.requestFilter("Application");
    QTRY_VERIFY(!controller.queryErrorText().isEmpty());
    service_.setRowFault(FakeSearch::RowFault::None);
    controller.requestFilter("Application");
    QTRY_VERIFY(!controller.queryPending());
    QVERIFY(controller.queryErrorText().isEmpty());
    QCOMPARE(controller.selectedDesktopId(), application(1).desktopId);
  }

  void reopeningDropsFilteredRowsButKeepsCompleteCategory() {
    service_.setApplications({application(1), application(2), application(3)});
    QVERIFY(service_.start());
    HyprShelld::LauncherController controller(clientBus_, nullptr);
    QTRY_VERIFY(controller.catalogUsable());
    controller.selectCategory("utilities");
    QTRY_COMPARE(service_.browseOffsets().size(), 2);
    QTRY_VERIFY(!controller.queryPending());
    controller.requestFilter("Application 2");
    QTRY_COMPARE(controller.applicationModel()->count(), 1);
    controller.endSession();
    QCOMPARE(controller.filterText(), QString());
    QVERIFY(!controller.queryPending());
    QCOMPARE(controller.applicationModel()->count(), 0);
    QCOMPARE(controller.selectedDesktopId(), QString());

    service_.holdBrowse();
    controller.beginSession();
    QCOMPARE(controller.selectedCategoryId(), "utilities");
    QVERIFY(controller.queryPending());
    controller.activate(application(2).desktopId, {}, {});
    QTRY_COMPARE(service_.browseOffsets().size(), 3);
    QVERIFY(service_.activationDesktopId().isEmpty());
    QCOMPARE(service_.queryRequests().size(), 1);
    QVERIFY(service_.releaseBrowse());
    QTRY_COMPARE(controller.applicationModel()->count(), 3);
    QVERIFY(!controller.queryPending());

    QSignalSpy pending(&controller,
                       &HyprShelld::LauncherController::queryPendingChanged);
    controller.endSession();
    service_.holdBrowse();
    controller.beginSession();
    QCOMPARE(controller.applicationModel()->count(), 3);
    controller.activate(application(1).desktopId, {}, {});
    QTRY_COMPARE(service_.activationDesktopId(), application(1).desktopId);
    QCOMPARE(pending.count(), 0);
    QVERIFY(service_.releaseBrowse());
  }

  void closingWhileClearingFilterDoesNotCertifyStaleRows() {
    service_.setApplications({application(1), application(2)});
    QVERIFY(service_.start());
    HyprShelld::LauncherController controller(clientBus_, nullptr);
    QTRY_VERIFY(controller.catalogUsable());
    controller.requestFilter("Application 2");
    QTRY_COMPARE(controller.applicationModel()->count(), 1);
    service_.holdBrowse();
    controller.requestFilter("");
    QTRY_COMPARE(service_.browseOffsets().size(), 2);
    controller.endSession();
    const auto staleCatalog = [&] {
      return controller.catalogUsable() && !controller.queryPending() &&
             controller.filterText().isEmpty() &&
             controller.applicationModel()->count() != 2;
    };
    QVERIFY(!staleCatalog());
    QVERIFY(service_.releaseBrowse());
    controller.beginSession();
    QVERIFY(!staleCatalog());
    QTRY_COMPARE(controller.applicationModel()->count(), 2);
    QTRY_VERIFY(!controller.queryPending());
  }

  void unusableCatalogReleasesPendingFilter() {
    service_.setApplications({application(1), application(2)});
    QVERIFY(service_.start());
    HyprShelld::LauncherController controller(clientBus_, nullptr);
    QTRY_VERIFY(controller.catalogUsable());
    service_.setHoldQueries(true, true);
    controller.requestFilter("Application 2");
    QTRY_COMPARE(service_.heldQueryCount(), 1);
    QVERIFY(controller.queryPending());
    service_.setState("unavailable", 0, "source-unavailable");
    QTRY_COMPARE(controller.catalogStatus(), "unavailable");
    QVERIFY(!controller.queryPending());
  }

  void closedFilterCannotReturnWithAnotherServiceOwner() {
    service_.setApplications({application(1), application(2)});
    QVERIFY(service_.start());
    HyprShelld::LauncherController controller(clientBus_, nullptr);
    QTRY_VERIFY(controller.catalogUsable());
    controller.requestFilter("Application 2");
    QTRY_COMPARE(controller.applicationModel()->count(), 1);
    service_.stop();
    QTRY_COMPARE(controller.catalogStatus(), "unavailable");
    controller.endSession();
    controller.beginSession();
    QVERIFY(!controller.queryPending());
    QCOMPARE(controller.filterText(), QString());
    replacement_.setApplications({application(1), application(2)});
    QVERIFY(replacement_.start());
    QTRY_COMPARE(controller.applicationModel()->count(), 2);
    QVERIFY(replacement_.queryRequests().isEmpty());
  }

  void settingsNeverSeeFilteredRowsAsComplete() {
    service_.setApplications({application(1), application(2)});
    QVERIFY(service_.start());
    HyprShelld::LauncherController controller(clientBus_, nullptr);
    QTRY_VERIFY(controller.catalogUsable());
    controller.requestFilter("Application 2");
    QTRY_COMPARE(controller.applicationModel()->count(), 1);

    // Launcher Settings and Dock share this catalog completeness decision.
    bool incomplete = false;
    const auto observe = [&] {
      if ((controller.catalogStatus() == "ready" ||
           controller.catalogStatus() == "degraded") &&
          controller.filterText().isEmpty() && !controller.queryPending() &&
          controller.applicationModel()->count() != 2)
        incomplete = true;
    };
    connect(&controller, &HyprShelld::LauncherController::filterTextChanged,
            this, observe);
    connect(&controller, &HyprShelld::LauncherController::queryPendingChanged,
            this, observe);
    connect(&controller, &HyprShelld::LauncherController::catalogStateChanged,
            this, observe);
    controller.endSession();
    observe();
    service_.holdBrowse();
    controller.requestFilter("");
    controller.beginSession();
    QTRY_COMPARE(service_.browseOffsets().size(), 2);
    observe();
    QVERIFY(!incomplete);
    QVERIFY(service_.releaseBrowse());
    QTRY_COMPARE(controller.applicationModel()->count(), 2);
    QVERIFY(!controller.queryPending());
    QVERIFY(!incomplete);
  }

  void canceledClearNeverPublishesPreviousRows() {
    service_.setApplications({application(1), application(2)});
    QVERIFY(service_.start());
    HyprShelld::LauncherController controller(clientBus_, nullptr);
    QTRY_VERIFY(controller.catalogUsable());
    controller.requestFilter("Application 2");
    QTRY_COMPARE(controller.applicationModel()->count(), 1);
    service_.holdBrowse();
    controller.requestFilter("");
    QTRY_COMPARE(service_.browseOffsets().size(), 2);
    controller.cancelPendingQuery();
    QVERIFY(!controller.queryPending());
    QVERIFY(!controller.catalogUsable());
    QCOMPARE(controller.applicationModel()->count(), 0);
    QVERIFY(service_.releaseBrowse());
    controller.requestFilter("");
    QTRY_COMPARE(controller.applicationModel()->count(), 2);
    QCOMPARE(service_.browseOffsets().size(), 3);
    QVERIFY(controller.catalogUsable());
    QVERIFY(!controller.queryPending());
  }

  void activationWaitsForMatchingFilterAndCategory() {
    service_.setApplications({application(1), application(2), application(3)});
    QVERIFY(service_.start());
    HyprShelld::LauncherController controller(clientBus_, nullptr);
    QTRY_VERIFY(controller.catalogUsable());
    controller.requestFilter("Application 3");
    controller.activate(controller.selectedDesktopId(), {}, {});
    QVERIFY(controller.queryPending());
    QVERIFY(controller.activationPendingDesktopId().isEmpty());
    QTRY_COMPARE(controller.selectedDesktopId(), application(3).desktopId);
    QVERIFY(!controller.queryPending());
    QVERIFY(service_.activationDesktopId().isEmpty());

    service_.holdBrowse();
    controller.requestFilter("");
    QVERIFY(controller.queryPending());
    controller.activate(controller.selectedDesktopId(), {}, {});
    QTRY_COMPARE(service_.browseOffsets().size(), 2);
    QVERIFY(controller.queryPending());
    QVERIFY(service_.activationDesktopId().isEmpty());
    QVERIFY(service_.releaseBrowse());
    QTRY_COMPARE(controller.applicationModel()->count(), 3);
    QVERIFY(!controller.queryPending());

    service_.setApplications({application(2)});
    service_.holdBrowse();
    controller.selectCategory("office");
    controller.activate(controller.selectedDesktopId(), {}, {});
    QVERIFY(controller.queryPending());
    QTRY_COMPARE(service_.browseOffsets().size(), 3);
    QVERIFY(service_.activationDesktopId().isEmpty());
    QVERIFY(service_.releaseBrowse());
    QTRY_VERIFY(!controller.queryPending());
    QCOMPARE(controller.selectedDesktopId(), application(2).desktopId);
    controller.activate(controller.selectedDesktopId(), {}, {});
    QTRY_COMPARE(service_.activationDesktopId(), application(2).desktopId);
  }

  void canceledSourceResumesSameText() {
    service_.setApplications({application(1), application(2), application(3)});
    QVERIFY(service_.start());
    HyprShelld::LauncherController controller(clientBus_, nullptr);
    QTRY_VERIFY(controller.catalogUsable());
    controller.requestFilter("Application 3");
    controller.cancelPendingQuery();
    QVERIFY(!controller.queryPending());
    controller.requestFilter("Application 3");
    QVERIFY(controller.queryPending());
    QTRY_COMPARE(controller.selectedDesktopId(), application(3).desktopId);
    QVERIFY(!controller.queryPending());

    service_.setHoldQueries(true, true);
    controller.requestFilter("Application 2");
    QTRY_COMPARE(service_.heldQueryCount(), 1);
    controller.cancelPendingQuery();
    QVERIFY(!controller.queryPending());
    const auto oldRequest = service_.queryRequests().last();
    controller.requestFilter("Application 2");
    QVERIFY(service_.completeHeldQuery(oldRequest, {}, 1));
    QTRY_COMPARE(service_.queryRequests().size(), 3);
    QVERIFY(controller.queryPending());
    const auto current = service_.queryRequests().last();
    QVERIFY(service_.completeHeldQuery(
        current, {queryRow(application(2), "exact-name")}, 1));
    QTRY_VERIFY(!controller.queryPending());
    QCOMPARE(controller.selectedDesktopId(), application(2).desktopId);
  }

  void oldRowsStayInertAfterErrorsAndLateReplies() {
    service_.setApplications({application(1), application(2)});
    QVERIFY(service_.start());
    HyprShelld::LauncherController controller(clientBus_, nullptr);
    QTRY_VERIFY(controller.catalogUsable());
    service_.setRowFault(FakeSearch::RowFault::Malformed);
    controller.requestFilter("Application 2");
    QTRY_VERIFY(!controller.queryErrorText().isEmpty());
    QVERIFY(!controller.queryPending());
    controller.activate(application(1).desktopId, {}, {});
    QVERIFY(controller.activationPendingDesktopId().isEmpty());
    service_.setRowFault(FakeSearch::RowFault::None);
    controller.requestFilter("Application 2");
    QTRY_COMPARE(controller.applicationModel()->count(), 1);

    service_.setHoldQueries(true, true);
    controller.requestFilter("Application 1");
    QTRY_COMPARE(service_.heldQueryCount(), 1);
    service_.holdBrowse();
    controller.requestFilter("");
    QTRY_COMPARE(service_.browseOffsets().size(), 2);
    QVERIFY(service_.completeHeldQuery(service_.queryRequests().last(), {}, 1));
    // A subsequent signal on the same connection follows the late reply.
    service_.setState("degraded", 1, "monitor-unavailable");
    QTRY_COMPARE(controller.catalogStatus(), "degraded");
    QVERIFY(controller.queryPending());
    controller.activate(application(2).desktopId, {}, {});
    QVERIFY(service_.activationDesktopId().isEmpty());
    QVERIFY(service_.releaseBrowse());
    QTRY_VERIFY(!controller.queryPending());
    QCOMPARE(controller.applicationModel()->count(), 2);
  }

  void failedBrowseNeverPublishesAFilteredCatalog() {
    service_.setApplications({application(1), application(2)});
    QVERIFY(service_.start());
    HyprShelld::LauncherController controller(clientBus_, nullptr);
    QTRY_VERIFY(controller.catalogUsable());
    controller.requestFilter("Application 2");
    QTRY_COMPARE(controller.applicationModel()->count(), 1);
    service_.setRowFault(FakeSearch::RowFault::Malformed);
    controller.requestFilter("");
    QTRY_COMPARE(service_.browseOffsets().size(), 2);
    QTRY_VERIFY(!controller.queryPending());
    controller.activate(application(2).desktopId, {}, {});
    QVERIFY(controller.activationPendingDesktopId().isEmpty());
    QVERIFY(!controller.catalogUsable());
    QCOMPARE(controller.applicationModel()->count(), 0);
    service_.setRowFault(FakeSearch::RowFault::None);
    controller.refreshCatalog();
    QTRY_VERIFY(controller.catalogUsable());
    QCOMPARE(controller.applicationModel()->count(), 2);

    controller.requestFilter("Application 1");
    QTRY_COMPARE(controller.applicationModel()->count(), 1);
    service_.setRowFault(FakeSearch::RowFault::Malformed);
    service_.setState("ready", 2, "none");
    QTRY_VERIFY(!controller.queryErrorText().isEmpty());
    QVERIFY(!controller.queryPending());
    QVERIFY(controller.catalogStatus() != "initializing");
    controller.activate(application(1).desktopId, {}, {});
    QVERIFY(controller.activationPendingDesktopId().isEmpty());
  }

  void pendingEndsOnInvalidTextReversionAndServiceLoss() {
    service_.setApplications({application(1), application(2)});
    QVERIFY(service_.start());
    HyprShelld::LauncherController controller(clientBus_, nullptr);
    QTRY_VERIFY(controller.catalogUsable());
    controller.requestFilter("Application 2");
    controller.requestFilter("");
    QTRY_VERIFY(!controller.queryPending());
    QCOMPARE(controller.applicationModel()->count(), 2);
    controller.requestFilter(QString(257, 'a'));
    QTRY_VERIFY(!controller.queryErrorText().isEmpty());
    QVERIFY(!controller.queryPending());
    controller.activate(application(1).desktopId, {}, {});
    QVERIFY(controller.activationPendingDesktopId().isEmpty());
    controller.requestFilter("Nothing matches");
    QTRY_COMPARE(service_.queryRequests().size(), 1);
    QTRY_VERIFY(!controller.queryPending());
    QCOMPARE(controller.applicationModel()->count(), 0);
    controller.requestFilter("Application 1");
    QVERIFY(controller.queryPending());
    service_.stop();
    QTRY_COMPARE(controller.catalogStatus(), "unavailable");
    QVERIFY(!controller.queryPending());
  }

  void cancellationStormPublishesOnlyLatestReply() {
    ApplicationRows rows{
        application(1),
        application(2),
        application(3),
        application(4),
    };
    rows[0].name = QStringLiteral("Alpha");
    rows[1].name = QStringLiteral("Beta");
    rows[2].name = QStringLiteral("Gamma");
    rows[3].name = QStringLiteral("Omega");
    service_.setApplications(rows);
    service_.setHoldQueries(true);
    QVERIFY(service_.start());

    HyprShelld::LauncherController controller(clientBus_, nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(controller.catalogUsable(), 3000);

    controller.requestFilter(QStringLiteral("Alpha"));
    QTRY_COMPARE_WITH_TIMEOUT(service_.heldQueryCount(), 1, 3000);
    for (int index = 0; index < 12; ++index) {
      controller.requestFilter(QStringLiteral("intermediate-%1").arg(index));
    }
    controller.requestFilter(QStringLiteral("Omega"));

    QTRY_VERIFY_WITH_TIMEOUT(!service_.canceledRequests().isEmpty(), 3000);
    QTRY_COMPARE_WITH_TIMEOUT(service_.heldQueryCount(), 1, 3000);
    QTRY_COMPARE_WITH_TIMEOUT(service_.queryRequests().size(), 2, 3000);
    QCOMPARE(service_.maximumHeldQueries(), 1);

    const auto requestId = service_.queryRequests().constLast();
    QVERIFY(requestId.size() <= 128);
    QVERIFY(QRegularExpression(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9._:-]*$"))
                .match(requestId)
                .hasMatch());
    QVERIFY(service_.completeHeldQuery(
        requestId, {queryRow(rows.constLast(), QStringLiteral("exact-name"))},
        1));
    QTRY_VERIFY_WITH_TIMEOUT(!controller.queryPending(), 3000);
    QCOMPARE(controller.applicationModel()->count(), 1);
    QCOMPARE(controller.applicationModel()->desktopIdAt(0),
             rows.constLast().desktopId);
    QCOMPARE(controller.filterText(), QStringLiteral("Omega"));
  }

  void generationChangeRejectsLateQueryAndUsesFreshGeneration() {
    auto oldRow = application(1);
    oldRow.name = QStringLiteral("Editor old");
    service_.setApplications({oldRow});
    service_.setHoldQueries(true, true);
    QVERIFY(service_.start());

    HyprShelld::LauncherController controller(clientBus_, nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(controller.catalogUsable(), 3000);
    controller.requestFilter(QStringLiteral("Editor"));
    QTRY_COMPARE_WITH_TIMEOUT(service_.heldQueryCount(), 1, 3000);
    const auto oldRequest = service_.queryRequests().constLast();

    auto freshRow = application(2);
    freshRow.name = QStringLiteral("Editor fresh");
    service_.setApplications({freshRow});
    service_.setState(QStringLiteral("ready"), 2, QStringLiteral("none"));
    QTRY_VERIFY_WITH_TIMEOUT(service_.canceledRequests().contains(oldRequest),
                             3000);

    QVERIFY(service_.completeHeldQuery(
        oldRequest, {queryRow(oldRow, QStringLiteral("name-prefix"))}, 1));
    QTRY_COMPARE_WITH_TIMEOUT(service_.queryRequests().size(), 2, 3000);
    const auto freshRequest = service_.queryRequests().constLast();
    QVERIFY(freshRequest != oldRequest);
    QVERIFY(service_.completeHeldQuery(
        freshRequest, {queryRow(freshRow, QStringLiteral("name-prefix"))}, 2));
    QTRY_VERIFY_WITH_TIMEOUT(controller.catalogUsable(), 3000);
    QTRY_VERIFY_WITH_TIMEOUT(!controller.queryPending(), 3000);
    QCOMPARE(controller.catalogGeneration(), 2ULL);
    QCOMPARE(controller.applicationModel()->count(), 1);
    QCOMPARE(controller.applicationModel()->desktopIdAt(0), freshRow.desktopId);
  }

  void retainsDegradedProjectionAndResetsAcrossOwnerReplacement() {
    const auto retained = application(7);
    service_.setApplications({retained});
    QVERIFY(service_.start());
    HyprShelld::LauncherController controller(clientBus_, nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(controller.catalogUsable(), 3000);

    service_.setState(QStringLiteral("degraded"), 1,
                      QStringLiteral("monitor-unavailable"));
    QTRY_COMPARE_WITH_TIMEOUT(controller.catalogStatus(),
                              QStringLiteral("degraded"), 3000);
    QCOMPARE(controller.catalogErrorCode(),
             QStringLiteral("monitor-unavailable"));
    QCOMPARE(controller.applicationModel()->count(), 1);
    QCOMPARE(controller.selectedDesktopId(), retained.desktopId);

    service_.stop();
    QTRY_COMPARE_WITH_TIMEOUT(controller.catalogStatus(),
                              QStringLiteral("unavailable"), 3000);
    QCOMPARE(controller.applicationModel()->count(), 0);
    QCOMPARE(controller.selectedDesktopId(), QString());
    QCOMPARE(controller.selectedApplicationIndex(), -1);

    const auto replacementRow = application(42);
    replacement_.setApplications({replacementRow});
    replacement_.setState(QStringLiteral("ready"), 9, QStringLiteral("none"),
                          false);
    QVERIFY(replacement_.start());
    QTRY_VERIFY_WITH_TIMEOUT(controller.catalogUsable(), 3000);
    QCOMPARE(controller.catalogGeneration(), 9ULL);
    QCOMPARE(controller.applicationModel()->count(), 1);
    QCOMPARE(controller.selectedDesktopId(), replacementRow.desktopId);
  }

  void rejectsMalformedDuplicateOversizedAndBrokenPagingRows() {
    ApplicationRows rows;
    for (int index = 0; index < 70; ++index)
      rows.append(application(index));

    const QList<FakeSearch::RowFault> faults{
        FakeSearch::RowFault::Duplicate,
        FakeSearch::RowFault::Malformed,
        FakeSearch::RowFault::Oversized,
        FakeSearch::RowFault::BadGeneration,
        FakeSearch::RowFault::StuckPage,
        FakeSearch::RowFault::OutOfContractNextOffset,
    };
    for (const auto fault : faults) {
      service_.reset();
      service_.setApplications(rows);
      service_.setRowFault(fault);
      QVERIFY(service_.start());
      HyprShelld::LauncherController controller(clientBus_, nullptr);
      QTRY_COMPARE_WITH_TIMEOUT(controller.catalogStatus(),
                                QStringLiteral("unavailable"), 3000);
      QCOMPARE(controller.catalogErrorCode(),
               QStringLiteral("invalid-catalog"));
      QCOMPARE(controller.catalogUsable(), false);
      QCOMPARE(controller.applicationModel()->count(), 0);
      if (fault == FakeSearch::RowFault::OutOfContractNextOffset)
        QCOMPARE(service_.browseOffsets(), QList<uint>{0U});
      service_.stop();
    }

    service_.reset();
    service_.setApplications({application(1), application(2)});
    QVERIFY(service_.start());
    HyprShelld::LauncherController controller(clientBus_, nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(controller.catalogUsable(), 3000);
    service_.setRowFault(FakeSearch::RowFault::Malformed);
    controller.requestFilter(QStringLiteral("Application"));
    QTRY_COMPARE_WITH_TIMEOUT(service_.queryRequests().size(), 1, 3000);
    QTRY_VERIFY_WITH_TIMEOUT(!controller.queryPending(), 3000);
    QVERIFY(!controller.queryErrorText().isEmpty());
    QCOMPARE(controller.applicationModel()->count(), 2);

    controller.requestFilter(QString(257, QLatin1Char('a')));
    QTRY_VERIFY_WITH_TIMEOUT(!controller.queryErrorText().isEmpty(), 3000);
    QCOMPARE(controller.applicationModel()->count(), 0);
    QCOMPARE(service_.queryRequests().size(), 1);
  }

  void loadsActionsAndRejectsUnsafeActionReplies() {
    const auto row = application(1, true);
    service_.setApplications({row});
    service_.setActions(row.desktopId,
                        {
                            {.id = QStringLiteral("new-window"),
                             .name = QStringLiteral("New Window"),
                             .iconName = QStringLiteral("window-new")},
                            {.id = QStringLiteral("private"),
                             .name = QStringLiteral("New Private Window"),
                             .iconName = {}},
                        });
    QVERIFY(service_.start());
    HyprShelld::LauncherController controller(clientBus_, nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(controller.catalogUsable(), 3000);

    controller.requestActions(row.desktopId);
    QTRY_VERIFY_WITH_TIMEOUT(!controller.actionsPending(), 3000);
    QCOMPARE(controller.actionDesktopId(), row.desktopId);
    QCOMPARE(controller.actionErrorText(), QString());
    QCOMPARE(controller.actionModel()->count(), 2);
    QCOMPARE(keySet(controller.actionModel()->get(0)),
             QSet<QString>({QStringLiteral("actionId"), QStringLiteral("name"),
                            QStringLiteral("iconSource")}));

    service_.setActionFault(FakeSearch::RowFault::Duplicate);
    controller.requestActions(row.desktopId);
    QTRY_VERIFY_WITH_TIMEOUT(!controller.actionsPending(), 3000);
    QCOMPARE(controller.actionModel()->count(), 0);
    QVERIFY(!controller.actionErrorText().isEmpty());

    service_.setActionFault(FakeSearch::RowFault::Oversized);
    controller.requestActions(row.desktopId);
    QTRY_VERIFY_WITH_TIMEOUT(!controller.actionsPending(), 3000);
    QCOMPARE(controller.actionModel()->count(), 0);
    QVERIFY(!controller.actionErrorText().isEmpty());
  }

  void activationClosesOnlyThroughAcceptedSignalAndNeverProjectsToken() {
    const auto row = application(1, true);
    service_.setApplications({row});
    service_.setActions(row.desktopId,
                        {
                            {.id = QStringLiteral("new-window"),
                             .name = QStringLiteral("New Window"),
                             .iconName = {}},
                        });
    QVERIFY(service_.start());
    HyprShelld::LauncherController controller(clientBus_, nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(controller.catalogUsable(), 3000);
    controller.requestActions(row.desktopId);
    QTRY_COMPARE_WITH_TIMEOUT(controller.actionModel()->count(), 1, 3000);

    QSignalSpy accepted(&controller,
                        &HyprShelld::LauncherController::activationAccepted);
    QSignalSpy failed(&controller,
                      &HyprShelld::LauncherController::activationFailed);
    service_.setActivationStatus(QStringLiteral("terminal-unavailable"));
    controller.activate(row.desktopId, QStringLiteral("new-window"),
                        QStringLiteral("wayland-secret-token"));
    QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, 3000);
    QCOMPARE(accepted.count(), 0);
    QCOMPARE(controller.activationStatus(),
             QStringLiteral("terminal-unavailable"));
    QCOMPARE(controller.selectedDesktopId(), row.desktopId);
    QCOMPARE(controller.applicationModel()->count(), 1);
    QCOMPARE(service_.activationToken(),
             QStringLiteral("wayland-secret-token"));
    QVERIFY(!controller.applicationModel()->get(0).values().contains(
        QStringLiteral("wayland-secret-token")));
    QVERIFY(!controller.actionModel()->get(0).values().contains(
        QStringLiteral("wayland-secret-token")));

    service_.setActivationStatus(QStringLiteral("accepted"));
    controller.activate(row.desktopId, QStringLiteral("new-window"),
                        QStringLiteral("fresh-token"));
    QTRY_COMPARE_WITH_TIMEOUT(accepted.count(), 1, 3000);
    QCOMPARE(failed.count(), 1);
    QCOMPARE(controller.activationStatus(), QStringLiteral("accepted"));
    QCOMPARE(service_.activationDesktopId(), row.desktopId);
    QCOMPARE(service_.activationActionId(), QStringLiteral("new-window"));

    controller.activate(row.desktopId, QStringLiteral("unknown-action"),
                        QString());
    QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 2, 3000);
    QCOMPARE(accepted.count(), 1);
    QCOMPARE(controller.activationStatus(),
             QStringLiteral("action-unavailable"));
  }

  void refreshAndSessionLifecycleAreBounded() {
    service_.setApplications({application(1)});
    service_.setHoldQueries(true);
    QVERIFY(service_.start());
    HyprShelld::LauncherController controller(clientBus_, nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(controller.catalogUsable(), 3000);

    controller.refreshCatalog();
    controller.refreshCatalog();
    QTRY_VERIFY_WITH_TIMEOUT(!controller.refreshPending(), 3000);
    QCOMPARE(service_.refreshCount(), 1);

    controller.requestFilter(QStringLiteral("Application"));
    QTRY_VERIFY_WITH_TIMEOUT(controller.queryPending(), 3000);
    QTRY_COMPARE_WITH_TIMEOUT(service_.heldQueryCount(), 1, 3000);
    controller.endSession();
    QCOMPARE(controller.queryPending(), false);
    QCOMPARE(controller.actionModel()->count(), 0);
    QCOMPARE(controller.activationStatus(), QString());
    QTRY_VERIFY_WITH_TIMEOUT(!service_.canceledRequests().isEmpty(), 3000);

    controller.beginSession();
    QCOMPARE(controller.activationStatus(), QString());
  }

private:
  QDBusConnection clientBus_ = QDBusConnection::connectToBus(
      QDBusConnection::SessionBus,
      QStringLiteral("launcher-controller-client-test"));
  QDBusConnection serviceBus_ = QDBusConnection::connectToBus(
      QDBusConnection::SessionBus,
      QStringLiteral("launcher-controller-service-test"));
  QDBusConnection replacementBus_ = QDBusConnection::connectToBus(
      QDBusConnection::SessionBus,
      QStringLiteral("launcher-controller-replacement-test"));
  FakeSearch service_{serviceBus_};
  FakeSearch replacement_{replacementBus_};
};

QTEST_GUILESS_MAIN(LauncherControllerTest)

#include "launcher_controller_test.moc"
