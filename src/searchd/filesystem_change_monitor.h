#pragma once

#include "filesystem_name_index.h"

#include <QObject>
#include <QSocketNotifier>
#include <QVector>
#include <QtTypes>

#include <memory>
#include <stop_token>

namespace HyprShelld::Searchd {

inline constexpr quint64 maximumFilesystemWatchDirectories = 262'144;

enum class FilesystemWatchSetupStatus {
  Disabled,
  NoAcceptedRoots,
  Ready,
  Partial,
  InvalidPolicy,
  FilesystemCapabilityUnavailable,
  ResourceLimitReached,
  Cancelled,
};

enum class FilesystemRootWatchStatus {
  Ready,
  Partial,
  InvalidRoot,
  DuplicateRoot,
  UnsupportedFilesystem,
  FilesystemCapabilityUnavailable,
  ResourceLimitReached,
};

struct FilesystemRootWatchReport final {
  qsizetype configuredRootIndex = -1;
  FilesystemRootWatchStatus status = FilesystemRootWatchStatus::InvalidRoot;
  quint64 watchedDirectories = 0;

  friend bool operator==(const FilesystemRootWatchReport &,
                         const FilesystemRootWatchReport &) = default;
};

// A prepared inotify descriptor can safely cross from the maintenance worker
// to the service thread. Watches are installed before the matching index build
// starts, so mutations during that build remain queued and cannot create a
// falsely clean Ready generation.
struct FilesystemWatchPlan final {
  FilesystemWatchSetupStatus status = FilesystemWatchSetupStatus::InvalidPolicy;
  QVector<FilesystemRootWatchReport> roots;
  quint64 watchedDirectories = 0;
  quint64 failedDirectories = 0;
  bool resourceLimited = false;
  QVector<int> rootWatches;
  int descriptor = -1;

  FilesystemWatchPlan() = default;
  ~FilesystemWatchPlan();
  FilesystemWatchPlan(const FilesystemWatchPlan &) = delete;
  FilesystemWatchPlan &operator=(const FilesystemWatchPlan &) = delete;
  FilesystemWatchPlan(FilesystemWatchPlan &&other) noexcept;
  FilesystemWatchPlan &operator=(FilesystemWatchPlan &&other) noexcept;

  [[nodiscard]] bool usable() const;
};

class FilesystemChangeMonitor final : public QObject {
  Q_OBJECT

public:
  explicit FilesystemChangeMonitor(QObject *parent = nullptr);
  ~FilesystemChangeMonitor() override;

  FilesystemChangeMonitor(const FilesystemChangeMonitor &) = delete;
  FilesystemChangeMonitor &operator=(const FilesystemChangeMonitor &) = delete;

  [[nodiscard]] static FilesystemWatchPlan
  prepare(const FilesystemIndexPolicy &policy,
          std::stop_token cancellation = {});

  // install() takes ownership of the prepared descriptor. No configured path
  // or event filename crosses this object or its signals.
  [[nodiscard]] bool install(FilesystemWatchPlan plan);
  void stop();

  [[nodiscard]] bool active() const;
  [[nodiscard]] FilesystemWatchSetupStatus status() const;
  [[nodiscard]] quint64 watchedDirectories() const;

signals:
  void changeDetected();
  void rootChanged();
  void monitoringFailed();

private:
  void drainEvents();

  QVector<int> rootWatches_;
  bool notified_ = false;
  int descriptor_ = -1;
  std::unique_ptr<QSocketNotifier> notifier_;
  FilesystemWatchSetupStatus status_ =
      FilesystemWatchSetupStatus::InvalidPolicy;
  quint64 watchedDirectories_ = 0;
};

} // namespace HyprShelld::Searchd
