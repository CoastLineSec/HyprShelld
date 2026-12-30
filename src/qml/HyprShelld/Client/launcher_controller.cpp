#include "launcher_controller.h"

#include "search1_interface.h"
#include "searchd/search1_dbus_types.h"

#include <QChar>
#include <QDBusError>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QSet>
#include <QTimer>

#include <algorithm>
#include <memory>
#include <mutex>
#include <optional>
#include <utility>

namespace HyprShelld {
namespace {

const QString serviceName = QStringLiteral("org.hyprshelld.Search1");
const QString objectPath = QStringLiteral("/org/hyprshelld/Search1");

constexpr int callTimeoutMs = 5000;
constexpr int queryDebounceMs = 60;
constexpr uint pageSize = 64;
constexpr uint maximumBrowseOffset = 65535;
constexpr qsizetype maximumBrowseRows =
    static_cast<qsizetype>(maximumBrowseOffset) + 1;
constexpr qsizetype maximumQueryCodeUnits = 256;
constexpr qsizetype maximumNormalizedQueryScalars = 64;
constexpr qsizetype maximumDesktopIdCodeUnits = 512;
constexpr qsizetype maximumNameCodeUnits = 512;
constexpr qsizetype maximumCommentCodeUnits = 2048;
constexpr qsizetype maximumIconNameCodeUnits = 512;
constexpr qsizetype maximumActionIdCodeUnits = 256;
constexpr qsizetype maximumActionRows = 64;
constexpr qsizetype maximumActivationTokenCodeUnits = 4096;

const QString staleCatalogError =
    QStringLiteral("org.hyprshelld.Search1.Error.StaleCatalog");
const QString requestCanceledError =
    QStringLiteral("org.hyprshelld.Search1.Error.RequestCanceled");
const QString entryUnavailableError =
    QStringLiteral("org.hyprshelld.Search1.Error.EntryUnavailable");

bool boundedDisplayText(const QStringView value,
                        const qsizetype maximumCodeUnits,
                        const bool allowEmpty) {
  if ((!allowEmpty && value.isEmpty()) || value.size() > maximumCodeUnits) {
    return false;
  }
  for (qsizetype index = 0; index < value.size(); ++index) {
    char32_t scalar = value.at(index).unicode();
    if (value.at(index).isHighSurrogate()) {
      if (index + 1 >= value.size() || !value.at(index + 1).isLowSurrogate()) {
        return false;
      }
      const auto high = value.at(index++);
      scalar = QChar::surrogateToUcs4(high, value.at(index));
    } else if (value.at(index).isLowSurrogate()) {
      return false;
    }
    const auto category = QChar::category(scalar);
    if (category == QChar::Other_Control || category == QChar::Other_Format ||
        category == QChar::Separator_Line ||
        category == QChar::Separator_Paragraph) {
      return false;
    }
  }
  return true;
}

bool boundedNonControlText(const QStringView value,
                           const qsizetype maximumCodeUnits,
                           const bool allowEmpty) {
  if ((!allowEmpty && value.isEmpty()) || value.size() > maximumCodeUnits) {
    return false;
  }
  for (qsizetype index = 0; index < value.size(); ++index) {
    if (value.at(index).isHighSurrogate()) {
      if (index + 1 >= value.size() || !value.at(index + 1).isLowSurrogate()) {
        return false;
      }
      ++index;
    } else if (value.at(index).isLowSurrogate()) {
      return false;
    }
  }
  return std::ranges::none_of(value.toString().toUcs4(), [](const uint scalar) {
    return QChar::category(static_cast<char32_t>(scalar)) ==
           QChar::Other_Control;
  });
}

bool safeIconName(const QString &value) {
  return boundedDisplayText(value, maximumIconNameCodeUnits, true) &&
         !value.contains(QLatin1Char('/')) &&
         !value.contains(QLatin1Char('\\')) &&
         !value.contains(QLatin1Char(':'));
}

QString normalizedQuery(const QString &value) {
  return value.normalized(QString::NormalizationForm_KC)
      .toCaseFolded()
      .normalized(QString::NormalizationForm_KC)
      .simplified();
}

bool validQuery(const QString &value) {
  return boundedDisplayText(value, maximumQueryCodeUnits, false) &&
         !value.trimmed().isEmpty() &&
         normalizedQuery(value).toUcs4().size() <=
             maximumNormalizedQueryScalars;
}

bool validCategory(const QStringView value) {
  return value == u"all" || value == u"favorites" || value == u"development" ||
         value == u"internet" || value == u"office" || value == u"graphics" ||
         value == u"audio-video" || value == u"games" || value == u"system" ||
         value == u"utilities" || value == u"other";
}

bool validCatalogState(const QStringView status, const qulonglong generation,
                       const QStringView errorCode) {
  const auto statusValid = status == u"initializing" || status == u"ready" ||
                           status == u"degraded" || status == u"unavailable";
  const auto errorValid =
      errorCode == u"none" || errorCode == u"source-unavailable" ||
      errorCode == u"invalid-catalog" || errorCode == u"monitor-unavailable" ||
      errorCode == u"generation-exhausted";
  if (!statusValid || !errorValid)
    return false;

  const auto usable = status == u"ready" || status == u"degraded";
  if (usable != (generation != 0))
    return false;
  if (status == u"ready" && errorCode != u"none")
    return false;
  if ((status == u"degraded" || status == u"unavailable") &&
      errorCode == u"none") {
    return false;
  }
  return status != u"initializing" || errorCode == u"none";
}

bool validApplicationRow(const Search1::ApplicationRow &row) {
  return boundedDisplayText(row.desktopId, maximumDesktopIdCodeUnits, false) &&
         boundedDisplayText(row.name, maximumNameCodeUnits, false) &&
         boundedDisplayText(row.genericName, maximumNameCodeUnits, true) &&
         boundedDisplayText(row.comment, maximumCommentCodeUnits, true) &&
         safeIconName(row.iconName);
}

bool validQueryRow(const Search1::ApplicationQueryRow &row) {
  static const QSet<QString> matchClasses{
      QStringLiteral("exact-name"),
      QStringLiteral("name-prefix"),
      QStringLiteral("name-word-prefix"),
      QStringLiteral("name-substring"),
      QStringLiteral("generic-or-keyword-prefix"),
      QStringLiteral("generic-or-keyword-substring"),
      QStringLiteral("ordered-subsequence"),
  };
  static const QSet<QString> matchFields{
      QStringLiteral("name"),
      QStringLiteral("generic-name"),
      QStringLiteral("keyword"),
  };
  const Search1::ApplicationRow application{
      .desktopId = row.desktopId,
      .name = row.name,
      .genericName = row.genericName,
      .comment = row.comment,
      .iconName = row.iconName,
      .hasActions = row.hasActions,
  };
  return validApplicationRow(application) &&
         matchClasses.contains(row.matchClass) &&
         matchFields.contains(row.matchField);
}

bool validActionRow(const Search1::ApplicationActionRow &row) {
  return boundedDisplayText(row.id, maximumActionIdCodeUnits, false) &&
         boundedDisplayText(row.name, maximumNameCodeUnits, false) &&
         safeIconName(row.iconName);
}

LauncherResultItem resultItem(const Search1::ApplicationRow &row) {
  return {
      .desktopId = row.desktopId,
      .name = row.name,
      .genericName = row.genericName,
      .comment = row.comment,
      .iconName = row.iconName,
      .hasActions = row.hasActions,
      .matchClass = {},
      .matchField = {},
  };
}

LauncherResultItem resultItem(const Search1::ApplicationQueryRow &row) {
  return {
      .desktopId = row.desktopId,
      .name = row.name,
      .genericName = row.genericName,
      .comment = row.comment,
      .iconName = row.iconName,
      .hasActions = row.hasActions,
      .matchClass = row.matchClass,
      .matchField = row.matchField,
  };
}

QString actionErrorMessage(const QDBusError &error) {
  if (error.name() == staleCatalogError) {
    return LauncherController::tr(
        "Applications changed before actions could be loaded. Try again.");
  }
  if (error.name() == entryUnavailableError) {
    return LauncherController::tr("This application is no longer available.");
  }
  return LauncherController::tr(
      "Application actions could not be loaded safely.");
}

QString queryErrorMessage(const QDBusError &error) {
  if (error.name() == staleCatalogError) {
    return LauncherController::tr(
        "Applications changed while filtering. The catalog is refreshing.");
  }
  if (error.name() == requestCanceledError)
    return {};
  return LauncherController::tr(
      "Applications could not be filtered safely. Try again.");
}

QString activationFailureStatus(const QString &status) {
  static const QSet<QString> statuses{
      QStringLiteral("catalog-unavailable"),
      QStringLiteral("stale-catalog"),
      QStringLiteral("entry-unavailable"),
      QStringLiteral("action-unavailable"),
      QStringLiteral("terminal-unavailable"),
      QStringLiteral("activation-context-unavailable"),
      QStringLiteral("launch-rejected"),
  };
  return statuses.contains(status) ? status : QStringLiteral("launch-rejected");
}

void registerLauncherTypes() {
  static std::once_flag once;
  std::call_once(once, [] {
    qDBusRegisterMetaType<Search1::ApplicationRow>();
    qDBusRegisterMetaType<Search1::ApplicationRows>();
    qDBusRegisterMetaType<Search1::ApplicationQueryRow>();
    qDBusRegisterMetaType<Search1::ApplicationQueryRows>();
    qDBusRegisterMetaType<Search1::ApplicationActionRow>();
    qDBusRegisterMetaType<Search1::ApplicationActionRows>();
  });
}

} // namespace

class LauncherControllerPrivate final {
public:
  LauncherControllerPrivate(LauncherController *controller,
                            QDBusConnection connection)
      : q(controller), connection(std::move(connection)) {
    registerLauncherTypes();

    interface = new OrgHyprshelldSearch1Interface(serviceName, objectPath,
                                                  this->connection, q);
    interface->setTimeout(callTimeoutMs);
    QObject::connect(
        interface, &OrgHyprshelldSearch1Interface::ApplicationCatalogChanged, q,
        [this](const QString &status, const qulonglong generation,
               const QString &errorCode) {
          ++stateRequestSerial;
          applyCatalogState(status, generation, errorCode);
        });

    serviceWatcher =
        new QDBusServiceWatcher(serviceName, this->connection,
                                QDBusServiceWatcher::WatchForOwnerChange, q);
    QObject::connect(
        serviceWatcher, &QDBusServiceWatcher::serviceOwnerChanged, q,
        [this](const QString &, const QString &, const QString &newOwner) {
          serviceOwnerChanged(newOwner);
        });

    queryDebounce = new QTimer(q);
    queryDebounce->setSingleShot(true);
    queryDebounce->setInterval(queryDebounceMs);
    QObject::connect(queryDebounce, &QTimer::timeout, q,
                     [this] { startCurrentProjection(); });

    refreshState();
  }

