#include "gio_application_monitor.h"

#ifdef signals
#pragma push_macro("signals")
#undef signals
#define HYPRSHELLD_RESTORE_QT_SIGNALS_MACRO
#endif
#include <gio/gio.h>
#ifdef HYPRSHELLD_RESTORE_QT_SIGNALS_MACRO
#pragma pop_macro("signals")
#undef HYPRSHELLD_RESTORE_QT_SIGNALS_MACRO
#endif

#include <condition_variable>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>

namespace {

class GioSystemApplicationChangeMonitor final
    : public HyprShelld::Launchd::GioApplicationChangeMonitor {
public:
  ~GioSystemApplicationChangeMonitor() override { stop(); }

  [[nodiscard]] bool start(ChangedCallback callback) override {
    if (monitor_)
      return false;

    callback_ = std::move(callback);
    monitor_ = g_app_info_monitor_get();
    if (!monitor_) {
      callback_ = {};
      return false;
    }

    changedHandler_ = g_signal_connect(
        monitor_, "changed",
        G_CALLBACK(&GioSystemApplicationChangeMonitor::changed), this);
    if (changedHandler_ == 0) {
      g_clear_object(&monitor_);
      callback_ = {};
      return false;
    }
    return true;
  }

  void stop() override {
    callback_ = {};
    if (!monitor_)
      return;

    if (changedHandler_ != 0) {
      g_signal_handler_disconnect(monitor_, changedHandler_);
      changedHandler_ = 0;
    }
    g_clear_object(&monitor_);
  }

private:
  static void changed(GAppInfoMonitor *, gpointer userData) noexcept {
    auto *monitor = static_cast<GioSystemApplicationChangeMonitor *>(userData);
    try {
      if (monitor->callback_)
        monitor->callback_();
    } catch (...) {
      // Never let an observer exception cross the C signal boundary.
    }
  }

  GAppInfoMonitor *monitor_ = nullptr;
  gulong changedHandler_ = 0;
  ChangedCallback callback_;
};

struct DeferredCall final {
  std::function<void()> callback;
};

gboolean runDeferredCall(gpointer userData) noexcept {
  auto *call = static_cast<DeferredCall *>(userData);
  try {
    call->callback();
  } catch (...) {
    // The worker converts refresh failures to status. Observer failures
    // must not terminate the GLib context thread either.
  }
  return G_SOURCE_REMOVE;
}

void destroyDeferredCall(gpointer userData) noexcept {
  delete static_cast<DeferredCall *>(userData);
}

[[nodiscard]] bool attachIdle(GMainContext *context, const gint priority,
                              std::function<void()> callback) noexcept {
  DeferredCall *call = nullptr;
  try {
    call = new DeferredCall{std::move(callback)};
  } catch (...) {
    return false;
  }

  auto *source = g_idle_source_new();
  g_source_set_priority(source, priority);
  g_source_set_callback(source, &runDeferredCall, call, &destroyDeferredCall);
  const auto sourceId = g_source_attach(source, context);
  g_source_unref(source);
  return sourceId != 0;
}

[[nodiscard]] guint
checkedDebounceMilliseconds(const std::chrono::milliseconds interval) {
  const auto milliseconds = interval.count();
  if (milliseconds <= 0 || static_cast<unsigned long long>(milliseconds) >
                               std::numeric_limits<guint>::max()) {
    throw std::invalid_argument(
        "GIO application change debounce is out of range");
  }
  return static_cast<guint>(milliseconds);
}

template <typename Callback, typename Value>
void invokeObserver(const Callback &callback, const Value &value) noexcept {
  if (!callback)
    return;
  try {
    callback(value);
  } catch (...) {
    // Service adapters relay these callbacks to their Qt owner thread.
    // A faulty observer must not take down catalog monitoring.
  }
}

} // namespace

namespace HyprShelld::Launchd {

struct GioApplicationCatalogMonitorWorker::Impl final {
  Impl(GioApplicationCatalog &catalog,
       ChangeMonitorFactory changeMonitorFactory,
       StateChangedCallback stateChanged,
       RefreshCompletedCallback refreshCompleted,
       const std::chrono::milliseconds changeDebounce)
      : catalog(catalog), changeMonitorFactory(std::move(changeMonitorFactory)),
        stateChanged(std::move(stateChanged)),
        refreshCompleted(std::move(refreshCompleted)),
        debounceMilliseconds(checkedDebounceMilliseconds(changeDebounce)) {
    if (const auto snapshot = catalog.snapshot()) {
      currentStatus.generation = snapshot->generation();
    }

    workerThread = std::thread([this] { run(); });
    std::unique_lock lock(lifecycleMutex);
    contextReady.wait(lock, [this] { return contextPublished; });
  }

