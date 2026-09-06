#include "searchd/gio_application_monitor.h"

#include <QtTest>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <expected>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

using namespace HyprShelld::Searchd;
using namespace std::chrono_literals;

namespace {

[[nodiscard]] ApplicationRecord application(QString name) {
  return ApplicationRecord(ApplicationRecordData{
      .desktopId = QStringLiteral("org.example.Application.desktop"),
      .name = std::move(name),
      .genericName = {},
      .comment = {},
      .keywords = {},
      .iconName = {},
      .freedesktopCategories = {},
      .actions = {},
      .terminal = false,
      .dbusActivatable = false,
  });
}

class ScriptedLoader final : public GioApplicationCatalogLoader {
public:
  struct Reply final {
    bool unavailable = false;
    QString name = QStringLiteral("Application");
  };

  explicit ScriptedLoader(std::vector<Reply> replies)
      : replies_(std::move(replies)) {}

  [[nodiscard]] std::expected<QVector<GioApplicationEntry>,
                              GioApplicationCatalogLoadError>
  load() override {
    Reply reply;
    {
      std::unique_lock lock(mutex_);
      ++calls_;
      callThreads_.push_back(std::this_thread::get_id());
      const auto replyIndex =
          std::min(static_cast<std::size_t>(calls_ - 1),
                   replies_.empty() ? std::size_t{0} : replies_.size() - 1);
      if (!replies_.empty())
        reply = replies_.at(replyIndex);
      changed_.notify_all();
      changed_.wait(lock, [this] {
        return blockedCall_ != calls_ || blockedCallReleased_;
      });
    }

    if (reply.unavailable) {
      return std::unexpected(GioApplicationCatalogLoadError::SourceUnavailable);
    }
    return QVector<GioApplicationEntry>{
        GioApplicationEntry(application(std::move(reply.name)))};
  }

  void blockCall(const int call) {
    const std::lock_guard lock(mutex_);
    blockedCall_ = call;
    blockedCallReleased_ = false;
  }

  void releaseBlockedCall() {
    const std::lock_guard lock(mutex_);
    blockedCallReleased_ = true;
    changed_.notify_all();
  }

  [[nodiscard]] bool
  waitForCalls(const int count, const std::chrono::milliseconds timeout = 2s) {
    std::unique_lock lock(mutex_);
    return changed_.wait_for(lock, timeout,
                             [this, count] { return calls_ >= count; });
  }

  [[nodiscard]] int calls() const {
    const std::lock_guard lock(mutex_);
    return calls_;
  }

  [[nodiscard]] std::thread::id callThread(const int call) const {
    const std::lock_guard lock(mutex_);
    return callThreads_.at(static_cast<std::size_t>(call - 1));
  }

private:
  std::vector<Reply> replies_;
  mutable std::mutex mutex_;
  std::condition_variable changed_;
  int calls_ = 0;
  std::vector<std::thread::id> callThreads_;
  int blockedCall_ = 0;
  bool blockedCallReleased_ = false;
};

struct FakeMonitorState final {
  explicit FakeMonitorState(const bool startsSuccessfully = true)
      : startsSuccessfully(startsSuccessfully) {}

  void emitBurst(const int count) {
    GioApplicationChangeMonitor::ChangedCallback callback;
    {
      const std::lock_guard lock(mutex);
      callback = changed;
    }
    for (auto index = 0; index < count; ++index) {
      if (callback)
        callback();
    }
  }

  [[nodiscard]] int startCount() const {
    const std::lock_guard lock(mutex);
    return starts;
  }

  [[nodiscard]] int stopCount() const {
    const std::lock_guard lock(mutex);
    return stops;
  }

  [[nodiscard]] int destructionCount() const {
    const std::lock_guard lock(mutex);
    return destructions;
  }

  [[nodiscard]] std::thread::id startThreadId() const {
    const std::lock_guard lock(mutex);
    return startThread;
  }

  [[nodiscard]] std::thread::id stopThreadId() const {
    const std::lock_guard lock(mutex);
    return stopThread;
  }

  [[nodiscard]] std::thread::id destructionThreadId() const {
    const std::lock_guard lock(mutex);
    return destructionThread;
  }