  struct QuerySpec final {
    QString text;
    QString category;
    qulonglong generation = 0;

    friend bool operator==(const QuerySpec &, const QuerySpec &) = default;
  };

  struct BrowseState final {
    quint64 ownerEpoch = 0;
    quint64 projectionSerial = 0;
    qulonglong generation = 0;
    QString category;
    uint offset = 0;
    QList<LauncherResultItem> rows;
    QSet<QString> desktopIds;
  };

  LauncherController *q = nullptr;
  QDBusConnection connection;
  OrgHyprshelldSearch1Interface *interface = nullptr;
  QDBusServiceWatcher *serviceWatcher = nullptr;
  QTimer *queryDebounce = nullptr;

  QString publicStatus = QStringLiteral("initializing");
  QString publicErrorCode = QStringLiteral("none");
  qulonglong publicGeneration = 0;

  QString serviceStatus = QStringLiteral("initializing");
  QString serviceErrorCode = QStringLiteral("none");
  qulonglong serviceGeneration = 0;
  // A usable catalog may still be showing the last result during debounce.
  QuerySpec displayed;

  QString filterText;
  QString queryErrorText;
  QString selectedCategoryId = QStringLiteral("all");
  QString selectedDesktopId;
  int selectedApplicationIndex = -1;

  QString actionDesktopId;
  QString actionErrorText;
  bool actionsPending = false;