  ~Impl() { shutdown(); }

  [[nodiscard]] GioApplicationCatalogWorkerStatus status() const {
    const std::lock_guard lock(statusMutex);
    return currentStatus;
  }

  [[nodiscard]] bool requestRefresh(RefreshCompletedCallback completion) {
    return enqueue(
        [this, completion = std::move(completion)]() mutable {
          cancelDebounce();
          refresh(GioApplicationCatalogRefreshReason::Manual,
                  std::move(completion));
        },
        G_PRIORITY_DEFAULT);
  }

  GioApplicationCatalog &catalog;
  ChangeMonitorFactory changeMonitorFactory;
  StateChangedCallback stateChanged;
  RefreshCompletedCallback refreshCompleted;
  guint debounceMilliseconds = 0;

private:
  void run() noexcept {
    auto *context = g_main_context_new();
    auto *loop = g_main_loop_new(context, FALSE);
    g_main_context_push_thread_default(context);
    workerContext = context;
    workerLoop = loop;

    {
      const std::lock_guard lock(lifecycleMutex);
      publishedContext = context;
      contextPublished = true;
    }
    contextReady.notify_all();

    bool monitorStarted = false;
    try {
      if (changeMonitorFactory) {
        changeMonitor = changeMonitorFactory();
      }
      if (changeMonitor) {
        monitorStarted = changeMonitor->start([this] { monitorChanged(); });
      }
    } catch (...) {
      monitorStarted = false;
    }

    auto initializing = status();
    initializing.automaticRefreshAvailable = monitorStarted;
    publishStatus(initializing);
    refresh(GioApplicationCatalogRefreshReason::Initial, {});

    g_main_loop_run(loop);

    cancelDebounce();
    if (changeMonitor) {
      try {
        changeMonitor->stop();
      } catch (...) {
        // The native monitor is still destroyed below on this exact
        // thread-default context even if a test double misbehaves.
      }
      changeMonitor.reset();
    }

    {
      const std::lock_guard lock(lifecycleMutex);
      acceptingRequests = false;
      publishedContext = nullptr;
    }

    workerLoop = nullptr;
    workerContext = nullptr;
    g_main_context_pop_thread_default(context);
    g_main_loop_unref(loop);
    g_main_context_unref(context);
  }

  void shutdown() noexcept {
    {
      const std::lock_guard lock(lifecycleMutex);
      if (acceptingRequests && publishedContext) {
        acceptingRequests = false;
        const auto attached =
            attachIdle(publishedContext, G_PRIORITY_LOW, [this] {
              cancelDebounce();
              if (workerLoop)
                g_main_loop_quit(workerLoop);
            });
        if (!attached && workerLoop) {
          // g_main_loop_quit() is thread-safe. Native monitor
          // teardown still occurs afterward on the worker context.
          g_main_loop_quit(workerLoop);
        }
      }
    }

    if (workerThread.joinable())
      workerThread.join();
  }

  [[nodiscard]] bool enqueue(std::function<void()> callback,
                             const gint priority) noexcept {
    const std::lock_guard lock(lifecycleMutex);
    if (!acceptingRequests || !publishedContext)
      return false;
    return attachIdle(publishedContext, priority, std::move(callback));
  }

  void monitorChanged() noexcept {
    try {
      static_cast<void>(
          enqueue([this] { scheduleDebounce(); }, G_PRIORITY_DEFAULT));
    } catch (...) {
      // enqueue() normally contains allocation failure, but this is a
      // callback owned by a C signal and must remain exception-safe.
    }
  }

  void scheduleDebounce() {
    cancelDebounce();

    debounceSource = g_timeout_source_new(debounceMilliseconds);
    g_source_set_callback(debounceSource, &Impl::debounceElapsed, this,
                          nullptr);
    const auto sourceId = g_source_attach(debounceSource, workerContext);
    if (sourceId == 0) {
      g_source_unref(debounceSource);
      debounceSource = nullptr;
    }
  }

