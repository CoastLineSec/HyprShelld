#pragma once

#include "launcher_core.h"

#include <QtTypes>

#include <expected>
#include <functional>
#include <memory>

namespace HyprShelld {
enum class FirstPartyApplication;
}

namespace HyprShelld::Searchd {

inline constexpr auto calendardDesktopId =
    "io.github.CoastLineSec.HyprShelld.Calendard.desktop";
inline constexpr auto emaildDesktopId =
    "io.github.CoastLineSec.HyprShelld.Email.desktop";
inline constexpr auto contactsdDesktopId =
    "io.github.CoastLineSec.HyprShelld.Contacts.desktop";
inline constexpr auto filesDesktopId =
    "io.github.CoastLineSec.HyprShelld.Files.desktop";
inline constexpr auto notepaddDesktopId =
    "io.github.CoastLineSec.HyprShelld.Notepadd.desktop";
inline constexpr auto weatherdDesktopId =
    "io.github.CoastLineSec.HyprShelld.Weather.desktop";
inline constexpr auto clockdDesktopId =
    "io.github.CoastLineSec.HyprShelld.Clock.desktop";
inline constexpr auto calculatordDesktopId =
    "io.github.CoastLineSec.HyprShelld.Calculator.desktop";

// An immutable GIO catalog entry. Its native handle is intentionally opaque:
// callers can inspect typed launcher data but cannot obtain an Exec line or a
// Desktop Entry source path.
class GioApplicationEntry final {
public:
  explicit GioApplicationEntry(ApplicationRecord record,
                               bool startupNotificationSupported = false);

  [[nodiscard]] const ApplicationRecord &record() const;
  [[nodiscard]] bool startupNotificationSupported() const;

private:
  struct NativeHandle;

  GioApplicationEntry(ApplicationRecord record,
                      bool startupNotificationSupported,
                      std::shared_ptr<NativeHandle> nativeHandle);

  ApplicationRecord record_;
  bool startupNotificationSupported_ = false;
  std::shared_ptr<NativeHandle> nativeHandle_;

  friend class GioDesktopApplicationLoader;
  friend class GioSystemApplicationLaunchExecutor;
};

enum class GioApplicationCatalogLoadError {
  SourceUnavailable,
};

class GioApplicationCatalogLoader {
public:
  virtual ~GioApplicationCatalogLoader() = default;

  [[nodiscard]] virtual std::expected<QVector<GioApplicationEntry>,
                                      GioApplicationCatalogLoadError>
  load() = 0;
};

class GioDesktopApplicationLoader final : public GioApplicationCatalogLoader {
public:
  [[nodiscard]] std::expected<QVector<GioApplicationEntry>,
                              GioApplicationCatalogLoadError>
  load() override;
};

enum class GioApplicationCatalogRefreshStatus {
  Published,
  SourceUnavailable,
  InvalidCatalog,
  GenerationExhausted,
};

class GioApplicationCatalog final : public ApplicationCatalogSource {
public:
  // The production constructor uses GIO's XDG application source. The
  // GioApplicationCatalogMonitorWorker owns GAppInfoMonitor on its dedicated
  // thread-default GLib main-context lifetime.
  GioApplicationCatalog();
  explicit GioApplicationCatalog(GioApplicationCatalogLoader &loader);
  ~GioApplicationCatalog() override;

  GioApplicationCatalog(const GioApplicationCatalog &) = delete;
  GioApplicationCatalog &operator=(const GioApplicationCatalog &) = delete;

  [[nodiscard]] std::shared_ptr<const ApplicationCatalogSnapshot>
  snapshot() const override;

  [[nodiscard]] GioApplicationCatalogRefreshStatus refresh();

  // Unavailable authority is false. Projection changes immediately, including
  // when a filesystem catalog refresh fails; the monitor then publishes its
  // usual refresh notification so current result views requery.
  void setProtectedApplicationEnabled(FirstPartyApplication application,
                                      bool enabled);
  void setCalendardEnabled(bool enabled);

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;

  [[nodiscard]] std::expected<GioApplicationEntry, ApplicationActivationStatus>
  activationEntry(quint64 catalogGeneration, QStringView desktopId) const;

  friend class GioApplicationActivationBackend;
};

class GioApplicationLaunchExecutor {
public:
  virtual ~GioApplicationLaunchExecutor() = default;

  [[nodiscard]] virtual ApplicationActivationResult
  launch(const GioApplicationEntry &entry,
         const ApplicationActivationRequest &request) = 0;
};

class GioSystemApplicationLaunchExecutor final
    : public GioApplicationLaunchExecutor {
public:
  [[nodiscard]] ApplicationActivationResult
  launch(const GioApplicationEntry &entry,
         const ApplicationActivationRequest &request) override;
};

// This backend repeats the generation and identity checks immediately before
// dispatch. A refresh racing LauncherCore validation therefore fails stale or
// uses the exact immutable GDesktopAppInfo object from the validated epoch.
class GioApplicationActivationBackend final
    : public ApplicationActivationBackend {
public:
  GioApplicationActivationBackend(GioApplicationCatalog &catalog,
                                  GioApplicationLaunchExecutor &executor,
                                  std::function<bool(FirstPartyApplication)>
                                      authorizeApplication = {});
  GioApplicationActivationBackend(GioApplicationCatalog &catalog,
                                  GioApplicationLaunchExecutor &executor,
                                  std::function<bool()> authorizeCalendard);

  [[nodiscard]] ApplicationActivationResult
  activate(const ApplicationActivationRequest &request) override;

private:
  GioApplicationCatalog &catalog_;
  GioApplicationLaunchExecutor &executor_;
  std::function<bool(FirstPartyApplication)> authorizeApplication_;
};

} // namespace HyprShelld::Searchd