  QString activationPendingDesktopId;
  QString activationStatus;

  quint64 ownerEpoch = 0;
  quint64 stateRequestSerial = 0;
  quint64 projectionSerial = 0;
  quint64 actionSerial = 0;
  quint64 activationSerial = 0;
  quint64 refreshSerial = 0;
  quint64 requestSequence = 0;
  bool refreshPending = false;
  bool queryPending = false;
  QString activeQueryId;
  quint64 activeQueryOwnerEpoch = 0;
  quint64 activeQueryProjectionSerial = 0;
  bool activeQueryCancelSent = false;
  std::optional<QuerySpec> queuedQuery;

  [[nodiscard]] bool serviceUsable() const {
    return (serviceStatus == QStringLiteral("ready") ||
            serviceStatus == QStringLiteral("degraded")) &&
           serviceGeneration != 0;
  }

  [[nodiscard]] QuerySpec requestedProjection() const {
    return {filterText, selectedCategoryId, serviceGeneration};
  }

  [[nodiscard]] bool showsCurrentProjection() const {
    return serviceUsable() && displayed == requestedProjection();
  }

  [[nodiscard]] bool catalogUsable() const {
    return (publicStatus == QStringLiteral("ready") ||
            publicStatus == QStringLiteral("degraded")) &&
           displayed.generation == publicGeneration && publicGeneration != 0;
  }

  [[nodiscard]] bool interactive() const {
    return catalogUsable() && !queryPending && queryErrorText.isEmpty() &&
           showsCurrentProjection();
  }

  void setPublicCatalogState(QString status, const qulonglong generation,
                             QString errorCode) {
    if (publicStatus == status && publicGeneration == generation &&
        publicErrorCode == errorCode) {
      return;
    }
    publicStatus = std::move(status);
    publicGeneration = generation;
    publicErrorCode = std::move(errorCode);
    emit q->catalogStateChanged();
  }