  mutable std::mutex mutex;
  GioApplicationChangeMonitor::ChangedCallback changed;
  bool startsSuccessfully = true;
  int starts = 0;
  int stops = 0;
  int destructions = 0;
  std::thread::id startThread;
  std::thread::id stopThread;
  std::thread::id destructionThread;
};

class FakeMonitor final : public GioApplicationChangeMonitor {
public:
  explicit FakeMonitor(std::shared_ptr<FakeMonitorState> state)
      : state_(std::move(state)) {}

  ~FakeMonitor() override {
    const std::lock_guard lock(state_->mutex);
    ++state_->destructions;
    state_->destructionThread = std::this_thread::get_id();
  }

  [[nodiscard]] bool start(ChangedCallback callback) override {
    const std::lock_guard lock(state_->mutex);
    ++state_->starts;
    state_->startThread = std::this_thread::get_id();
    if (!state_->startsSuccessfully)
      return false;
    state_->changed = std::move(callback);
    return true;
  }

  void stop() override {
    const std::lock_guard lock(state_->mutex);
    ++state_->stops;
    state_->stopThread = std::this_thread::get_id();
    state_->changed = {};
  }

private:
  std::shared_ptr<FakeMonitorState> state_;
};

[[nodiscard]] GioApplicationCatalogMonitorWorker::ChangeMonitorFactory
fakeMonitorFactory(const std::shared_ptr<FakeMonitorState> &state) {
  return [state] { return std::make_unique<FakeMonitor>(state); };
}

template <typename T> class Probe final {
public:
  void append(const T &value) {
    const std::lock_guard lock(mutex_);
    values_.push_back(value);
    callbackThreads_.push_back(std::this_thread::get_id());
    changed_.notify_all();
  }

  [[nodiscard]] bool
  waitForCount(const std::size_t count,
               const std::chrono::milliseconds timeout = 2s) {
    std::unique_lock lock(mutex_);
    return changed_.wait_for(lock, timeout,
                             [this, count] { return values_.size() >= count; });
  }

  [[nodiscard]] std::size_t count() const {
    const std::lock_guard lock(mutex_);
    return values_.size();
  }

  [[nodiscard]] T value(const std::size_t index) const {
    const std::lock_guard lock(mutex_);
    return values_.at(index);
  }

  [[nodiscard]] T last() const {
    const std::lock_guard lock(mutex_);
    return values_.back();
  }

  [[nodiscard]] std::thread::id callbackThread(const std::size_t index) const {
    const std::lock_guard lock(mutex_);
    return callbackThreads_.at(index);
  }

private:
  mutable std::mutex mutex_;
  std::condition_variable changed_;
  std::vector<T> values_;
  std::vector<std::thread::id> callbackThreads_;
};

using StatusProbe = Probe<GioApplicationCatalogWorkerStatus>;
using AttemptProbe = Probe<GioApplicationCatalogRefreshAttempt>;

} // namespace

class SearchdGioMonitorTest final : public QObject {
  Q_OBJECT

private slots:
  void initialRefreshUsesDedicatedWorkerAndSameThreadTeardown() {
    ScriptedLoader loader({{
        .unavailable = false,
        .name = QStringLiteral("Initial"),
    }});
    GioApplicationCatalog catalog(loader);
    const auto monitor = std::make_shared<FakeMonitorState>();
    StatusProbe states;
    AttemptProbe attempts;
    const auto callerThread = std::this_thread::get_id();

    {
      GioApplicationCatalogMonitorWorker worker(
          catalog, fakeMonitorFactory(monitor),
          [&states](const auto &status) { states.append(status); },
          [&attempts](const auto &attempt) { attempts.append(attempt); }, 20ms);

      QVERIFY(attempts.waitForCount(1));
      const auto status = worker.status();
      QCOMPARE(status.state, GioApplicationCatalogWorkerState::Ready);
      QCOMPARE(status.generation, quint64{1});
      QVERIFY(status.automaticRefreshAvailable);
      QCOMPARE(status.lastRefreshStatus,
               std::optional{GioApplicationCatalogRefreshStatus::Published});

      const auto attempt = attempts.value(0);
      QCOMPARE(attempt.reason, GioApplicationCatalogRefreshReason::Initial);
      QCOMPARE(attempt.refreshStatus,
               GioApplicationCatalogRefreshStatus::Published);
      QCOMPARE(attempt.status, status);
      QVERIFY(states.count() >= 1);
      QCOMPARE(states.last(), status);

      QVERIFY(loader.callThread(1) != callerThread);
      QCOMPARE(loader.callThread(1), monitor->startThreadId());
      QCOMPARE(attempts.callbackThread(0), loader.callThread(1));
    }

    QCOMPARE(monitor->startCount(), 1);
    QCOMPARE(monitor->stopCount(), 1);
    QCOMPARE(monitor->destructionCount(), 1);
    QCOMPARE(monitor->stopThreadId(), monitor->startThreadId());
    QCOMPARE(monitor->destructionThreadId(), monitor->startThreadId());
  }