  void cancelDebounce() noexcept {
    if (!debounceSource)
      return;
    g_source_destroy(debounceSource);
    g_source_unref(debounceSource);
    debounceSource = nullptr;
  }

  static gboolean debounceElapsed(gpointer userData) noexcept {
    auto *worker = static_cast<Impl *>(userData);
    auto *source = std::exchange(worker->debounceSource, nullptr);
    if (source)
      g_source_unref(source);
    worker->refresh(GioApplicationCatalogRefreshReason::Changed, {});
    return G_SOURCE_REMOVE;
  }

  void refresh(const GioApplicationCatalogRefreshReason reason,
               RefreshCompletedCallback requestCompletion) noexcept {
    auto refreshStatus = GioApplicationCatalogRefreshStatus::SourceUnavailable;
    try {
      refreshStatus = catalog.refresh();
    } catch (...) {
      // A complete previous snapshot remains authoritative. Treat an
      // unexpected loader/adapter exception as an unavailable source.
    }

    const auto snapshot = catalog.snapshot();
    auto nextStatus = status();
    nextStatus.generation = snapshot ? snapshot->generation() : 0;
    nextStatus.lastRefreshStatus = refreshStatus;
    if (refreshStatus == GioApplicationCatalogRefreshStatus::Published) {
      nextStatus.state = nextStatus.automaticRefreshAvailable
                             ? GioApplicationCatalogWorkerState::Ready
                             : GioApplicationCatalogWorkerState::Degraded;
    } else {
      nextStatus.state = snapshot
                             ? GioApplicationCatalogWorkerState::Degraded
                             : GioApplicationCatalogWorkerState::Unavailable;
    }
    publishStatus(nextStatus);

    const GioApplicationCatalogRefreshAttempt attempt{
        .reason = reason,
        .refreshStatus = refreshStatus,
        .status = nextStatus,
    };
    invokeObserver(refreshCompleted, attempt);
    invokeObserver(requestCompletion, attempt);
  }

  void publishStatus(GioApplicationCatalogWorkerStatus nextStatus) noexcept {
    {
      const std::lock_guard lock(statusMutex);
      if (nextStatus == currentStatus)
        return;
      currentStatus = nextStatus;
    }
    invokeObserver(stateChanged, nextStatus);
  }

  mutable std::mutex statusMutex;
  GioApplicationCatalogWorkerStatus currentStatus;

  std::mutex lifecycleMutex;
  std::condition_variable contextReady;
  GMainContext *publishedContext = nullptr;
  bool contextPublished = false;
  bool acceptingRequests = true;

  std::thread workerThread;
  GMainContext *workerContext = nullptr;
  GMainLoop *workerLoop = nullptr;
  std::unique_ptr<GioApplicationChangeMonitor> changeMonitor;
  GSource *debounceSource = nullptr;
};

GioApplicationCatalogMonitorWorker::GioApplicationCatalogMonitorWorker(
    GioApplicationCatalog &catalog, StateChangedCallback stateChanged,
    RefreshCompletedCallback refreshCompleted)
    : GioApplicationCatalogMonitorWorker(
          catalog,
          [] { return std::make_unique<GioSystemApplicationChangeMonitor>(); },
          std::move(stateChanged), std::move(refreshCompleted),
          changeDebounceInterval) {}

GioApplicationCatalogMonitorWorker::GioApplicationCatalogMonitorWorker(
    GioApplicationCatalog &catalog, ChangeMonitorFactory changeMonitorFactory,
    StateChangedCallback stateChanged,
    RefreshCompletedCallback refreshCompleted,
    const std::chrono::milliseconds changeDebounce)
    : impl_(std::make_unique<Impl>(
          catalog, std::move(changeMonitorFactory), std::move(stateChanged),
          std::move(refreshCompleted), changeDebounce)) {}

GioApplicationCatalogMonitorWorker::~GioApplicationCatalogMonitorWorker() =
    default;

GioApplicationCatalogWorkerStatus
GioApplicationCatalogMonitorWorker::status() const {
  return impl_->status();
}

bool GioApplicationCatalogMonitorWorker::requestRefresh(
    RefreshCompletedCallback completion) {
  return impl_->requestRefresh(std::move(completion));
}

} // namespace HyprShelld::Launchd