  void setRefreshPending(const bool pending) {
    if (refreshPending == pending)
      return;
    refreshPending = pending;
    emit q->refreshPendingChanged();
  }

  void setQueryPending(const bool pending) {
    if (queryPending == pending)
      return;
    queryPending = pending;
    emit q->queryPendingChanged();
  }

  void setQueryErrorText(QString text) {
    if (queryErrorText == text)
      return;
    queryErrorText = std::move(text);
    emit q->queryErrorTextChanged();
  }

  void setActionsPending(const bool pending) {
    if (actionsPending == pending)
      return;
    actionsPending = pending;
    emit q->actionsPendingChanged();
  }

  void setActionState(QString desktopId, QString errorText) {
    if (actionDesktopId == desktopId && actionErrorText == errorText) {
      return;
    }
    actionDesktopId = std::move(desktopId);
    actionErrorText = std::move(errorText);
    emit q->actionStateChanged();
  }

  void setActivationState(QString pendingDesktopId, QString status) {
    if (activationPendingDesktopId == pendingDesktopId &&
        activationStatus == status) {
      return;
    }
    activationPendingDesktopId = std::move(pendingDesktopId);
    activationStatus = std::move(status);
    emit q->activationStateChanged();
  }

  void setSelection(QString desktopId, const int index) {
    if (selectedDesktopId == desktopId && selectedApplicationIndex == index) {
      return;
    }
    selectedDesktopId = std::move(desktopId);
    selectedApplicationIndex = index;
    emit q->selectionChanged();
  }

  void selectAfterModelChange() {
    // Compare with the last published results, not the last keystroke.
    // A retry may be the first successful result for the new text.
    const bool newSearch = !filterText.trimmed().isEmpty() && displayed.text != filterText;
    auto index = newSearch ? -1 : q->applicationModel_.indexOfDesktopId(selectedDesktopId);
    if (index < 0 && q->applicationModel_.count() > 0)
      index = 0;
    setSelection(q->applicationModel_.desktopIdAt(index), index);
  }

  void clearProjection() {
    displayed = {};
    q->applicationModel_.clear();
    setSelection({}, -1);
  }

  void retireProjection() {
    // Settings treats an idle, empty filter on a ready catalog as complete.
    // Retire filtered rows before publishing either change.
    if (serviceUsable())
      setPublicCatalogState(QStringLiteral("initializing"), serviceGeneration,
                            serviceErrorCode);
    clearProjection();
  }

  void publishProjection(QList<LauncherResultItem> rows,
                         const qulonglong generation) {
    if (!serviceUsable() || generation != serviceGeneration)
      return;
    q->applicationModel_.replace(std::move(rows));
    selectAfterModelChange();
    displayed = requestedProjection();
    setQueryErrorText({});
    setPublicCatalogState(serviceStatus, serviceGeneration, serviceErrorCode);
    setQueryPending(false);
  }

  void failProjection(const QString &errorCode) {
    if (showsCurrentProjection()) {
      setPublicCatalogState(QStringLiteral("degraded"), serviceGeneration,
                            errorCode);
      return;
    }
    setPublicCatalogState(QStringLiteral("unavailable"), 0, errorCode);
    clearProjection();
  }

  void failBrowse(const QString &errorCode) {
    failProjection(errorCode);
    setQueryPending(false);
  }

  void failQuery(const QString &message) {
    // Keep a previous result visible but inert only within its generation.
    if (displayed.generation != serviceGeneration)
      failProjection(QStringLiteral("source-unavailable"));
    setQueryErrorText(message);
    setQueryPending(false);
  }

  void clearActions() {
    ++actionSerial;
    setActionsPending(false);
    setActionState({}, {});
    q->actionModel_.clear();
  }

  void cancelActiveQuery() {
    if (activeQueryId.isEmpty() || activeQueryCancelSent)
      return;
    activeQueryCancelSent = true;
    static_cast<void>(interface->CancelQuery(activeQueryId));
  }

  void invalidateQueries() {
    queryDebounce->stop();
    queuedQuery.reset();
    cancelActiveQuery();
    ++projectionSerial;
  }

  void serviceOwnerChanged(const QString &newOwner) {
    ++ownerEpoch;
    ++stateRequestSerial;
    ++refreshSerial;
    ++actionSerial;
    ++activationSerial;
    invalidateQueries();
    activeQueryId.clear();
    activeQueryCancelSent = false;
    setRefreshPending(false);
    setActionsPending(false);
    setActionState({}, {});
    q->actionModel_.clear();
    setActivationState({}, {});
    serviceStatus = newOwner.isEmpty() ? QStringLiteral("unavailable")
                                       : QStringLiteral("initializing");
    serviceGeneration = 0;
    serviceErrorCode = newOwner.isEmpty() ? QStringLiteral("source-unavailable")
                                          : QStringLiteral("none");
    setPublicCatalogState(serviceStatus, 0, serviceErrorCode);
    clearProjection();
    setQueryPending(false);
    if (!newOwner.isEmpty())
      refreshState();
  }

