#pragma once

#include "gio_application_adapter.h"

#include <QtTypes>

#include <chrono>
#include <functional>
#include <memory>
#include <optional>

namespace HyprShelld::Launchd {

enum class GioApplicationCatalogWorkerState {
  Initializing,
  Ready,
  Degraded,
  Unavailable,
};

struct GioApplicationCatalogWorkerStatus final {
  GioApplicationCatalogWorkerState state =
      GioApplicationCatalogWorkerState::Initializing;
  quint64 generation = 0;
  bool automaticRefreshAvailable = false;
  std::optional<GioApplicationCatalogRefreshStatus> lastRefreshStatus;

  friend bool operator==(const GioApplicationCatalogWorkerStatus &,
                         const GioApplicationCatalogWorkerStatus &) = default;
};

enum class GioApplicationCatalogRefreshReason {
  Initial,
  Changed,
  Manual,
};

struct GioApplicationCatalogRefreshAttempt final {
  GioApplicationCatalogRefreshReason reason =
      GioApplicationCatalogRefreshReason::Initial;
  GioApplicationCatalogRefreshStatus refreshStatus =
      GioApplicationCatalogRefreshStatus::SourceUnavailable;
  GioApplicationCatalogWorkerStatus status;

  friend bool operator==(const GioApplicationCatalogRefreshAttempt &,
                         const GioApplicationCatalogRefreshAttempt &) = default;
};

// A narrow seam around GAppInfoMonitor. Production creates and destroys the
// native monitor on the worker's private thread-default GLib context. Tests
// inject a deterministic source without touching the process XDG catalog.
class GioApplicationChangeMonitor {
public:
  using ChangedCallback = std::function<void()>;

  virtual ~GioApplicationChangeMonitor() = default;

  // start() and stop() are called on the same worker thread while its
  // private GLib context is thread-default. A successful stop must prevent
  // later callbacks; a callback already in flight may finish normally.
  [[nodiscard]] virtual bool start(ChangedCallback callback) = 0;
  virtual void stop() = 0;
};

class GioApplicationCatalogMonitorWorker final {
public:
  using ChangeMonitorFactory =
      std::function<std::unique_ptr<GioApplicationChangeMonitor>()>;
  using StateChangedCallback =
      std::function<void(const GioApplicationCatalogWorkerStatus &)>;
  using RefreshCompletedCallback =
      std::function<void(const GioApplicationCatalogRefreshAttempt &)>;

  inline static constexpr std::chrono::milliseconds changeDebounceInterval{250};

  explicit GioApplicationCatalogMonitorWorker(
      GioApplicationCatalog &catalog, StateChangedCallback stateChanged = {},
      RefreshCompletedCallback refreshCompleted = {});

  // Dependency-injected constructor for focused lifecycle tests. Product
  // code uses the constructor above and the fixed 250 ms debounce.
  GioApplicationCatalogMonitorWorker(GioApplicationCatalog &catalog,
                                     ChangeMonitorFactory changeMonitorFactory,
                                     StateChangedCallback stateChanged,
                                     RefreshCompletedCallback refreshCompleted,
                                     std::chrono::milliseconds changeDebounce);

  ~GioApplicationCatalogMonitorWorker();

  GioApplicationCatalogMonitorWorker(
      const GioApplicationCatalogMonitorWorker &) = delete;
  GioApplicationCatalogMonitorWorker &
  operator=(const GioApplicationCatalogMonitorWorker &) = delete;

  [[nodiscard]] GioApplicationCatalogWorkerStatus status() const;

  // Queues a refresh on the private GLib worker context. Both the global
  // refresh observer and this request-specific completion run on the worker
  // thread. Callers must relay into their Qt owner thread before touching a
  // QObject. false means shutdown has begun and no callback was accepted.
  [[nodiscard]] bool requestRefresh(RefreshCompletedCallback completion = {});

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

} // namespace HyprShelld::Launchd
