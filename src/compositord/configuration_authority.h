#pragma once

#include "renderer.h"

#include "hyprland/monitor_profile.h"

#include <QByteArray>
#include <QDateTime>
#include <QString>

#include <memory>
#include <optional>
#include <utility>

#include <unistd.h>

namespace HyprShelld::Compositor {

// Descriptor identity shared by the durable authority and the live
// entrypoint publisher. The authority duplicates these descriptors only after
// it owns its lifetime lease; the backend must operate through them and also
// verify that the canonical paths still resolve to the same inodes.
struct ActivationFilesystemContext final {
    int stateDirectoryFd = -1;
    int configDirectoryFd = -1;
    int managedDirectoryFd = -1;
    int generationsDirectoryFd = -1;
    QString stateRoot;
    QString configRoot;
    QString managedConfigRoot;
    QString stableEntrypoint;

    ActivationFilesystemContext() = default;
    ~ActivationFilesystemContext() { reset(); }

    ActivationFilesystemContext(const ActivationFilesystemContext &) = delete;
    ActivationFilesystemContext &operator=(
        const ActivationFilesystemContext &
    ) = delete;

    ActivationFilesystemContext(ActivationFilesystemContext &&other) noexcept
    {
        *this = std::move(other);
    }

    ActivationFilesystemContext &operator=(
        ActivationFilesystemContext &&other
    ) noexcept
    {
        if (this == &other) return *this;
        reset();
        stateDirectoryFd = std::exchange(other.stateDirectoryFd, -1);
        configDirectoryFd = std::exchange(other.configDirectoryFd, -1);
        managedDirectoryFd = std::exchange(other.managedDirectoryFd, -1);
        generationsDirectoryFd = std::exchange(
            other.generationsDirectoryFd, -1
        );
        stateRoot = std::move(other.stateRoot);
        configRoot = std::move(other.configRoot);
        managedConfigRoot = std::move(other.managedConfigRoot);
        stableEntrypoint = std::move(other.stableEntrypoint);
        return *this;
    }

    [[nodiscard]] bool complete() const
    {
        return stateDirectoryFd >= 0 && configDirectoryFd >= 0
            && managedDirectoryFd >= 0 && generationsDirectoryFd >= 0
            && !stateRoot.isEmpty() && !configRoot.isEmpty()
            && !managedConfigRoot.isEmpty() && !stableEntrypoint.isEmpty();
    }

    void reset() noexcept
    {
        if (generationsDirectoryFd >= 0) ::close(generationsDirectoryFd);
        if (managedDirectoryFd >= 0) ::close(managedDirectoryFd);
        if (configDirectoryFd >= 0) ::close(configDirectoryFd);
        if (stateDirectoryFd >= 0) ::close(stateDirectoryFd);
        generationsDirectoryFd = -1;
        managedDirectoryFd = -1;
        configDirectoryFd = -1;
        stateDirectoryFd = -1;
    }
};

struct FilesystemContextResult final {
    bool success = false;
    QString errorCode;
    QString errorMessage;
    std::optional<ActivationFilesystemContext> context;
};

struct AuthoritySnapshot final {
  bool available = false;
  bool writable = false;
  QByteArray desiredState;
  // Current-authority semantic form of the last positively applied state.
  // This is an internal provenance seam for per-domain status attribution;
  // it is never published as a public D-Bus property.
  QByteArray appliedDesiredState;
  quint64 revision = 0;
  QString catalogDigest;
  QString actionCatalogDigest;
  QString loadState = QStringLiteral("unavailable");
  quint64 appliedRevision = 0;
  QString applyState = QStringLiteral("unavailable");
  std::optional<ActivationRequirement> requiredActivation;
  QString generationDigest;
  quint64 stagedRevision = 0;
  QString stagedGenerationDigest;
  QString sessionConfigurationState = QStringLiteral("unavailable");

  // Internal provenance only. An equivalent Lua line cannot prove that a
  // persisted binding still had the shipped ID, flags and other metadata.
  bool storedLegacyCloseDefault = false;

  friend bool operator==(const AuthoritySnapshot &,
                         const AuthoritySnapshot &) = default;
};

struct ActivationGeneration final {
  QString id;
  QString nonce;
  QString snapshotDigest;
  quint64 revision = 0;
  QString directory;
  QString entrypoint;
  QByteArray manifest;
  ActivationRequirement requirement = ActivationRequirement::Reload;
  QString targetInstanceSignature;
};

struct AuthorityResult final {
  bool success = false;
  // commitApply sets this only after its one-way `committing` journal and
  // parent-directory sync are durable. True means startup reconciliation
  // must own every subsequent failure.
  bool commitDecisionDurable = false;
  // True once the committing rename may be visible, even if its directory
  // fsync failed. Rollback is safe only when this remains false.
  bool commitDecisionMayExist = false;
  QString errorCode;
  QString errorMessage;
  AuthoritySnapshot snapshot;
  std::optional<ActivationGeneration> prepared;
};

// A selected managed loader observed in one authenticated running instance.
// Startup observation is not a verified reload or a compositor restart proof.
struct SessionConfigurationObservation final {
  bool success = false;
  QString errorCode;
  QString errorMessage;
  QString instanceSignature;
  QString selectedNonce;
  bool loadedAtStartup = false;
  // Local liveness hint from the authenticated runtime, never proof.
  QString instanceDirectory;
  qint64 peerPid = 0;
  QByteArray processStartTime;