  void refreshState(const qulonglong rejectedGeneration = 0) {
    const auto expectedOwnerEpoch = ownerEpoch;
    const auto requestSerial = ++stateRequestSerial;
    auto *watcher =
        new QDBusPendingCallWatcher(interface->GetApplicationCatalogState(), q);
    QObject::connect(
        watcher, &QDBusPendingCallWatcher::finished, q,
        [this, watcher, expectedOwnerEpoch, requestSerial, rejectedGeneration] {
          const QDBusPendingReply<QString, qulonglong, QString> reply =
              *watcher;
          watcher->deleteLater();
          if (expectedOwnerEpoch != ownerEpoch ||
              requestSerial != stateRequestSerial) {
            return;
          }
          if (reply.isError()) {
            failProjection(QStringLiteral("source-unavailable"));
            return;
          }
          // A stale-catalog reply is only retryable with a newer catalog.
          if (rejectedGeneration && reply.argumentAt<1>() == rejectedGeneration)
            return;
          applyCatalogState(reply.argumentAt<0>(), reply.argumentAt<1>(),
                            reply.argumentAt<2>());
        });
  }

  void applyCatalogState(const QString &status, const qulonglong generation,
                         const QString &errorCode) {
    const auto generationChanged = generation != serviceGeneration;
    if (!validCatalogState(status, generation, errorCode)) {
      serviceStatus = QStringLiteral("unavailable");
      serviceGeneration = 0;
      serviceErrorCode = QStringLiteral("invalid-catalog");
    } else {
      serviceStatus = status;
      serviceGeneration = generation;
      serviceErrorCode = errorCode;
    }

    if (!serviceUsable()) {
      invalidateQueries();
      activeQueryId.clear();
      clearActions();
      setPublicCatalogState(serviceStatus, 0, serviceErrorCode);
      clearProjection();
      setQueryPending(false);
      return;
    }

    if (!generationChanged && displayed.generation == generation) {
      setPublicCatalogState(status, generation, errorCode);
      return;
    }

    clearActions();
    setPublicCatalogState(QStringLiteral("initializing"), generation,
                          errorCode);
    startCurrentProjection();
  }

  void startCurrentProjection() {
    queryDebounce->stop();
    if (!serviceUsable()) {
      setQueryPending(false);
      return;
    }
    clearActions();

    if (filterText.trimmed().isEmpty()) {
      queuedQuery.reset();
      cancelActiveQuery();
      setQueryPending(!showsCurrentProjection());
      setQueryErrorText({});
      startBrowse();
      return;
    }

    if (!validQuery(filterText)) {
      queuedQuery.reset();
      cancelActiveQuery();
      ++projectionSerial;
      clearProjection();
      setQueryErrorText(LauncherController::tr(
          "The application filter is too long or contains unsupported text."));
      setPublicCatalogState(serviceStatus, serviceGeneration, serviceErrorCode);
      setQueryPending(false);
      return;
    }

    const auto specification = requestedProjection();
    if (!activeQueryId.isEmpty()) {
      queuedQuery = specification;
      cancelActiveQuery();
      setQueryPending(true);
      return;
    }
    startQuery(specification);
  }

  void startBrowse() {
    const auto serial = ++projectionSerial;
    auto state = std::make_shared<BrowseState>();
    state->ownerEpoch = ownerEpoch;
    state->projectionSerial = serial;
    state->generation = serviceGeneration;
    state->category = selectedCategoryId;
    requestBrowsePage(std::move(state));
  }