  void changedBurstsAreTrailingDebouncedAndMonitorRemainsArmed() {
    ScriptedLoader loader({
        {.name = QStringLiteral("One")},
        {.name = QStringLiteral("Two")},
        {.name = QStringLiteral("Three")},
    });
    GioApplicationCatalog catalog(loader);
    const auto monitor = std::make_shared<FakeMonitorState>();
    AttemptProbe attempts;
    GioApplicationCatalogMonitorWorker worker(
        catalog, fakeMonitorFactory(monitor), {},
        [&attempts](const auto &attempt) { attempts.append(attempt); }, 30ms);
    QVERIFY(attempts.waitForCount(1));

    monitor->emitBurst(12);
    QVERIFY(attempts.waitForCount(2));
    QCOMPARE(loader.calls(), 2);
    QCOMPARE(attempts.value(1).reason,
             GioApplicationCatalogRefreshReason::Changed);
    QCOMPARE(attempts.value(1).status.generation, quint64{2});

    QTest::qWait(100);
    QCOMPARE(loader.calls(), 2);

    monitor->emitBurst(4);
    QVERIFY(attempts.waitForCount(3));
    QCOMPARE(loader.calls(), 3);
    QCOMPARE(attempts.value(2).status.generation, quint64{3});
    QCOMPARE(monitor->startCount(), 1);
  }

  void manualRefreshIsAsynchronousAndRetainsPriorDuringRebuild() {
    ScriptedLoader loader({
        {.name = QStringLiteral("Prior")},
        {.name = QStringLiteral("Replacement")},
    });
    loader.blockCall(2);
    GioApplicationCatalog catalog(loader);
    const auto monitor = std::make_shared<FakeMonitorState>();
    AttemptProbe attempts;
    AttemptProbe requestCompletion;
    GioApplicationCatalogMonitorWorker worker(
        catalog, fakeMonitorFactory(monitor), {},
        [&attempts](const auto &attempt) { attempts.append(attempt); }, 20ms);
    QVERIFY(attempts.waitForCount(1));

    QVERIFY(worker.requestRefresh([&requestCompletion](const auto &attempt) {
      requestCompletion.append(attempt);
    }));
    QVERIFY(loader.waitForCalls(2));
    QCOMPARE(requestCompletion.count(), std::size_t{0});

    const auto rebuildingStatus = worker.status();
    QCOMPARE(rebuildingStatus.state, GioApplicationCatalogWorkerState::Ready);
    QCOMPARE(rebuildingStatus.generation, quint64{1});
    const auto priorSnapshot = catalog.snapshot();
    QVERIFY(priorSnapshot);
    QCOMPARE(priorSnapshot->generation(), quint64{1});
    QCOMPARE(priorSnapshot->applications().first().name(),
             QStringLiteral("Prior"));

    loader.releaseBlockedCall();
    QVERIFY(attempts.waitForCount(2));
    QVERIFY(requestCompletion.waitForCount(1));
    const auto completed = requestCompletion.value(0);
    QCOMPARE(completed.reason, GioApplicationCatalogRefreshReason::Manual);
    QCOMPARE(completed.status.generation, quint64{2});
    QCOMPARE(completed, attempts.value(1));
  }