  [[nodiscard]] bool conclusive() const {
    return success && !instanceSignature.isEmpty() && !selectedNonce.isEmpty();
  }
};

class ConfigurationAuthority {
public:
  virtual ~ConfigurationAuthority() = default;

  // This is the first call permitted to acquire a lease or touch persistent
  // state. main invokes it only after owning the public D-Bus name.
    [[nodiscard]] virtual AuthorityResult initialize() = 0;
    // Returns duplicated CLOEXEC descriptors for the exact roots retained by
    // this initialized authority. Test authorities and non-filesystem
    // implementations may return success with no context; a live backend will
    // then fail closed during startup reconciliation.
    [[nodiscard]] virtual FilesystemContextResult
    duplicateActivationFilesystemContext() const
    {
        return {.success = true};
    }
  [[nodiscard]] virtual AuthoritySnapshot snapshot() const = 0;
  // Returns the canonical scalar-option catalog retained by this authority.
  // Implementations must derive these bytes from their already parsed catalog;
  // callers must still bind them to AuthoritySnapshot::catalogDigest before
  // publishing them across a trust boundary.
  [[nodiscard]] virtual QByteArray optionCatalog() const = 0;
  // Returns the canonical action catalog and the exact reviewed config schema
  // bytes retained by the parsed authority. The action digest binds both
  // documents, so callers must publish and authenticate them as one pair.
  [[nodiscard]] virtual QByteArray actionCatalog() const { return {}; }
  [[nodiscard]] virtual QByteArray configSchema() const { return {}; }
  [[nodiscard]] virtual Hyprland::ValidationErrors
  currentActivationSafetyErrors() const = 0;
  // Restore the last saved settings or initialize a fresh revision. Neither
  // choice grants ownership of the compositor entrypoint.
  [[nodiscard]] virtual AuthorityResult
  resolveMissingConfiguration(quint64, bool) {
    return {.success = false, .errorCode = QStringLiteral("RecoveryUnavailable"),
            .errorMessage = QStringLiteral("No configuration needs recovery"),
            .snapshot = snapshot()};
  }
  [[nodiscard]] virtual AuthorityResult
  replaceSnapshot(quint64 expectedRevision, const QByteArray &candidate) = 0;
  [[nodiscard]] virtual AuthorityResult
  prepareApply(quint64 expectedRevision, const QString &activationNonce,
               const QDateTime &createdAtUtc) = 0;
  [[nodiscard]] virtual AuthorityResult prepareAvailableApply(
      quint64 expectedRevision, const QString &activationNonce,
      const QDateTime &createdAtUtc, const QString &instanceSignature)
  {
      Q_UNUSED(instanceSignature)
      return prepareApply(expectedRevision, activationNonce, createdAtUtc);
  }
  // Preflight and candidate preparation may safely be retried. Record the
  // one automatic reload at the first attempt to send it.
  [[nodiscard]] virtual bool beginCloseShortcutUpdate(
      const QString &, const QString &) { return false; }
  [[nodiscard]] virtual bool recordCloseShortcutAttempt(
      const QString &) { return false; }
  virtual void discardUnsentCloseShortcutAttempt() {}
  virtual void forgetSessionConfiguration() {}
  virtual void observeSessionConfiguration(
      const SessionConfigurationObservation &observation)
  {
      Q_UNUSED(observation)
  }
  [[nodiscard]] virtual AuthorityResult
  prepareRecovery(quint64 expectedRevision, const QString &activationNonce,
                  const QDateTime &createdAtUtc) = 0;
  // Stages a monitor-only N+1 while durable Desired/LastGood/Activation remain
  // the exact current N. Only a subsequent commitApply may publish N+1;
  // abortApply leaves every authority mirror at N.
  [[nodiscard]] virtual AuthorityResult prepareDisplayApply(
      quint64 expectedRevision,
      const Hyprland::DisplayProfile &profile,
      const Hyprland::ConnectedDisplayTopology &topology,
      const QString &activationNonce,
      const QDateTime &createdAtUtc
  )
  {
      Q_UNUSED(expectedRevision)
      Q_UNUSED(profile)
      Q_UNUSED(topology)
      Q_UNUSED(activationNonce)
      Q_UNUSED(createdAtUtc)
      return {
          .success = false,
          .errorCode = QStringLiteral("InvalidDisplayProfile"),
          .errorMessage = QStringLiteral(
              "Display previews are unavailable for this authority"
          ),
          .snapshot = snapshot(),
      };
  }
  // prepareRecovery stages N+1 and its immutable generation without changing
  // authoritative desired/applied files. commitApply publishes both only
  // after an exact positive activation proof; abortApply leaves N unchanged.
  [[nodiscard]] virtual AuthorityResult
  commitApply(const QString &generation) = 0;
  [[nodiscard]] virtual AuthorityResult
  abortApply(const QString &generation) = 0;
};

} // namespace HyprShelld::Compositor