  void requestBrowsePage(std::shared_ptr<BrowseState> state) {
    auto *watcher = new QDBusPendingCallWatcher(
        interface->ListApplications(state->generation, state->category,
                                    state->offset, pageSize),
        q);
    QObject::connect(
        watcher, &QDBusPendingCallWatcher::finished, q,
        [this, watcher, state = std::move(state)] {
          const QDBusPendingReply<Search1::ApplicationRows, qulonglong, uint,
                                  bool>
              reply = *watcher;
          watcher->deleteLater();

          if (state->ownerEpoch != ownerEpoch ||
              state->projectionSerial != projectionSerial ||
              state->generation != serviceGeneration ||
              state->category != selectedCategoryId ||
              !filterText.trimmed().isEmpty()) {
            return;
          }
          if (reply.isError()) {
            failBrowse(QStringLiteral("source-unavailable"));
            if (reply.error().name() == staleCatalogError)
              refreshState(state->generation);
            return;
          }

          const auto &rows = reply.argumentAt<0>();
          const auto generation = reply.argumentAt<1>();
          const auto nextOffset = reply.argumentAt<2>();
          const auto hasMore = reply.argumentAt<3>();
          if (generation != state->generation || rows.size() > pageSize ||
              nextOffset < state->offset ||
              (hasMore && nextOffset <= state->offset) ||
              state->rows.size() + rows.size() > maximumBrowseRows) {
            failBrowse(QStringLiteral("invalid-catalog"));
            return;
          }

          for (const auto &row : rows) {
            if (!validApplicationRow(row) ||
                state->desktopIds.contains(row.desktopId)) {
              failBrowse(QStringLiteral("invalid-catalog"));
              return;
            }
            state->desktopIds.insert(row.desktopId);
            state->rows.append(resultItem(row));
          }

          if (!hasMore) {
            publishProjection(std::move(state->rows), generation);
            return;
          }
          if (state->rows.size() >= maximumBrowseRows ||
              nextOffset > maximumBrowseOffset) {
            failBrowse(QStringLiteral("invalid-catalog"));
            return;
          }
          state->offset = nextOffset;
          requestBrowsePage(std::move(state));
        });
  }

  void startQuery(const QuerySpec &specification) {
    if (!serviceUsable() || specification != requestedProjection()) {
      setQueryPending(false);
      return;
    }
    setQueryErrorText({});
    setQueryPending(true);
    const auto serial = ++projectionSerial;
    const auto requestId =
        QStringLiteral("qml-%1-%2").arg(ownerEpoch).arg(++requestSequence);
    activeQueryId = requestId;
    activeQueryOwnerEpoch = ownerEpoch;
    activeQueryProjectionSerial = serial;
    activeQueryCancelSent = false;

    auto *watcher = new QDBusPendingCallWatcher(
        interface->QueryApplications(requestId, specification.generation,
                                     specification.text, specification.category,
                                     pageSize),
        q);
    QObject::connect(
        watcher, &QDBusPendingCallWatcher::finished, q,
        [this, watcher, requestId, serial, specification] {
          const QDBusPendingReply<Search1::ApplicationQueryRows, qulonglong>
              reply = *watcher;
          watcher->deleteLater();

          if (requestId != activeQueryId ||
              activeQueryOwnerEpoch != ownerEpoch ||
              activeQueryProjectionSerial != serial) {
            return;
          }
          activeQueryId.clear();
          activeQueryCancelSent = false;

          if (queuedQuery.has_value()) {
            const auto next = *queuedQuery;
            queuedQuery.reset();
            if (serviceUsable() && !filterText.trimmed().isEmpty()) {
              startQuery(next);
            } else {
              setQueryPending(false);
            }
            return;
          }

          // A late cancellation must not settle a newer debounce or browse.
          if (serial != projectionSerial ||
              specification != requestedProjection()) {
            return;
          }
          if (reply.isError()) {
            failQuery(queryErrorMessage(reply.error()));
            if (reply.error().name() == staleCatalogError)
              refreshState(specification.generation);
            return;
          }

          const auto &rows = reply.argumentAt<0>();
          const auto generation = reply.argumentAt<1>();
          QSet<QString> desktopIds;
          QList<LauncherResultItem> decoded;
          decoded.reserve(rows.size());
          if (generation != specification.generation ||
              rows.size() > pageSize) {
            failQuery(LauncherController::tr(
                "The application service returned an invalid filter result."));
            return;
          }
          for (const auto &row : rows) {
            if (!validQueryRow(row) || desktopIds.contains(row.desktopId)) {
              failQuery(LauncherController::tr(
                  "The application service returned an invalid filter result."));
              return;
            }
            desktopIds.insert(row.desktopId);
            decoded.append(resultItem(row));
          }
          publishProjection(std::move(decoded), generation);
        });
  }