  void failureStatesRetainPriorAndAttemptsRemainObservable() {
    ScriptedLoader loader({
        {.unavailable = true},
        {.unavailable = true},
        {.name = QStringLiteral("Recovered")},
        {.unavailable = true},
        {.unavailable = true},
    });
    GioApplicationCatalog catalog(loader);
    const auto monitor = std::make_shared<FakeMonitorState>();
    StatusProbe states;
    AttemptProbe attempts;
    GioApplicationCatalogMonitorWorker worker(
        catalog, fakeMonitorFactory(monitor),
        [&states](const auto &status) { states.append(status); },
        [&attempts](const auto &attempt) { attempts.append(attempt); }, 20ms);
    QVERIFY(attempts.waitForCount(1));
    auto status = worker.status();
    QCOMPARE(status.state, GioApplicationCatalogWorkerState::Unavailable);
    QCOMPARE(status.generation, quint64{0});
    const auto stateCountAfterInitialFailure = states.count();

    QVERIFY(worker.requestRefresh());
    QVERIFY(attempts.waitForCount(2));
    QCOMPARE(states.count(), stateCountAfterInitialFailure);
    QCOMPARE(attempts.value(1).refreshStatus,
             GioApplicationCatalogRefreshStatus::SourceUnavailable);

    QVERIFY(worker.requestRefresh());
    QVERIFY(attempts.waitForCount(3));
    status = worker.status();
    QCOMPARE(status.state, GioApplicationCatalogWorkerState::Ready);
    QCOMPARE(status.generation, quint64{1});

    QVERIFY(worker.requestRefresh());
    QVERIFY(attempts.waitForCount(4));
    status = worker.status();
    QCOMPARE(status.state, GioApplicationCatalogWorkerState::Degraded);
    QCOMPARE(status.generation, quint64{1});
    const auto retained = catalog.snapshot();
    QVERIFY(retained);
    QCOMPARE(retained->generation(), quint64{1});
    QCOMPARE(retained->applications().first().name(),
             QStringLiteral("Recovered"));
    const auto stateCountAfterDegraded = states.count();

    QVERIFY(worker.requestRefresh());
    QVERIFY(attempts.waitForCount(5));
    QCOMPARE(states.count(), stateCountAfterDegraded);
    QCOMPARE(attempts.count(), std::size_t{5});
  }

  void unavailableMonitorKeepsSuccessfulManualCatalogDegraded() {
    ScriptedLoader loader({
        {.name = QStringLiteral("Initial")},
        {.name = QStringLiteral("Manual")},
    });
    GioApplicationCatalog catalog(loader);
    const auto monitor = std::make_shared<FakeMonitorState>(false);
    AttemptProbe attempts;
    GioApplicationCatalogMonitorWorker worker(
        catalog, fakeMonitorFactory(monitor), {},
        [&attempts](const auto &attempt) { attempts.append(attempt); }, 20ms);
    QVERIFY(attempts.waitForCount(1));
    auto status = worker.status();
    QCOMPARE(status.state, GioApplicationCatalogWorkerState::Degraded);
    QCOMPARE(status.generation, quint64{1});
    QVERIFY(!status.automaticRefreshAvailable);

    QVERIFY(worker.requestRefresh());
    QVERIFY(attempts.waitForCount(2));
    status = worker.status();
    QCOMPARE(status.state, GioApplicationCatalogWorkerState::Degraded);
    QCOMPARE(status.generation, quint64{2});
    QVERIFY(!status.automaticRefreshAvailable);
  }

  void shutdownCancelsPendingDebounceOnWorkerContext() {
    ScriptedLoader loader({
        {.name = QStringLiteral("Initial")},
        {.name = QStringLiteral("Unexpected")},
    });
    GioApplicationCatalog catalog(loader);
    const auto monitor = std::make_shared<FakeMonitorState>();
    AttemptProbe attempts;

    {
      GioApplicationCatalogMonitorWorker worker(
          catalog, fakeMonitorFactory(monitor), {},
          [&attempts](const auto &attempt) { attempts.append(attempt); },
          500ms);
      QVERIFY(attempts.waitForCount(1));
      monitor->emitBurst(1);
    }

    QCOMPARE(loader.calls(), 1);
    QCOMPARE(attempts.count(), std::size_t{1});
    QCOMPARE(monitor->stopCount(), 1);
    QCOMPARE(monitor->stopThreadId(), monitor->startThreadId());
  }

  void rejectsInvalidTestDebounce() {
    ScriptedLoader loader({{.name = QStringLiteral("Unused")}});
    GioApplicationCatalog catalog(loader);
    const auto monitor = std::make_shared<FakeMonitorState>();
    QVERIFY_EXCEPTION_THROWN(
        GioApplicationCatalogMonitorWorker(catalog, fakeMonitorFactory(monitor),
                                           {}, {}, 0ms),
        std::invalid_argument);
    QCOMPARE(loader.calls(), 0);
    QCOMPARE(monitor->startCount(), 0);
  }
};

QTEST_GUILESS_MAIN(SearchdGioMonitorTest)

#include "searchd_gio_monitor_test.moc"