  void requestActions(const QString &desktopId) {
    if (!interactive() ||
        q->applicationModel_.indexOfDesktopId(desktopId) < 0) {
      clearActions();
      return;
    }
    const auto serial = ++actionSerial;
    const auto expectedOwnerEpoch = ownerEpoch;
    const auto generation = displayed.generation;
    setActionState(desktopId, {});
    q->actionModel_.clear();
    setActionsPending(true);

    auto *watcher = new QDBusPendingCallWatcher(
        interface->ListApplicationActions(generation, desktopId), q);
    QObject::connect(
        watcher, &QDBusPendingCallWatcher::finished, q,
        [this, watcher, serial, expectedOwnerEpoch, generation, desktopId] {
          const QDBusPendingReply<Search1::ApplicationActionRows, qulonglong>
              reply = *watcher;
          watcher->deleteLater();
          if (serial != actionSerial || expectedOwnerEpoch != ownerEpoch ||
              actionDesktopId != desktopId) {
            return;
          }
          setActionsPending(false);
          if (reply.isError()) {
            setActionState(desktopId, actionErrorMessage(reply.error()));
            if (reply.error().name() == staleCatalogError)
              refreshState();
            return;
          }

          const auto &rows = reply.argumentAt<0>();
          const auto replyGeneration = reply.argumentAt<1>();
          QSet<QString> actionIds;
          QList<LauncherActionItem> decoded;
          decoded.reserve(rows.size());
          if (replyGeneration != generation ||
              generation != displayed.generation ||
              rows.size() > maximumActionRows) {
            setActionState(
                desktopId,
                LauncherController::tr(
                    "The application service returned invalid actions."));
            return;
          }
          for (const auto &row : rows) {
            if (!validActionRow(row) || actionIds.contains(row.id)) {
              setActionState(
                  desktopId,
                  LauncherController::tr(
                      "The application service returned invalid actions."));
              return;
            }
            actionIds.insert(row.id);
            decoded.append({
                .actionId = row.id,
                .name = row.name,
                .iconName = row.iconName,
            });
          }
          q->actionModel_.replace(std::move(decoded));
          setActionState(desktopId, {});
        });
  }

  void refreshCatalog() {
    if (refreshPending)
      return;
    const auto expectedOwnerEpoch = ownerEpoch;
    const auto serial = ++refreshSerial;
    setRefreshPending(true);
    auto *watcher =
        new QDBusPendingCallWatcher(interface->RefreshApplicationCatalog(), q);
    QObject::connect(
        watcher, &QDBusPendingCallWatcher::finished, q,
        [this, watcher, expectedOwnerEpoch, serial] {
          const QDBusPendingReply<QString, qulonglong, QString> reply =
              *watcher;
          watcher->deleteLater();
          if (expectedOwnerEpoch != ownerEpoch || serial != refreshSerial) {
            return;
          }
          setRefreshPending(false);
          if (reply.isError()) {
            failProjection(QStringLiteral("source-unavailable"));
            return;
          }
          applyCatalogState(reply.argumentAt<0>(), reply.argumentAt<1>(),
                            reply.argumentAt<2>());
        });
  }

  void activate(const QString &desktopId, const QString &actionId,
                const QString &activationToken) {
    if (!activationPendingDesktopId.isEmpty() || !interactive() ||
        q->applicationModel_.indexOfDesktopId(desktopId) < 0 ||
        !boundedDisplayText(desktopId, maximumDesktopIdCodeUnits, false) ||
        !boundedDisplayText(actionId, maximumActionIdCodeUnits, true) ||
        !boundedNonControlText(activationToken, maximumActivationTokenCodeUnits,
                               true)) {
      return;
    }
    if (!actionId.isEmpty() &&
        (actionDesktopId != desktopId ||
         q->actionModel_.indexOfActionId(actionId) < 0)) {
      setActivationState({}, QStringLiteral("action-unavailable"));
      emit q->activationFailed(desktopId, actionId,
                               QStringLiteral("action-unavailable"));
      return;
    }

    const auto serial = ++activationSerial;
    const auto expectedOwnerEpoch = ownerEpoch;
    const auto generation = displayed.generation;
    setActivationState(desktopId, QStringLiteral("pending"));

    auto *watcher = new QDBusPendingCallWatcher(
        interface->ActivateApplication(generation, desktopId, actionId,
                                       activationToken),
        q);
    QObject::connect(
        watcher, &QDBusPendingCallWatcher::finished, q,
        [this, watcher, serial, expectedOwnerEpoch, desktopId, actionId] {
          const QDBusPendingReply<QString> reply = *watcher;
          watcher->deleteLater();
          if (serial != activationSerial || expectedOwnerEpoch != ownerEpoch) {
            return;
          }
          if (reply.isError()) {
            setActivationState({}, QStringLiteral("launch-rejected"));
            emit q->activationFailed(desktopId, actionId,
                                     QStringLiteral("launch-rejected"));
            return;
          }
          const auto status = reply.value();
          if (status == QStringLiteral("accepted")) {
            setActivationState({}, status);
            emit q->activationAccepted(desktopId, actionId);
            return;
          }
          const auto failure = activationFailureStatus(status);
          setActivationState({}, failure);
          emit q->activationFailed(desktopId, actionId, failure);
          if (failure == QStringLiteral("stale-catalog") ||
              failure == QStringLiteral("catalog-unavailable")) {
            refreshState();
          }
        });
  }
};

LauncherController::LauncherController(QObject *parent)
    : LauncherController(QDBusConnection::sessionBus(), parent) {}

LauncherController::LauncherController(QDBusConnection connection,
                                       QObject *parent)
    : QObject(parent), categoryModel_(this), applicationModel_(this),
      actionModel_(this), impl_(std::make_unique<LauncherControllerPrivate>(
                              this, std::move(connection))) {}

LauncherController::~LauncherController() = default;

LauncherCategoryModel *LauncherController::categoryModel() {
  return &categoryModel_;
}

LauncherResultModel *LauncherController::applicationModel() {
  return &applicationModel_;
}

LauncherActionModel *LauncherController::actionModel() { return &actionModel_; }

QString LauncherController::catalogStatus() const {
  return impl_->publicStatus;
}

qulonglong LauncherController::catalogGeneration() const {
  return impl_->publicGeneration;
}

QString LauncherController::catalogErrorCode() const {
  return impl_->publicErrorCode == QStringLiteral("none")
             ? QString()
             : impl_->publicErrorCode;
}

bool LauncherController::catalogUsable() const {
  return impl_->catalogUsable();
}

bool LauncherController::refreshPending() const {
  return impl_->refreshPending;
}

QString LauncherController::filterText() const { return impl_->filterText; }

QString LauncherController::queryErrorText() const {
  return impl_->queryErrorText;
}

QString LauncherController::selectedCategoryId() const {
  return impl_->selectedCategoryId;
}

QString LauncherController::selectedDesktopId() const {
  return impl_->selectedDesktopId;
}

int LauncherController::selectedApplicationIndex() const {
  return impl_->selectedApplicationIndex;
}

bool LauncherController::queryPending() const { return impl_->queryPending; }

bool LauncherController::actionsPending() const {
  return impl_->actionsPending;
}

QString LauncherController::actionDesktopId() const {
  return impl_->actionDesktopId;
}

QString LauncherController::actionErrorText() const {
  return impl_->actionErrorText;
}

QString LauncherController::activationPendingDesktopId() const {
  return impl_->activationPendingDesktopId;
}

QString LauncherController::activationStatus() const {
  return impl_->activationStatus;
}

void LauncherController::beginSession() {
  impl_->setActivationState({}, {});
  impl_->clearActions();
  if (impl_->serviceUsable())
    impl_->startCurrentProjection();
  else
    impl_->refreshState();
}

void LauncherController::endSession() {
  impl_->invalidateQueries();
  if (!impl_->filterText.isEmpty() || !impl_->showsCurrentProjection() ||
      impl_->queryPending) {
    impl_->retireProjection();
    if (!impl_->filterText.isEmpty()) {
      impl_->filterText.clear();
      emit filterTextChanged();
    }
  }
  impl_->setQueryErrorText({});
  impl_->setQueryPending(false);
  impl_->clearActions();
  ++impl_->activationSerial;
  impl_->setActivationState({}, {});
}

void LauncherController::requestFilter(const QString &text) {
  const bool changed = impl_->filterText != text;
  if (!changed && (impl_->queryPending || impl_->interactive()))
    return;

  impl_->invalidateQueries();
  impl_->filterText = text;
  impl_->setQueryPending(impl_->serviceUsable() &&
                         !impl_->showsCurrentProjection());
  impl_->setQueryErrorText({});
  impl_->clearActions();
  if (changed)
    emit filterTextChanged();
  if (impl_->queryPending)
    impl_->queryDebounce->start();
}

void LauncherController::selectCategory(const QString &categoryId) {
  if (!validCategory(categoryId) || impl_->selectedCategoryId == categoryId) {
    return;
  }
  impl_->invalidateQueries();
  impl_->selectedCategoryId = categoryId;
  impl_->setQueryPending(impl_->serviceUsable() &&
                         !impl_->showsCurrentProjection());
  emit selectedCategoryIdChanged();
  impl_->clearActions();
  impl_->startCurrentProjection();
}

void LauncherController::selectApplication(const QString &desktopId) {
  if (!impl_->interactive())
    return;
  const auto index = applicationModel_.indexOfDesktopId(desktopId);
  if (index < 0)
    return;
  if (impl_->selectedDesktopId != desktopId)
    impl_->clearActions();
  impl_->setSelection(desktopId, index);
}

void LauncherController::cancelPendingQuery() {
  impl_->invalidateQueries();
  if (impl_->queryPending && impl_->filterText.trimmed().isEmpty())
    impl_->retireProjection();
  impl_->setQueryPending(false);
}

void LauncherController::requestActions(const QString &desktopId) {
  impl_->requestActions(desktopId);
}

void LauncherController::clearActions() { impl_->clearActions(); }

void LauncherController::refreshCatalog() { impl_->refreshCatalog(); }

void LauncherController::activate(const QString &desktopId,
                                  const QString &actionId,
                                  const QString &activationToken) {
  impl_->activate(desktopId, actionId, activationToken);
}

} // namespace HyprShelld
