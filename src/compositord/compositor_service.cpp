#include "compositor_service.h"
#include "folder_status.h"
#include "wallpaper/transition_policy.h"
#include <QFile>
#include <fcntl.h>
#include <sys/stat.h>

#include "hyprland/action_catalog.h"
#include "hyprland/catalog.h"

#include <QCryptographicHash>
#include <QDBusMessage>
#include <QDBusReply>
#include <QDataStream>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaType>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSet>
#include <QUuid>

#include <algorithm>
#include <array>
#include <climits>
#include <utility>

namespace HyprShelld::Compositor {
namespace {

const QString interfaceName = QStringLiteral("org.hyprshelld.Compositor1");
const QString objectPath = QStringLiteral("/org/hyprshelld/Compositor1");
const QString errorPrefix = QStringLiteral("org.hyprshelld.Compositor1.Error.");
constexpr int displayOwnerProbeMaximumMilliseconds = 250;

QString withAdvice(QString message, const QString &advice) {
  message = message.trimmed().left(4300);
  if (!message.endsWith('.')) message += '.';
  return message + ' ' + advice;
}

QString
requiredActivationName(const std::optional<ActivationRequirement> requirement) {
  if (!requirement.has_value()) {
    return QStringLiteral("none");
  }
  switch (*requirement) {
  case ActivationRequirement::None:
    return QStringLiteral("none");
  case ActivationRequirement::Reload:
    return QStringLiteral("reload");
  case ActivationRequirement::Restart:
    return QStringLiteral("restart");
  case ActivationRequirement::Session:
    return QStringLiteral("session");
  }
  Q_UNREACHABLE_RETURN(QString());
}

QString activationNonce() {
  auto value = QUuid::createUuid().toString(QUuid::WithoutBraces);
  value.remove(QLatin1Char('-'));
  return value;
}

QByteArray randomOpaqueBytes() {
  std::array<quint32, 4> randomWords{};
  QRandomGenerator::system()->fillRange(
      randomWords.data(), randomWords.size()
  );
  return QByteArray(
      reinterpret_cast<const char *>(randomWords.data()),
      static_cast<qsizetype>(sizeof(randomWords))
  );
}

QString displayConfirmationToken() {
  return QString::fromLatin1(randomOpaqueBytes().toHex());
}

ManagementStatus authorityBoundManagement(
    const AuthoritySnapshot &authority,
    ManagementStatus management,
    const QStringView previewGeneration = {}) {
  if (!previewGeneration.isEmpty()) {
    const auto exactPreview = authority.available &&
        management.state == ManagementState::Managed &&
        management.managedGeneration == previewGeneration;
    if (exactPreview) {
      management.state = ManagementState::Preview;
      return management;
    }
    management.state = ManagementState::Conflict;
    management.managedGeneration.clear();
    management.managedNonce.clear();
    return management;
  }
  const auto exactManagedAuthority =
      authority.available && !authority.generationDigest.isEmpty() &&
      management.state == ManagementState::Managed &&
      management.managedGeneration == authority.generationDigest;
  const auto inactiveUnmanagedAuthority =
      authority.available && authority.generationDigest.isEmpty() &&
      management.state == ManagementState::Unmanaged;
  if (!exactManagedAuthority && !inactiveUnmanagedAuthority &&
      management.state != ManagementState::Conflict) {
    management.state = ManagementState::Conflict;
    management.managedGeneration.clear();
    management.managedNonce.clear();
  }
  return management;
}

} // namespace

CompositorService::CompositorService(
    std::unique_ptr<ActivationBackend> activationBackend,
    QDBusConnection connection, QObject *parent,
    DisplayDeadlineRemaining displayDeadlineRemaining,
    DisplayOwnerPresent displayOwnerPresent,
    std::unique_ptr<SharedVisualSource> sharedVisualSource,
    QByteArray inputDeviceInventoryEpoch)
    : QObject(parent), activationBackend_(std::move(activationBackend)),
      sharedVisualSource_(std::move(sharedVisualSource)),
      connection_(std::move(connection)),
      displayDeadlineRemaining_(std::move(displayDeadlineRemaining)),
      displayOwnerPresent_(std::move(displayOwnerPresent)) {
  inputDeviceInventoryEpoch_ = inputDeviceInventoryEpoch.isEmpty()
      ? randomOpaqueBytes()
      : std::move(inputDeviceInventoryEpoch);
  if (!sharedVisualSource_) {
    sharedVisualSource_ = std::make_unique<DbusSharedVisualSource>(connection_);
  }
  if (!displayDeadlineRemaining_) {
    displayDeadlineRemaining_ = [](const QDeadlineTimer &deadline) {
      return deadline.remainingTime();
    };
  }
  managementPollTimer_.setInterval(1000);
  managementPollTimer_.setSingleShot(false);
  displayRestoreTimer_.setSingleShot(true);
  displayRestoreTimer_.setTimerType(Qt::PreciseTimer);
  connect(&displayRestoreTimer_, &QTimer::timeout, this,
          &CompositorService::retryDisplayRestore);
  displayConfirmationTimer_.setSingleShot(true);
  displayConfirmationTimer_.setTimerType(Qt::PreciseTimer);
  connect(&managementPollTimer_, &QTimer::timeout, this,
          &CompositorService::refreshManagementStatus);
  connect(&managementWatcher_, &QFileSystemWatcher::fileChanged, this, [this] {
    sessionObservation_.retry.setRemainingTime(0);
    refreshManagementStatus();
  });
  connect(&managementWatcher_, &QFileSystemWatcher::directoryChanged, this,
          [this] { refreshManagementStatus(); });
  connect(
      &displayConfirmationTimer_, &QTimer::timeout, this,
      &CompositorService::handleDisplayConfirmationTimeout
  );
  connect(
      sharedVisualSource_.get(), &SharedVisualSource::changed, this,
      &CompositorService::sharedVisualSourceChanged
  );
}

void CompositorService::handleDisplayConfirmationTimeout() {
  if (!displayConfirmation_ || displayConfirmation_->terminationStarted) return;
  QString error;
  static_cast<void>(revertDisplayConfirmation(
      DisplayTerminalAction::Expired, error
  ));
}

void CompositorService::handleDisplayOwnerLoss(const QString &owner) {
  if (!displayConfirmation_ || displayConfirmation_->terminationStarted
      || displayConfirmation_->owner != owner) return;
  QString error;
  static_cast<void>(revertDisplayConfirmation(
      DisplayTerminalAction::Reverted, error
  ));
}

void CompositorService::startWithRecovery(
    StartupFactory factory, const StorePaths &paths) {
  Q_ASSERT(!activationBackend_ && !authority_ && !startupFactory_);
  startupFactory_ = std::move(factory);
  startupPaths_ = paths;
  if (!paths.configRoot.isEmpty()) {
    protectedPaths_ = {paths.configRoot, paths.managedConfigRoot, paths.stateRoot,
                       paths.userCustomPath(), paths.desiredPath()};
    watchPaths_ = protectedPaths_ + QStringList{
        paths.generationsPath(), paths.ownershipPath(), paths.stableEntrypointPath(),
        paths.lastGoodPath(), paths.activationPath(), paths.pendingPath(), paths.nextLoginPath()};
  }
  retryStartup();
}

void CompositorService::startupUnavailable(const QString &code, const QString &message) {
  AuthoritySnapshot unavailable;
  unavailable.applyState = QStringLiteral("failed");
  acceptState(unavailable, {}, false, boundedErrorCode(code, QStringLiteral("Unavailable")),
              withAdvice(message.isEmpty() ? QStringLiteral("Cannot open compositor settings.") : message,
                         code == QStringLiteral("RuntimeUnavailable")
                             ? QStringLiteral("Waiting for Hyprland. Startup will retry.")
                             : QStringLiteral("Check the configuration. Startup will retry.")));
}

void CompositorService::retryStartup() {
  if (!startupFactory_ || displayConfirmation_) return;
  // Frequent sampling stops at the first link, even while a move is in progress.
  QStringList missing;
  QStringList behindLink;
  QString link;
  const auto sample = [&] {
    missing.clear();
    behindLink.clear();
    link.clear();
    QByteArray stamp;
    QDataStream data(&stamp, QIODevice::WriteOnly);
    for (const auto &path : watchPaths_) {
      int fd = ::open("/", O_PATH | O_DIRECTORY | O_CLOEXEC);
      QString prefix;
      for (const auto &component : path.split('/', Qt::SkipEmptyParts)) {
        if (fd < 0) break;
        prefix += '/' + component;
        const auto name = QFile::encodeName(component);
        struct stat st {};
        if (::fstatat(fd, name.constData(), &st, AT_SYMLINK_NOFOLLOW) != 0) {
          if (errno == ENOENT && (seenPaths_.contains(prefix) || seenPaths_.contains(path))
              && !missing.contains(prefix))
            missing.append(prefix);
          break;
        }
        if (protectedPaths_.contains(path)) seenPaths_.insert(prefix);
        data << prefix << quint64(st.st_dev) << quint64(st.st_ino)
             << quint32(st.st_mode) << quint32(st.st_uid);
        if (prefix == path)
          data << qint64(st.st_ctim.tv_sec) << qint64(st.st_ctim.tv_nsec);
        if (S_ISLNK(st.st_mode) && prefix != path) {
          if (link.isEmpty()) link = prefix;
          if ((protectedPaths_.contains(path) && path != startupPaths_.configRoot)
              || path == startupPaths_.generationsPath() || path == startupPaths_.ownershipPath())
            behindLink.append(path);
        }
        if (prefix == path || !S_ISDIR(st.st_mode)) break;
        const int next = ::openat(fd, name.constData(),
                                  O_PATH | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
        ::close(fd);
        fd = next;
      }
      if (fd >= 0) ::close(fd);
    }
    return stamp;
  };
  const auto stamp = sample();
  if (activationBackend_ && stamp != startupStamp_) {
    startupStamp_ = stamp;
    retryDeadline_ = QDeadlineTimer(2000);
  }
  if (!activationBackend_ || retryDeadline_.hasExpired()) {
    // The publisher retains duplicated directory leases too. Drop both
    // sides before probing the new session or opening any replacement.
    authority_.reset();
    activationBackend_.reset();
    unsupportedRuntime_ = false;
    // One metadata-only inventory per attempt. This is evidence for a later
    // move, never permission to initialize through the link.
    for (const auto &path : std::as_const(behindLink)) {
      struct stat info {};
      if (::lstat(QFile::encodeName(path).constData(), &info) == 0)
        seenPaths_.insert(path);
    }
    auto attempt = startupFactory_(seenPaths_);
    activationBackend_ = std::move(attempt.backend);
    Q_ASSERT(activationBackend_);
    if (!attempt.authority) {
      if (attempt.contextIssue == RuntimeContextIssue::SafeMode)
        startupUnavailable(QStringLiteral("Unavailable"),
                           QStringLiteral("Hyprland is in safe mode. Sign out and sign in again."));
      else if (attempt.contextIssue == RuntimeContextIssue::Configuration)
        startupUnavailable(QStringLiteral("Unavailable"),
                           QStringLiteral("Cannot match Hyprland's configuration option or folder "
                                          "to the default hyprland.lua. Start Hyprland without that override."));
      else
        startupUnavailable(QStringLiteral("RuntimeUnavailable"),
                           QStringLiteral("Hyprland did not return a usable version."));
    } else if (!link.isEmpty()) {
      startupUnavailable(QStringLiteral("Unavailable"),
                         QStringLiteral("%1 is a symbolic link. Use a real folder.").arg(link));
    } else if (!missing.isEmpty()) {
      AuthoritySnapshot unavailable;
      unavailable.applyState = QStringLiteral("failed");
      acceptState(unavailable, {}, false, QStringLiteral("Unavailable"),
                  missingPathMessage(startupPaths_, missing));
    } else {
      QString error;
      if (!initializeAuthority(std::move(attempt.authority), error))
        startupUnavailable(QStringLiteral("Unavailable"), error);
    }
    if (available()) {
      startupFactory_ = {};
      return;
    }
    // Take the baseline after our own writes, including lease creation.
    startupStamp_ = sample();
    retryDeadline_ = QDeadlineTimer(startupDelayMs_);
    startupDelayMs_ = std::min(30000, startupDelayMs_ * 2);
  }
  QTimer::singleShot(500, Qt::PreciseTimer, this, &CompositorService::retryStartup);
}

bool CompositorService::initializeAuthority(
    std::unique_ptr<ConfigurationAuthority> authority, QString &error) {
  if (authority_) {
    error = QStringLiteral("The compositor authority was already initialized");
    return false;
  }
  if (!authority) {
    error = QStringLiteral("No compositor authority was provided");
    return false;
  }

  authority_ = std::move(authority);
  const auto initialized = authority_->initialize();
  if (!initialized.success || !initialized.snapshot.available) {
    startupUnavailable(initialized.errorCode, initialized.errorMessage);
    return true;
  }

  BackendResult startup;
  auto filesystem = authority_->duplicateActivationFilesystemContext();
  if (!filesystem.success) {
    startup = {
        .success = false,
        .errorCode = filesystem.errorCode,
        .errorMessage = filesystem.errorMessage,
        .status = activationBackend_->status(),
    };
  } else {
    ActivationFilesystemContext context;
    if (filesystem.context.has_value()) {
      context = std::move(*filesystem.context);
    }
    startup = activationBackend_->bindFilesystemContext(std::move(context));
    if (startup.success) {
      startup = activationBackend_->reconcileStartup(
          initialized.snapshot.generationDigest);
    }
  }
  if (startup.success && startupFactory_
      && initialized.snapshot.loadState != QStringLiteral("missing-generation")
      && authorityBoundManagement(initialized.snapshot, startup.status).state == ManagementState::Conflict) {
    startup.success = false;
    startup.errorCode = QStringLiteral("EntrypointChanged");
    startup.errorMessage = QStringLiteral("Check hyprland.lua and the current managed generation.");
  }
  if (!startup.success) {
    auto unavailable = initialized.snapshot;
    unavailable.available = false;
    unavailable.writable = false;
    unavailable.loadState = QStringLiteral("unavailable");
    unavailable.applyState = QStringLiteral("failed");
    auto conflict = startup.status;
    conflict.state = ManagementState::Conflict;
    if (!conflict.entrypointProblem.isEmpty())
      startup.errorMessage = conflict.entrypointProblem;
    acceptState(unavailable, conflict, false,
                boundedErrorCode(startup.errorCode, QStringLiteral("RecoveryFailed")),
                withAdvice(startup.errorMessage.isEmpty()
                               ? QStringLiteral("Compositor startup could not be verified.")
                               : startup.errorMessage,
                           QStringLiteral("Check your Hyprland configuration. Startup will retry.")));
  } else {
    const bool staged = initialized.snapshot.stagedRevision != 0
                        && startup.status.state == ManagementState::Managed;
    const auto observed = activationBackend_->sessionConfiguration(staged ? 1000 : 250);
    // An inventory-compatible compositor can still lack support for our Lua
    // catalog. Keep Settings from offering takeover or saving unusable drafts.
    unsupportedRuntime_ = observed.errorCode == QStringLiteral("UnsupportedVersion");
    sessionObservation_ = {};
    if (staged) observeStagedSession(observed);
    acceptState(authority_->snapshot(), startup.status);
  }
  if (!available()) return true;
  configureManagementMonitoring();
  sharedVisualSource_->start();
  scheduleSharedVisualReconcile();
  return true;
}

bool CompositorService::available() const { return snapshot_.available; }

bool CompositorService::writable() const {
  return snapshot_.available && snapshot_.writable;
}

qulonglong CompositorService::revision() const {
  return snapshot_.available ? snapshot_.revision : 0;
}

QString CompositorService::loadState() const {
  const auto &current = snapshot_.sessionConfigurationState == "observed-at-startup"
      ? snapshot_.stagedGenerationDigest : snapshot_.generationDigest;
  if (snapshot_.available && snapshot_.writable && !failedCloseGeneration_.isEmpty()
      && failedCloseGeneration_ == current)
    return QStringLiteral("shortcut-update-failed");
  return snapshot_.loadState;
}

QString CompositorService::managementState() const {
  return managementStateName(management_.state);
}

QString CompositorService::entrypointDigest() const {
  return management_.entrypointDigest;
}

QString CompositorService::catalogDigest() const {
  return snapshot_.catalogDigest;
}

QString CompositorService::actionCatalogDigest() const {
  return snapshot_.actionCatalogDigest;
}

qulonglong CompositorService::appliedRevision() const {
  return snapshot_.appliedRevision;
}

QString CompositorService::applyState() const { return snapshot_.applyState; }

QString CompositorService::requiredActivation() const {
  return requiredActivationName(snapshot_.requiredActivation);
}

QString CompositorService::generationDigest() const {
  return snapshot_.generationDigest;
}

qulonglong CompositorService::stagedRevision() const { return snapshot_.stagedRevision; }
QString CompositorService::stagedGenerationDigest() const { return snapshot_.stagedGenerationDigest; }
QString CompositorService::sessionConfigurationState() const { return snapshot_.sessionConfigurationState; }

QByteArray CompositorService::currentManagedModule(
    const char *name, const QString &observedNonce) const {
  // A software upgrade alone cannot qualify a previously rendered generation.
  // Read only the currently owned generation, through the authority's existing
  // directory descriptors. Never adopt, rewrite or reload for this query.
  if (!authority_ || !snapshot_.available || snapshot_.generationDigest.isEmpty()
      || snapshot_.sessionConfigurationState != (observedNonce.isEmpty()
          ? "verified-reload" : "observed-at-startup")) return {};
  const auto management = activationBackend_->status();
  if (management.state != ManagementState::Managed
      || management.managedGeneration != snapshot_.generationDigest
      || !QRegularExpression("^[a-f0-9]{32}$").match(management.managedNonce).hasMatch()) return {};
  const auto &nonce = observedNonce.isEmpty() ? management.managedNonce : observedNonce;
  if (!observedNonce.isEmpty() && !QRegularExpression("^[a-f0-9]{64}$").match(nonce).hasMatch())
    return {};
  auto filesystem = authority_->duplicateActivationFilesystemContext();
  if (!filesystem.success || !filesystem.context || !filesystem.context->complete()) return {};
  const int generation = ::openat(filesystem.context->generationsDirectoryFd,
      nonce.toUtf8().constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
  if (generation < 0) return {};
  const int modules = ::openat(generation, "modules", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
  ::close(generation);
  if (modules < 0) return {};
  const int descriptor = ::openat(modules, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
  ::close(modules);
  if (descriptor < 0) return {};
  struct stat info{};
  if (::fstat(descriptor, &info) != 0 || !S_ISREG(info.st_mode) || info.st_size > 1024 * 1024) {
    ::close(descriptor); return {};
  }
  QFile file;
  if (!file.open(descriptor, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
    ::close(descriptor); return {};
  }
  const auto bytes = file.read(1024 * 1024 + 1);
  return bytes.size() == info.st_size ? bytes : QByteArray{};
}

bool CompositorService::wallpaperTransitionRulesReady() const {
  return currentManagedModule("60-rules.lua").contains(wallpaperTransitionLayerRules);
}

void CompositorService::deferSessionQuery() {
  sessionObservation_.retry.setRemainingTime(sessionObservation_.delayMs);
  sessionObservation_.delayMs = std::min(60000, sessionObservation_.delayMs * 2);
}

void CompositorService::observeStagedSession(
    const SessionConfigurationObservation &session) {
  if (!session.conclusive()) {
    deferSessionQuery();
    return;
  }
  authority_->observeSessionConfiguration(session);
  sessionObservation_ = {.instanceDirectory = session.instanceDirectory,
                         .peerPid = session.peerPid,
                         .processStartTime = session.processStartTime,
                         .retry = QDeadlineTimer(QDeadlineTimer::Forever)};
}

void CompositorService::upgradeDefaultCloseShortcut(
    const SessionConfigurationObservation *retry) {
  if (sessionObservation_.retryShortcut
      && !sessionObservation_.retry.hasExpired()) return;
  sessionObservation_.retryShortcut = false;
  // Defaults are rendered into immutable generations. An old editor also
  // wrote unchanged defaults as overrides. Require exact record provenance
  // from the verified authority before treating such a line as inherited.
  const bool observed = snapshot_.sessionConfigurationState == "observed-at-startup";
  const auto generation = observed ? snapshot_.stagedGenerationDigest : snapshot_.generationDigest;
  if (generation.isEmpty() || checkedCloseGeneration_ == generation || !snapshot_.writable
      || snapshot_.applyState != QStringLiteral("current")
      || (observed ? snapshot_.stagedRevision != snapshot_.revision
                   : snapshot_.stagedRevision != 0 || snapshot_.sessionConfigurationState != "verified-reload")
      || !activationBackend_->canSatisfy(ActivationRequirement::Reload)) return;

  // A next-login generation has its own modules. Use it only after the
  // authority has matched the compositor's startup marker to its journal.
  SessionConfigurationObservation session;
  if (observed) {
    session = retry ? *retry : activationBackend_->sessionConfiguration();
    if (!retry) observeStagedSession(session);
    if (!session.conclusive()) {
      sessionObservation_.retryShortcut = true;
      return;
    }
    const auto confirmed = authority_->snapshot();
    if (confirmed != snapshot_) {
      acceptState(confirmed, activationBackend_->status());
      return;
    }
    if (!session.loadedAtStartup) return;
  }
  const auto bytes = currentManagedModule("70-keybinds.lua", session.selectedNonce);
  if (bytes.isEmpty()) return;
  checkedCloseGeneration_ = generation;
  const auto defaults = bytes.indexOf("-- Shipped HyprShelld defaults (managed baseline)\n");
  const auto overrides = bytes.indexOf("\n-- Persisted user overrides, disabled defaults, and custom shortcuts\n");
  const auto legacy = bytes.indexOf("\nhl.bind(\"SUPER + q\", hl.dsp.window.kill(), "
                                    "{description = \"Close the focused window\"})\n");
  if (defaults < 0 || overrides <= defaults || legacy <= defaults
      || (legacy >= overrides && !snapshot_.storedLegacyCloseDefault)) return;

  // Re-render the exact applied revision through the normal checked
  // transaction. Never rewrite generated Lua or publish a user override.
  QString error;
  if (!sharedVisualActivationAllowed(snapshot_.desiredState, error)) return;
  const auto failed = [this, &generation](const QString &code) {
    if (failedCloseGeneration_ == generation) return;
    failedCloseGeneration_ = generation;
    publishProperties({{QStringLiteral("LoadState"), loadState()}});
    qWarning() << "Could not refresh the default close shortcut:" << code;
  };
  // This read-only check may time out at sign-in. A failed preflight must
  // not consume the one reload attempt. Startup sessions were checked above.
  if (!observed) {
    session = activationBackend_->sessionConfiguration();
    if (!session.success) {
      checkedCloseGeneration_.clear();
      deferSessionQuery();
      sessionObservation_.retryShortcut = true;
      return failed(session.errorCode);
    }
  }
  const auto nonce = activationNonce();
  if (!authority_->beginCloseShortcutUpdate(generation, nonce))
    return failed(QStringLiteral("UpdateAlreadyAttemptedOrUnavailable"));
  const auto now = QDateTime::currentDateTimeUtc();
  const auto completion = completePrepared(
      observed ? authority_->prepareAvailableApply(snapshot_.revision, nonce, now, session.instanceSignature)
               : authority_->prepareApply(snapshot_.revision, nonce, now),
      false, {}, ActivationRequirement::Reload, generation);
  if (completion.snapshot.available || completion.snapshot.applyState == QStringLiteral("failed"))
    acceptCompletion(completion);
  if (!completion.success)
    failed(completion.errorCode);
}

QString CompositorService::displayConfirmationState() const {
  return displayConfirmationState_;
}

qulonglong CompositorService::displayConfirmationRevision() const {
  return displayConfirmation_
          && displayConfirmationState_ == QStringLiteral("awaiting-confirmation")
      ? displayConfirmation_->previewRevision : 0;
}

qulonglong CompositorService::displayConfirmationDeadlineMs() const {
  return displayConfirmation_
          && displayConfirmationState_ == QStringLiteral("awaiting-confirmation")
      ? displayConfirmation_->deadlineMs : 0;
}

QString CompositorService::displayConfirmationGeneration() const {
  return displayConfirmation_
          && displayConfirmationState_ == QStringLiteral("awaiting-confirmation")
      ? displayConfirmation_->generation : QString();
}

QString CompositorService::sharedBorderSyncState() const {
  return sharedBorderSyncState_;
}

qulonglong CompositorService::sharedBorderSourceRevision() const {
  return sharedBorderSourceRevision_;
}

QString CompositorService::sharedBorderSyncError() const {
  return sharedBorderSyncError_;
}

QString CompositorService::sharedSpacingSyncState() const {
  return sharedSpacingSyncState_;
}

qulonglong CompositorService::sharedSpacingSourceRevision() const {
  return sharedSpacingSourceRevision_;
}

QString CompositorService::sharedSpacingSyncError() const {
  return sharedSpacingSyncError_;
}

QByteArray
CompositorService::GetSnapshot(qulonglong &snapshotRevision,
                               QString &snapshotCatalogDigest,
                               QString &snapshotActionCatalogDigest) const {
  if (!snapshot_.available) {
    snapshotRevision = 0;
    snapshotCatalogDigest.clear();
    snapshotActionCatalogDigest.clear();
    reportError(QStringLiteral("Unavailable"),
                QStringLiteral("Compositor configuration is unavailable"));
    return {};
  }
  snapshotRevision = snapshot_.revision;
  snapshotCatalogDigest = snapshot_.catalogDigest;
  snapshotActionCatalogDigest = snapshot_.actionCatalogDigest;
  return snapshot_.desiredState;
}

QByteArray CompositorService::GetOptionCatalog(
    QString &optionCatalogDigest
) const {
  optionCatalogDigest.clear();
  if (!snapshot_.available || !authority_) {
    reportError(QStringLiteral("Unavailable"),
                QStringLiteral("Compositor configuration is unavailable"));
    return {};
  }

  const auto catalog = authority_->optionCatalog();
  if (catalog.isEmpty() || catalog.size() > Hyprland::maximumCatalogBytes) {
    reportError(
        QStringLiteral("Unavailable"),
        QStringLiteral("The compositor option catalog is unavailable"));
    return {};
  }
  const auto digest = QString::fromLatin1(
      QCryptographicHash::hash(catalog, QCryptographicHash::Sha256).toHex());
  if (digest != snapshot_.catalogDigest) {
    reportError(
        QStringLiteral("Unavailable"),
        QStringLiteral("The compositor option catalog is unavailable"));
    return {};
  }

  optionCatalogDigest = snapshot_.catalogDigest;
  return catalog;
}

QByteArray CompositorService::GetActionCatalog(
    QString &actionCatalogDigest,
    QByteArray &configSchema,
    QString &configSchemaDigest
) const {
  actionCatalogDigest.clear();
  configSchema.clear();
  configSchemaDigest.clear();
  if (!snapshot_.available || !authority_) {
    reportError(QStringLiteral("Unavailable"),
                QStringLiteral("Compositor configuration is unavailable"));
    return {};
  }

  const auto catalog = authority_->actionCatalog();
  const auto retainedSchema = authority_->configSchema();
  if (catalog.isEmpty()
      || catalog.size() > Hyprland::maximumActionCatalogBytes
      || retainedSchema.isEmpty()
      || retainedSchema.size() > Hyprland::maximumActionSchemaBytes) {
    reportError(
        QStringLiteral("Unavailable"),
        QStringLiteral("The compositor action authority is unavailable"));
    return {};
  }

  const auto parsed = Hyprland::parseActionCatalog(catalog, retainedSchema);
  const auto retainedSchemaDigest = QString::fromLatin1(
      QCryptographicHash::hash(
          retainedSchema, QCryptographicHash::Sha256
      ).toHex()
  );
  if (!parsed
      || Hyprland::canonicalActionCatalogJson(*parsed.value) != catalog
      || parsed.value->digest != snapshot_.actionCatalogDigest
      || parsed.value->configSchemaDigest != retainedSchemaDigest
      || parsed.value->configSchemaDocument != retainedSchema) {
    reportError(
        QStringLiteral("Unavailable"),
        QStringLiteral("The compositor action authority is unavailable"));
    return {};
  }

  actionCatalogDigest = snapshot_.actionCatalogDigest;
  configSchema = retainedSchema;
  configSchemaDigest = retainedSchemaDigest;
  return catalog;
}

qulonglong
CompositorService::ReplaceSnapshot(const qulonglong expectedRevision,
                                   const QString &expectedCatalogDigest,
                                   const QString &expectedActionCatalogDigest,
                                   const QByteArray &candidateSnapshot) {
  // The current token and the immediately preceding token are delegated for
  // Replace. The authority distinguishes an exact lost-response retry from a
  // conflicting candidate. Other mutating methods require only the current
  // revision at this D-Bus boundary.
  const auto immediatelyPrecedesCurrent =
      snapshot_.revision > 0 && expectedRevision == snapshot_.revision - 1;
  const auto finishReplace = [this](AuthorityResult result) {
    if (!result.success) {
      // Most rejected candidates leave the current authority tuple intact.
      // A post-publication durability failure instead marks that authority
      // unavailable; publish the fail-closed tuple before returning so a
      // client cannot continue from the stale writable revision.
      if (result.snapshot.available ||
          result.snapshot.applyState == QStringLiteral("failed")) {
        acceptState(result.snapshot, activationBackend_->status());
      }
      reportError(
          boundedErrorCode(result.errorCode,
                           QStringLiteral("PersistenceFailed")),
          result.errorMessage);
      return revision();
    }
    acceptState(result.snapshot, activationBackend_->status());
    return revision();
  };

  // An immediately preceding token cannot mutate authority state. Delegate it
  // before policy and display-preview gates so a later policy projection or an
  // active confirmation cannot retroactively invalidate an exact committed
  // lost-response retry. The transaction returns StaleRevision for any other
  // candidate at that token.
  if (immediatelyPrecedesCurrent) {
    if (!checkMutationCatalogAuthority(
            expectedCatalogDigest, expectedActionCatalogDigest, false
        )) {
      return revision();
    }
    return finishReplace(
        authority_->replaceSnapshot(expectedRevision, candidateSnapshot));
  }

  if (!checkNoDisplayConfirmation()) return revision();
  if (!checkMutationCatalogAuthority(
          expectedCatalogDigest, expectedActionCatalogDigest, true
      )) {
    return revision();
  }
  if (expectedRevision != snapshot_.revision) {
    reportError(
        QStringLiteral("StaleRevision"),
        QStringLiteral("Compositor configuration changed; read it again"));
    return revision();
  }
  QString controlledError;
  if (!sharedVisualReplacementAllowed(candidateSnapshot, controlledError)) {
    reportError(
        QStringLiteral("ControlledByHyprShelld"),
        controlledError.isEmpty()
            ? QStringLiteral(
                  "Shared window geometry is controlled by shared visual settings"
              )
            : controlledError
    );
    return revision();
  }
  return finishReplace(
      authority_->replaceSnapshot(expectedRevision, candidateSnapshot));
}

qulonglong CompositorService::Apply(const qulonglong expectedRevision,
                                    const QString &expectedCatalogDigest,
                                    const QString &expectedActionCatalogDigest,
                                    QString &appliedGenerationDigest) {
  appliedGenerationDigest = snapshot_.generationDigest;
  if (!checkNoDisplayConfirmation()) return appliedRevision();
  if (!checkMutationAuthority(expectedRevision, expectedCatalogDigest,
                              expectedActionCatalogDigest)) {
    return appliedRevision();
  }
  QString controlledError;
  if (!sharedVisualActivationAllowed(snapshot_.desiredState,
                                     controlledError)) {
    reportError(
        QStringLiteral("ControlledByHyprShelld"),
        controlledError.isEmpty()
            ? QStringLiteral(
                  "Shared window geometry is controlled by shared visual settings"
              )
            : controlledError
    );
    return appliedRevision();
  }

  const auto liveManagement = activationBackend_->status();
  if (liveManagement != management_) {
    acceptState(snapshot_, liveManagement);
  }
  if (management_.state == ManagementState::Unmanaged) {
    reportError(
        QStringLiteral("AdoptionRequired"),
        QStringLiteral("Explicit compositor entrypoint adoption is required"));
    return appliedRevision();
  }
  if (management_.state != ManagementState::Managed) {
    reportError(QStringLiteral("EntrypointChanged"),
                QStringLiteral("The managed compositor entrypoint changed"));
    return appliedRevision();
  }
  if (!snapshot_.requiredActivation.has_value() ||
      *snapshot_.requiredActivation == ActivationRequirement::None) {
    if (snapshot_.applyState == QStringLiteral("current") &&
        !snapshot_.generationDigest.isEmpty()) {
      const auto safetyErrors =
          authority_->currentActivationSafetyErrors();
      if (!safetyErrors.isEmpty()) {
        reportError(
            QStringLiteral("VerificationFailed"),
            safetyErrors.constFirst().message
        );
        return appliedRevision();
      }
      return appliedRevision();
    }
    reportError(QStringLiteral("VerificationFailed"),
                QStringLiteral("The applied compositor tuple is inconsistent"));
    return appliedRevision();
  }
  if (!activationBackend_->canSatisfy(ActivationRequirement::Reload)) {
    reportError(
        QStringLiteral("ActivationRequired"),
        QStringLiteral("The required live activation cannot be confirmed"));
    return appliedRevision();
  }

  auto completion = completePrepared(
      prepareSessionApply(expectedRevision),
      false, {}, ActivationRequirement::Reload);
  if (!completion.success) {
    if (completion.snapshot.available ||
        completion.snapshot.applyState == QStringLiteral("failed")) {
      acceptCompletion(completion);
    }
    reportError(completion.errorCode, completion.errorMessage);
    return appliedRevision();
  }
  acceptCompletion(completion);
  appliedGenerationDigest = snapshot_.generationDigest;
  return appliedRevision();
}

qulonglong CompositorService::Recover(
    const qulonglong expectedRevision, const QString &expectedCatalogDigest,
    const QString &expectedActionCatalogDigest,
    qulonglong &recoveredAppliedRevision, QString &recoveredGenerationDigest) {
  recoveredAppliedRevision = appliedRevision();
  recoveredGenerationDigest = snapshot_.generationDigest;
  if (!checkNoDisplayConfirmation()) return revision();
  if (!checkMutationAuthority(expectedRevision, expectedCatalogDigest,
                              expectedActionCatalogDigest)) {
    return revision();
  }

  const auto liveManagement = activationBackend_->status();
  if (liveManagement != management_) {
    acceptState(snapshot_, liveManagement);
  }
  if (management_.state == ManagementState::Unmanaged) {
    reportError(
        QStringLiteral("AdoptionRequired"),
        QStringLiteral("Recovery cannot adopt an unmanaged entrypoint"));
    return revision();
  }
  if (management_.state != ManagementState::Managed) {
    reportError(QStringLiteral("EntrypointChanged"),
                QStringLiteral("The managed compositor entrypoint changed"));
    return revision();
  }
  auto completion = completePrepared(
      authority_->prepareRecovery(expectedRevision, activationNonce(),
                                  QDateTime::currentDateTimeUtc()),
      false);
  if (!completion.success) {
    if (completion.snapshot.available ||
        completion.snapshot.applyState == QStringLiteral("failed")) {
      acceptCompletion(completion);
    }
    const auto recoveryCode =
        completion.errorCode == QStringLiteral("ApplyFailed")
            ? QStringLiteral("RecoveryFailed")
            : boundedErrorCode(completion.errorCode,
                               QStringLiteral("RecoveryFailed"));
    reportError(recoveryCode, completion.errorMessage);
    return revision();
  }
  acceptCompletion(completion);
  recoveredAppliedRevision = appliedRevision();
  recoveredGenerationDigest = snapshot_.generationDigest;
  return revision();
}

qulonglong CompositorService::ResolveMissingConfiguration(
    const qulonglong expectedRevision, const bool restoreLastGood) {
  if (!checkNoDisplayConfirmation()) return revision();
  if (!authority_ || !available() ||
      snapshot_.loadState != QStringLiteral("missing-generation")) {
    reportError(QStringLiteral("RecoveryUnavailable"),
                QStringLiteral("No missing configuration to recover"));
    return revision();
  }
  const auto live = activationBackend_->status();
  if (live != management_ || live.state != ManagementState::Unmanaged) {
    acceptState(snapshot_, live);
    reportError(QStringLiteral("EntrypointChanged"),
                QStringLiteral("The compositor entrypoint changed. Refresh and try again."));
    return revision();
  }
  const auto result = authority_->resolveMissingConfiguration(
      expectedRevision, restoreLastGood);
  acceptState(result.snapshot, activationBackend_->status());
  if (!result.success) {
    reportError(boundedErrorCode(result.errorCode, QStringLiteral("RecoveryFailed")),
                result.errorMessage);
  } else {
    scheduleSharedVisualReconcile();
  }
  return revision();
}

qulonglong CompositorService::AdoptManagedConfiguration(
    const qulonglong expectedRevision, const QString &expectedCatalogDigest,
    const QString &expectedActionCatalogDigest,
    const QString &expectedEntrypointDigest, QString &adoptedGenerationDigest,
    QString &adoptedEntrypointDigest) {
  adoptedGenerationDigest = snapshot_.generationDigest;
  adoptedEntrypointDigest = management_.entrypointDigest;
  if (!checkNoDisplayConfirmation()) return appliedRevision();
  if (!checkMutationAuthority(expectedRevision, expectedCatalogDigest,
                              expectedActionCatalogDigest)) {
    return appliedRevision();
  }
  QString controlledError;
  if (!sharedVisualActivationAllowed(snapshot_.desiredState,
                                     controlledError)) {
    reportError(
        QStringLiteral("ControlledByHyprShelld"),
        controlledError.isEmpty()
            ? QStringLiteral(
                  "Shared window geometry is controlled by shared visual settings"
              )
            : controlledError
    );
    return appliedRevision();
  }

  const auto liveManagement = activationBackend_->status();
  if (liveManagement != management_) {
    acceptState(snapshot_, liveManagement);
  }
  const auto expectationMatches =
      expectedEntrypointDigest.isEmpty()
          ? management_.entrypointKind == EntrypointKind::Absent
          : management_.entrypointKind == EntrypointKind::Regular &&
                management_.entrypointDigest == expectedEntrypointDigest;
  if (management_.state != ManagementState::Unmanaged || !expectationMatches) {
    reportError(
        QStringLiteral("EntrypointChanged"),
        QStringLiteral(
            "The compositor entrypoint does not match the adoption proof"));
    return appliedRevision();
  }
  if (!snapshot_.requiredActivation.has_value() ||
      *snapshot_.requiredActivation == ActivationRequirement::None ||
      !activationBackend_->canSatisfy(*snapshot_.requiredActivation)) {
    reportError(QStringLiteral("ActivationRequired"),
                QStringLiteral("Managed entrypoint adoption is unavailable"));
    return appliedRevision();
  }

  auto completion = completePrepared(
      authority_->prepareApply(expectedRevision, activationNonce(),
                               QDateTime::currentDateTimeUtc()),
      true, expectedEntrypointDigest, snapshot_.requiredActivation);
  if (!completion.success) {
    if (completion.snapshot.available ||
        completion.snapshot.applyState == QStringLiteral("failed")) {
      acceptCompletion(completion);
    }
    reportError(completion.errorCode, completion.errorMessage);
    return appliedRevision();
  }
  acceptCompletion(completion);
  adoptedGenerationDigest = snapshot_.generationDigest;
  adoptedEntrypointDigest = management_.entrypointDigest;
  return appliedRevision();
}

QByteArray CompositorService::GetConnectedDisplays(
    qulonglong &observedAtMs
) {
  observedAtMs = 0;
  if (displayConfirmation_
      && displayConfirmationState_ == QStringLiteral("awaiting-confirmation")) {
    observedAtMs = displayConfirmation_->cachedTopologyObservedAtMs;
    return displayConfirmation_->cachedTopologyDocument;
  }
  if (displayConfirmation_) {
    reportError(
        QStringLiteral("Unavailable"),
        QStringLiteral("Display discovery is unavailable during reconciliation")
    );
    return {};
  }
  if (!snapshot_.available || !authority_) {
    reportError(QStringLiteral("Unavailable"),
                QStringLiteral("Compositor configuration is unavailable"));
    return {};
  }
  const auto connected = activationBackend_->connectedDisplays();
  if (!connected.success || !connected.topology) {
    reportError(
        boundedErrorCode(connected.errorCode,
                         QStringLiteral("RuntimeUnavailable")),
        connected.errorMessage
    );
    return {};
  }
  observedAtMs = static_cast<qulonglong>(
      QDateTime::currentMSecsSinceEpoch()
  );
  return connected.topology->document;
}

QByteArray CompositorService::GetConnectedInputDevices(
    qulonglong &observedAtMs
) {
  observedAtMs = 0;
  if (displayConfirmation_
      || displayConfirmationState_ == QStringLiteral("committing")) {
    reportError(
        QStringLiteral("Unavailable"),
        QStringLiteral(
            "Input-device discovery is unavailable during display reconciliation"
        )
    );
    return {};
  }

  if (!activationBackend_) return {};
  const auto connected = activationBackend_->connectedInputDevices(
      inputDeviceInventoryEpoch_
  );
  if (!connected.success || !connected.inventory) {
    reportError(
        boundedErrorCode(connected.errorCode,
                         QStringLiteral("RuntimeUnavailable")),
        connected.errorMessage
    );
    return {};
  }

  observedAtMs = static_cast<qulonglong>(
      QDateTime::currentMSecsSinceEpoch()
  );
  return connected.inventory->document;
}

qulonglong CompositorService::PreviewDisplayConfiguration(
    const qulonglong expectedRevision,
    const QString &expectedCatalogDigest,
    const QString &expectedActionCatalogDigest,
    const QByteArray &profileBytes,
    const uint timeoutSeconds,
    QString &confirmationToken,
    qulonglong &deadlineMs,
    QString &previewGenerationDigest
) {
  confirmationToken.clear();
  deadlineMs = 0;
  previewGenerationDigest.clear();
  if (!checkNoDisplayConfirmation()) return revision();
  if (timeoutSeconds < 10 || timeoutSeconds > 30) {
    reportError(QStringLiteral("InvalidDisplayProfile"),
                QStringLiteral("Display confirmation must last 10 to 30 seconds"));
    return revision();
  }
  const auto owner = callerIdentity();
  if (owner.isEmpty()) {
    reportError(QStringLiteral("InvalidCaller"),
                QStringLiteral("The display preview caller is unavailable"));
    return revision();
  }
  if (!checkMutationAuthority(expectedRevision, expectedCatalogDigest,
                              expectedActionCatalogDigest)) {
    return revision();
  }

  const auto liveManagement = activationBackend_->status();
  if (liveManagement != management_) acceptState(snapshot_, liveManagement);
  if (snapshot_.stagedRevision != 0 && management_.state == ManagementState::Managed) {
    // A cached observation informs Settings, never a display transaction.
    const auto session = activationBackend_->sessionConfiguration();
    observeStagedSession(session);
    if (!session.conclusive()) {
      reportError(QStringLiteral("VerificationFailed"),
                  QStringLiteral("Cannot verify the current managed display baseline"));
      return revision();
    }
    const auto confirmed = authority_->snapshot();
    if (confirmed != snapshot_) acceptState(confirmed, liveManagement);
  }
  const auto exactBaseline = management_.state == ManagementState::Managed
      && snapshot_.applyState == QStringLiteral("current")
      && snapshot_.revision == snapshot_.appliedRevision
      && !snapshot_.generationDigest.isEmpty()
      && !snapshot_.requiredActivation.has_value();
  if (!exactBaseline) {
    reportError(
        QStringLiteral("DisplayScopeConflict"),
        QStringLiteral(
            "A display preview requires the exact current managed baseline"
        )
    );
    return revision();
  }
  const auto profile = Hyprland::parseDisplayProfile(
      QByteArrayView(profileBytes)
  );
  if (!profile) {
    reportError(QStringLiteral("InvalidDisplayProfile"),
                QStringLiteral("The display profile is invalid or non-canonical"));
    return revision();
  }
  const auto beforeTopology = activationBackend_->connectedDisplays();
  if (!beforeTopology.success || !beforeTopology.topology
      || beforeTopology.runtimeIdentity.isEmpty()) {
    reportError(
        boundedErrorCode(beforeTopology.errorCode,
                         QStringLiteral("RuntimeUnavailable")),
        beforeTopology.errorMessage
    );
    return revision();
  }
  const auto topologyErrors = Hyprland::validateDisplayProfileTopology(
      *profile.value, *beforeTopology.topology
  );
  if (!topologyErrors.isEmpty()) {
    reportError(QStringLiteral("DisplayTopologyChanged"),
                topologyErrors.front().message);
    return revision();
  }

  auto prepared = authority_->prepareDisplayApply(
      expectedRevision, *profile.value, *beforeTopology.topology,
      activationNonce(), QDateTime::currentDateTimeUtc()
  );
  QString verificationError;
  if (!prepared.success) {
    if (!prepared.snapshot.available
        || prepared.snapshot.applyState == QStringLiteral("failed")) {
      acceptUnreconciled(
          prepared.snapshot, activationBackend_->status()
      );
    } else if (prepared.snapshot != snapshot_) {
      acceptState(prepared.snapshot, activationBackend_->status());
    }
    reportError(
        boundedErrorCode(prepared.errorCode,
                         QStringLiteral("InvalidDisplayProfile")),
        prepared.errorMessage
    );
    return revision();
  }
  // A preview can fail before a client capability exists. Keep the same
  // receipt and closing protocol in that case, with no confirmable token.
  const auto cancelPreview = [this, &prepared](const ActivationResult &activation,
                                               QString &error) {
    if (!prepared.prepared) {
      acceptUnreconciled(prepared.snapshot, activationBackend_->status());
      return false;
    }
    DisplayConfirmation cleanup;
    cleanup.generation = prepared.prepared->id;
    cleanup.receipt = activation.receipt;
    cleanup.liveRolledBack = !activation.activationMayHaveOccurred;
    if (cleanup.liveRolledBack) cleanup.rolledBackStatus = activation.status;
    displayConfirmation_ = std::move(cleanup);
    return revertDisplayConfirmation(DisplayTerminalAction::Reverted, error);
  };
  if (!validatePreparedGeneration(prepared, verificationError)) {
    QString cleanupError;
    const auto aborted = cancelPreview({.status = activationBackend_->status()}, cleanupError);
    reportError(aborted ? QStringLiteral("VerificationFailed") : QStringLiteral("ApplyFailed"),
                cleanupError.isEmpty() ? verificationError : cleanupError);
    return revision();
  }
  const auto generation = *prepared.prepared;
  if (generation.requirement != ActivationRequirement::Reload
      || !activationBackend_->canSatisfy(generation.requirement)) {
    QString cleanupError;
    const auto aborted = cancelPreview({.status = activationBackend_->status()}, cleanupError);
    reportError(aborted ? QStringLiteral("ActivationRequired") : QStringLiteral("ApplyFailed"),
                aborted ? QStringLiteral("Display preview requires exact reload activation")
                        : cleanupError);
    return revision();
  }

  sessionObservation_.retry.setRemainingTime(0);
  auto activated = activationBackend_->activate(generation);
  if (!activated.success || !activated.activationMayHaveOccurred
      || activated.generation != generation.id
      || activated.confirmedRequirement != ActivationRequirement::Reload
      || activated.runtimeIdentity != beforeTopology.runtimeIdentity) {
    QString cleanupError;
    const auto restored = cancelPreview(activated, cleanupError);
    reportError(
        restored
            ? boundedErrorCode(activated.errorCode,
                               QStringLiteral("VerificationFailed"))
            : QStringLiteral("ApplyFailed"),
        restored && !activated.errorMessage.isEmpty()
            ? activated.errorMessage
            : !cleanupError.isEmpty()
                ? cleanupError
                : QStringLiteral("The display preview could not be safely activated")
    );
    return revision();
  }

  DisplayConfirmation confirmation{
      .owner = owner,
      .generation = generation.id,
      .runtimeIdentity = beforeTopology.runtimeIdentity,
      .topologyDigest = beforeTopology.topology->topologyDigest,
      .baseRevision = expectedRevision,
      .previewRevision = generation.revision,
      .receipt = activated.receipt,
      .profile = *profile.value,
  };
  Hyprland::ConnectedDisplayTopology provedTopology;
  if (!displayTopologyStillExact(
          confirmation, verificationError, -1, &provedTopology
      )) {
    QString cleanupError;
    const auto restored = cancelPreview(activated, cleanupError);
    reportError(
        restored ? QStringLiteral("DisplayTopologyChanged") : QStringLiteral("ApplyFailed"),
        restored ? verificationError
                 : !cleanupError.isEmpty()
                     ? cleanupError
                     : QStringLiteral("The unsafe preview could not be rolled back")
    );
    return revision();
  }
  confirmation.cachedTopologyDocument = provedTopology.document;
  confirmation.cachedTopologyObservedAtMs = static_cast<quint64>(
      QDateTime::currentMSecsSinceEpoch()
  );

  // The confirmation capability and both deadlines are created only after
  // target proof, fresh topology/realization proof, and receipt-bound target
  // verification all succeed.
  do {
    confirmation.token = displayConfirmationToken();
  } while (displayTerminal_
           && displayTerminal_->token == confirmation.token);
  confirmation.deadline = QDeadlineTimer(
      static_cast<qint64>(timeoutSeconds) * 1000, Qt::PreciseTimer
  );
  confirmation.deadlineMs = static_cast<quint64>(
      QDateTime::currentMSecsSinceEpoch()
      + static_cast<qint64>(timeoutSeconds) * 1000
  );
  displayTerminal_.reset();
  displayConfirmation_ = std::move(confirmation);
  displayConfirmationState_ = QStringLiteral("awaiting-confirmation");
  const auto installedToken = displayConfirmation_->token;
  if (owner != QStringLiteral("in-process")) {
    displayOwnerWatcher_ = std::make_unique<QDBusServiceWatcher>(
        owner, connection_, QDBusServiceWatcher::WatchForUnregistration, this
    );
    connect(
        displayOwnerWatcher_.get(),
        &QDBusServiceWatcher::serviceUnregistered, this,
        &CompositorService::handleDisplayOwnerLoss
    );
  }
  const auto remainingForOwner = displayDeadlineRemaining_(
      displayConfirmation_->deadline
  );
  if (remainingForOwner <= 0) {
    QString rollbackError;
    const auto reverted = revertDisplayConfirmation(
        DisplayTerminalAction::Expired, rollbackError
    );
    reportError(
        reverted ? QStringLiteral("ConfirmationExpired")
                 : QStringLiteral("ApplyFailed"),
        reverted || rollbackError.isEmpty()
            ? QStringLiteral("The display confirmation expired")
            : rollbackError
    );
    return revision();
  }
  const auto ownerStillPresent = displayOwnerStillPresent(
      owner,
      static_cast<int>(std::min<qint64>(
          remainingForOwner, displayOwnerProbeMaximumMilliseconds
      ))
  );
  const auto capabilityStillInstalled = displayConfirmation_
      && displayConfirmation_->token == installedToken
      && !displayConfirmation_->terminationStarted;
  if (!ownerStillPresent) {
    QString rollbackError;
    const auto reverted = capabilityStillInstalled
        ? revertDisplayConfirmation(
              DisplayTerminalAction::Reverted, rollbackError
          )
        : true;
    reportError(
        reverted ? QStringLiteral("InvalidCaller")
                 : QStringLiteral("ApplyFailed"),
        reverted
            ? QStringLiteral("The display preview caller disconnected")
            : rollbackError
    );
    return revision();
  }
  if (!capabilityStillInstalled) {
    const auto expired = displayTerminal_
        && displayTerminal_->token == installedToken
        && displayTerminal_->action == DisplayTerminalAction::Expired;
    reportError(
        expired ? QStringLiteral("ConfirmationExpired")
                : QStringLiteral("ApplyFailed"),
        expired
            ? QStringLiteral("The display confirmation expired")
            : QStringLiteral(
                  "The display preview ended during caller verification"
              )
    );
    return revision();
  }
  const auto remainingForTimer = displayDeadlineRemaining_(
      displayConfirmation_->deadline
  );
  if (remainingForTimer <= 0) {
    QString rollbackError;
    const auto reverted = revertDisplayConfirmation(
        DisplayTerminalAction::Expired, rollbackError
    );
    reportError(
        reverted ? QStringLiteral("ConfirmationExpired")
                 : QStringLiteral("ApplyFailed"),
        reverted || rollbackError.isEmpty()
            ? QStringLiteral("The display confirmation expired")
            : rollbackError
    );
    return revision();
  }
  displayConfirmationTimer_.start(
      static_cast<int>(std::min<qint64>(remainingForTimer, INT_MAX))
  );
  auto previewStatus = activated.status;
  acceptState(prepared.snapshot, previewStatus, true);

  confirmationToken = displayConfirmation_->token;
  deadlineMs = displayConfirmation_->deadlineMs;
  previewGenerationDigest = displayConfirmation_->generation;
  return displayConfirmation_->previewRevision;
}

QString CompositorService::GetPendingDisplayConfirmation(
    qulonglong &previewRevision,
    qulonglong &deadlineMs,
    QString &previewGenerationDigest
) {
  previewRevision = 0;
  deadlineMs = 0;
  previewGenerationDigest.clear();
  const auto owner = callerIdentity();
  if (!displayConfirmation_ || displayConfirmation_->terminationStarted
      || owner.isEmpty() || displayConfirmation_->owner != owner) {
    reportError(QStringLiteral("NoDisplayConfirmation"),
                QStringLiteral("No display confirmation is available"));
    return {};
  }
  previewRevision = displayConfirmation_->previewRevision;
  deadlineMs = displayConfirmation_->deadlineMs;
  previewGenerationDigest = displayConfirmation_->generation;
  return displayConfirmation_->token;
}

qulonglong CompositorService::ConfirmDisplayConfiguration(
    const QString &confirmationToken,
    QString &confirmedGenerationDigest
) {
  confirmedGenerationDigest.clear();
  const auto owner = callerIdentity();
  if (displayTerminal_ && displayTerminal_->token == confirmationToken
      && displayTerminal_->owner == owner
      && displayTerminal_->action == DisplayTerminalAction::Confirmed) {
    confirmedGenerationDigest = displayTerminal_->generation;
    return displayTerminal_->revision;
  }
  if (!displayConfirmation_ || owner.isEmpty()
      || displayConfirmation_->owner != owner
      || displayConfirmation_->token != confirmationToken) {
    reportError(QStringLiteral("NoDisplayConfirmation"),
                QStringLiteral("No matching display confirmation is available"));
    return revision();
  }
  if (displayConfirmation_->terminationStarted) {
    reportError(
        QStringLiteral("NoDisplayConfirmation"),
        QStringLiteral("The display preview is already being reverted")
    );
    return revision();
  }
  if (displayDeadlineRemaining_(displayConfirmation_->deadline) <= 0) {
    QString error;
    const auto reverted = revertDisplayConfirmation(
        DisplayTerminalAction::Expired, error
    );
    reportError(
        reverted ? QStringLiteral("ConfirmationExpired")
                 : QStringLiteral("ApplyFailed"),
        error.isEmpty() ? QStringLiteral("The display confirmation expired")
                        : error
    );
    return revision();
  }
  QString verificationError;
  const auto remainingForProof = displayDeadlineRemaining_(
      displayConfirmation_->deadline
  );
  if (remainingForProof <= 0) {
    QString error;
    const auto reverted = revertDisplayConfirmation(
        DisplayTerminalAction::Expired, error
    );
    reportError(
        reverted ? QStringLiteral("ConfirmationExpired")
                 : QStringLiteral("ApplyFailed"),
        error.isEmpty() ? QStringLiteral("The display confirmation expired")
                        : error
    );
    return revision();
  }
  const auto topologyIsExact =
      displayTopologyStillExact(
          *displayConfirmation_, verificationError,
          static_cast<int>(std::min<qint64>(remainingForProof, INT_MAX))
      );
  const auto remainingAfterProof = displayDeadlineRemaining_(
      displayConfirmation_->deadline
  );
  const auto expiredAfterProof = remainingAfterProof <= 0;
  if (!topologyIsExact || expiredAfterProof) {
    const auto failureMessage = expiredAfterProof
        ? QStringLiteral("The display confirmation expired")
        : verificationError;
    QString rollbackError;
    const auto reverted = revertDisplayConfirmation(
        expiredAfterProof ? DisplayTerminalAction::Expired
                          : DisplayTerminalAction::Reverted,
        rollbackError
    );
    reportError(
        !reverted ? QStringLiteral("ApplyFailed")
        : expiredAfterProof ? QStringLiteral("ConfirmationExpired")
                            : QStringLiteral("DisplayTopologyChanged"),
        !reverted && !rollbackError.isEmpty()
            ? rollbackError
            : !failureMessage.isEmpty() ? failureMessage : rollbackError
    );
    return revision();
  }

  // The synchronous topology proof can occupy the service thread, delaying
  // QDBusServiceWatcher's owner-loss delivery. Re-query the unique name after
  // proof and immediately before the one-way authority decision.
  const auto installedToken = displayConfirmation_->token;
  const auto ownerStillPresent = displayOwnerStillPresent(
      owner,
      static_cast<int>(std::min<qint64>(
          remainingAfterProof, displayOwnerProbeMaximumMilliseconds
      ))
  );
  const auto capabilityStillInstalled = displayConfirmation_
      && displayConfirmation_->token == installedToken
      && !displayConfirmation_->terminationStarted;
  if (!capabilityStillInstalled) {
    const auto expired = displayTerminal_
        && displayTerminal_->token == installedToken
        && displayTerminal_->action == DisplayTerminalAction::Expired;
    const auto cleanupFailed = displayConfirmation_
        && displayConfirmation_->token == installedToken
        && displayConfirmation_->terminationStarted;
    reportError(
        cleanupFailed ? QStringLiteral("ApplyFailed")
        : expired ? QStringLiteral("ConfirmationExpired")
                  : QStringLiteral("NoDisplayConfirmation"),
        cleanupFailed
            ? QStringLiteral(
                  "The display preview could not be safely reconciled"
              )
        : expired
            ? QStringLiteral("The display confirmation expired")
            : QStringLiteral("The display confirmation is no longer active")
    );
    return revision();
  }
  if (!ownerStillPresent) {
    QString rollbackError;
    const auto reverted = revertDisplayConfirmation(
        DisplayTerminalAction::Reverted, rollbackError
    );
    reportError(
        reverted ? QStringLiteral("NoDisplayConfirmation")
                 : QStringLiteral("ApplyFailed"),
        reverted
            ? QStringLiteral("The display preview caller disconnected")
            : rollbackError
    );
    return revision();
  }
  if (displayDeadlineRemaining_(displayConfirmation_->deadline) <= 0) {
    QString rollbackError;
    const auto reverted = revertDisplayConfirmation(
        DisplayTerminalAction::Expired, rollbackError
    );
    reportError(
        reverted ? QStringLiteral("ConfirmationExpired")
                 : QStringLiteral("ApplyFailed"),
        rollbackError.isEmpty()
            ? QStringLiteral("The display confirmation expired")
            : rollbackError
    );
    return revision();
  }

  const auto confirmation = *displayConfirmation_;
  auto committed = authority_->commitApply(confirmation.generation);
  const auto commitDecisionMayExist =
      committed.success || committed.commitDecisionMayExist
      || committed.commitDecisionDurable;
  if (commitDecisionMayExist) {
    // commitApply is the one-way authority boundary. Once it succeeds, or
    // even reports that its decision may be visible, startup reconciliation
    // owns the target. Revoke every rollback path before finalization: a
    // timer, owner-loss signal, late Revert call, or management poll must
    // never contradict a possibly committed N+1 decision.
    displayConfirmationTimer_.stop();
    clearDisplayOwnerWatch();
    displayConfirmation_.reset();
    displayConfirmationState_ = QStringLiteral("committing");
    publishDisplayProperties();
  }

  if (!committed.success) {
    QString rollbackError;
    bool reverted = true;
    if (!commitDecisionMayExist) {
      reverted = revertDisplayConfirmation(
          DisplayTerminalAction::Reverted, rollbackError
      );
    } else {
      displayConfirmationState_ = QStringLiteral("failed");
      acceptUnreconciled(committed.snapshot, management_);
    }
    reportError(
        QStringLiteral("ApplyFailed"),
        !reverted && !rollbackError.isEmpty()
            ? rollbackError
            : committed.errorMessage.isEmpty()
            ? QStringLiteral(
                  "The confirmed display generation requires startup reconciliation"
              )
            : committed.errorMessage
    );
    return revision();
  }
  const auto finalized = activationBackend_->finalizeCommitted(
      confirmation.receipt, confirmation.generation
  );
  if (!finalized.success
      || finalized.status.state != ManagementState::Managed
      || finalized.status.managedGeneration != confirmation.generation) {
    displayConfirmationState_ = QStringLiteral("failed");
    acceptUnreconciled(committed.snapshot, finalized.status);
    reportError(QStringLiteral("ApplyFailed"),
                finalized.errorMessage.isEmpty()
                    ? QStringLiteral("The confirmed display generation requires startup reconciliation")
                    : finalized.errorMessage);
    return revision();
  }

  displayConfirmationState_ = QStringLiteral("idle");
  displayTerminal_ = DisplayTerminal{
      .token = confirmation.token,
      .owner = confirmation.owner,
      .action = DisplayTerminalAction::Confirmed,
      .revision = committed.snapshot.revision,
      .generation = confirmation.generation,
  };
  acceptState(committed.snapshot, finalized.status, true);
  confirmedGenerationDigest = confirmation.generation;
  return committed.snapshot.revision;
}

qulonglong CompositorService::RevertDisplayConfiguration(
    const QString &confirmationToken
) {
  const auto owner = callerIdentity();
  if (displayTerminal_ && displayTerminal_->token == confirmationToken
      && displayTerminal_->owner == owner
      && displayTerminal_->action == DisplayTerminalAction::Reverted) {
    return displayTerminal_->revision;
  }
  if (!displayConfirmation_ || owner.isEmpty()
      || displayConfirmation_->owner != owner
      || displayConfirmation_->token != confirmationToken) {
    reportError(QStringLiteral("NoDisplayConfirmation"),
                QStringLiteral("No matching display confirmation is available"));
    return revision();
  }
  if (displayConfirmation_->terminationStarted) {
    reportError(QStringLiteral("NoDisplayConfirmation"),
                QStringLiteral("Display restoration is already in progress"));
    return revision();
  }
  QString error;
  if (!revertDisplayConfirmation(DisplayTerminalAction::Reverted, error)) {
    reportError(QStringLiteral("ApplyFailed"), error);
  }
  return revision();
}

void CompositorService::RetrySharedBorderSync() {
  forceSharedBorderRetry_ = true;
  if (failedGroupsShareOperation_) {
    clearFailedSharedSpacingAttempt();
    forceSharedSpacingRetry_ = true;
  }
  clearFailedSharedBorderAttempt();
  if (sharedVisualSource_) sharedVisualSource_->requestRefresh();
  scheduleSharedVisualReconcile();
}

void CompositorService::RetrySharedSpacingSync() {
  forceSharedSpacingRetry_ = true;
  if (failedGroupsShareOperation_) {
    clearFailedSharedBorderAttempt();
    forceSharedBorderRetry_ = true;
  }
  clearFailedSharedSpacingAttempt();
  if (sharedVisualSource_) sharedVisualSource_->requestRefresh();
  scheduleSharedVisualReconcile();
}

bool CompositorService::checkMutationAuthority(
    const qulonglong expectedRevision, const QString &expectedCatalogDigest,
    const QString &expectedActionCatalogDigest) const {
  if (!checkMutationCatalogAuthority(expectedCatalogDigest,
                                     expectedActionCatalogDigest, true)) {
    return false;
  }
  if (expectedRevision != snapshot_.revision) {
    reportError(
        QStringLiteral("StaleRevision"),
        QStringLiteral("Compositor configuration changed; read it again"));
    return false;
  }
  return true;
}

bool CompositorService::checkMutationCatalogAuthority(
    const QString &expectedCatalogDigest,
    const QString &expectedActionCatalogDigest,
    const bool requireWritable) const {
  if (!snapshot_.available || !authority_) {
    reportError(QStringLiteral("Unavailable"),
                QStringLiteral("Compositor configuration is unavailable"));
    return false;
  }
  if (requireWritable && !snapshot_.writable) {
    reportError(QStringLiteral("ReadOnly"),
                QStringLiteral("Compositor configuration is read-only"));
    return false;
  }
  if (expectedCatalogDigest != snapshot_.catalogDigest ||
      expectedActionCatalogDigest != snapshot_.actionCatalogDigest) {
    reportError(
        QStringLiteral("StaleCatalogDigest"),
        QStringLiteral("A compositor contract catalog changed; read it again"));
    return false;
  }
  return true;
}

bool CompositorService::hasDisplayConfirmation() const {
  return displayConfirmation_.has_value();
}

QString CompositorService::callerIdentity() const {
  if (!calledFromDBus()) return QStringLiteral("in-process");
  const auto service = message().service();
  return service.startsWith(QLatin1Char(':')) ? service : QString();
}

bool CompositorService::displayOwnerStillPresent(
    const QString &owner,
    const int maximumWaitMilliseconds
) const {
  if (owner.isEmpty() || maximumWaitMilliseconds <= 0) return false;
  const auto boundedWait = std::min(
      maximumWaitMilliseconds, displayOwnerProbeMaximumMilliseconds
  );
  if (displayOwnerPresent_) {
    try {
      return displayOwnerPresent_(owner, boundedWait);
    } catch (...) {
      return false;
    }
  }
  if (owner == QStringLiteral("in-process")) return true;
  auto request = QDBusMessage::createMethodCall(
      QStringLiteral("org.freedesktop.DBus"),
      QStringLiteral("/org/freedesktop/DBus"),
      QStringLiteral("org.freedesktop.DBus"),
      QStringLiteral("NameHasOwner")
  );
  request.setArguments({owner});
  const QDBusReply<bool> reply(
      connection_.call(request, QDBus::Block, boundedWait)
  );
  return reply.isValid() && reply.value();
}

bool CompositorService::checkNoDisplayConfirmation() {
  if (!hasDisplayConfirmation()) return true;
  reportError(QStringLiteral("ConfirmationPending"),
              QStringLiteral("A display confirmation is pending"));
  return false;
}

bool CompositorService::validatePreparedGeneration(
    const AuthorityResult &prepared,
    QString &error
) const {
  static const QRegularExpression digestExpression(
      QStringLiteral("^[0-9a-f]{64}$")
  );
  static const QRegularExpression nonceExpression(
      QStringLiteral("^[0-9a-f]{32,128}$")
  );
  if (!prepared.prepared) {
    error = QStringLiteral("The display preview generation is missing");
    return false;
  }
  const auto &generation = *prepared.prepared;
  QJsonObject manifest;
  if (!generation.manifest.isEmpty()
      && generation.manifest.size() <= Hyprland::maximumDesiredStateBytes) {
    QJsonParseError parseError;
    const auto document = QJsonDocument::fromJson(
        generation.manifest, &parseError
    );
    if (parseError.error == QJsonParseError::NoError && document.isObject()) {
      manifest = document.object();
    }
  }
  const auto complete = digestExpression.match(generation.id).hasMatch()
      && nonceExpression.match(generation.nonce).hasMatch()
      && digestExpression.match(generation.snapshotDigest).hasMatch()
      && generation.revision == prepared.snapshot.revision + 1
      && QDir::isAbsolutePath(generation.directory)
      && QDir::cleanPath(generation.directory) == generation.directory
      && QFileInfo(generation.directory).fileName() == generation.nonce
      && QFileInfo(generation.directory).dir().dirName()
             == QStringLiteral("generations")
      && generation.entrypoint
             == QDir(generation.directory).filePath(
                    QStringLiteral("hyprland.lua"))
      && manifest.value(QStringLiteral("generation")).toString()
             == generation.id
      && manifest.value(QStringLiteral("activationNonce")).toString()
             == generation.nonce
      && manifest.value(QStringLiteral("snapshotDigest")).toString()
             == generation.snapshotDigest
      && manifest.value(QStringLiteral("revision")).toString()
             == QString::number(generation.revision)
      && manifest.value(QStringLiteral("entrypoint")).toString()
             == QStringLiteral("hyprland.lua");
  if (!complete) {
    error = QStringLiteral("The display preview generation is incomplete");
  }
  return complete;
}

bool CompositorService::displayTopologyStillExact(
    const DisplayConfirmation &confirmation,
    QString &error,
    const int maximumWaitMilliseconds,
    Hyprland::ConnectedDisplayTopology *observedTopology
) {
  const auto connected = maximumWaitMilliseconds < 0
      ? activationBackend_->connectedDisplays()
      : activationBackend_->connectedDisplays(maximumWaitMilliseconds);
  if (!connected.success || !connected.topology) {
    error = connected.errorMessage.isEmpty()
        ? QStringLiteral("The connected-display topology is unavailable")
        : connected.errorMessage;
    return false;
  }
  if (connected.runtimeIdentity != confirmation.runtimeIdentity
      || connected.topology->topologyDigest != confirmation.topologyDigest) {
    error = QStringLiteral(
        "The compositor instance or connected-display topology changed"
    );
    return false;
  }
  const auto profileErrors = Hyprland::validateDisplayProfileTopology(
      confirmation.profile, *connected.topology
  );
  if (!profileErrors.isEmpty()) {
    error = profileErrors.front().message;
    return false;
  }
  const auto realizationErrors = Hyprland::validateDisplayRealization(
      confirmation.profile, *connected.topology
  );
  if (!realizationErrors.isEmpty()) {
    error = realizationErrors.front().message;
    return false;
  }
  const auto target = activationBackend_->verifyPendingTarget(
      confirmation.receipt, confirmation.generation
  );
  if (!target.success) {
    error = target.errorMessage.isEmpty()
        ? QStringLiteral("The pending display target changed")
        : target.errorMessage;
    return false;
  }
  if (observedTopology) *observedTopology = *connected.topology;
  return true;
}

void CompositorService::retryDisplayRestore() {
  if (!displayConfirmation_ || !displayConfirmation_->terminationStarted) return;
  displayRestoreTimer_.stop();
  QString error;
  static_cast<void>(revertDisplayConfirmation(restoreAction_, error));
}

void CompositorService::deferDisplayRestore(
    const AuthoritySnapshot &snapshot, const QString &code) {
  const bool restored = displayConfirmation_->liveRolledBack;
  QString reason = restored
      ? QStringLiteral("Keeping the previous display settings. Retrying the final cleanup.")
      : QStringLiteral("Restoring the previous displays. Compositor settings will retry automatically.");
  if (code == QStringLiteral("EntrypointChanged")) {
    const auto status = activationBackend_->status();
    reason = status.folderProblem
        ? QStringLiteral("Restoring the previous displays is paused. ") + status.entrypointProblem
        : QStringLiteral("Restoring the previous displays is paused. Put the previous hyprland.lua loader back.");
  }
  if (code == QStringLiteral("HyprlandSafeMode"))
    reason = QStringLiteral("Hyprland is in safe mode. Sign out and sign in again to finish restoring the previous displays.");
  if (displayConfirmationState_ != QStringLiteral("failed") || reason_ != reason) {
    auto unavailable = snapshot;
    unavailable.available = false;
    unavailable.writable = false;
    unavailable.loadState = QStringLiteral("unavailable");
    unavailable.applyState = QStringLiteral("failed");
    displayConfirmationState_ = QStringLiteral("failed");
    const ManagementStatus status{
        .state = ManagementState::Conflict, .entrypointKind = EntrypointKind::Unsafe};
    acceptState(unavailable, status, true, QStringLiteral("DisplayRestorePending"), reason);
  }
  displayRestoreTimer_.start(displayRestoreDelayMs_);
  displayRestoreDelayMs_ = std::min(30000, displayRestoreDelayMs_ * 2);
}

bool CompositorService::revertDisplayConfirmation(
    const DisplayTerminalAction action,
    QString &error
) {
  error.clear();
  if (!displayConfirmation_) {
    error = QStringLiteral("No display confirmation is pending");
    return false;
  }
  auto &pending = *displayConfirmation_;
  const bool retry = pending.terminationStarted;
  if (!retry) {
    pending.terminationStarted = true;
    restoreAction_ = action;
    displayRestoreDelayMs_ = 1500;
    displayConfirmationTimer_.stop();
    clearDisplayOwnerWatch();
    displayConfirmationState_ = QStringLiteral("reverting");
    if (!pending.token.isEmpty()) publishDisplayProperties();
  }
  ManagementStatus restoredStatus = pending.rolledBackStatus.value_or(
      management_
  );
  if (!pending.liveRolledBack) {
    const auto rolledBack = activationBackend_->rollback(pending.receipt);
    restoredStatus = rolledBack.status;
    if (!rolledBack.success) {
      error = rolledBack.errorMessage.isEmpty()
          ? QStringLiteral("The display preview could not be rolled back")
          : rolledBack.errorMessage;
      deferDisplayRestore(snapshot_, rolledBack.errorCode);
      return false;
    }
    pending.liveRolledBack = true;
    pending.rolledBackStatus = rolledBack.status;
  }
  // Revalidate a previous successful restoration before retrying only the
  // journal close. A new conflict must not be mistaken for the prior side.
  if (retry && activationBackend_->status() != restoredStatus) {
    error = QStringLiteral("The previous display loader has changed");
    deferDisplayRestore(snapshot_, QStringLiteral("EntrypointChanged"));
    return false;
  }
  const auto aborted = authority_->abortApply(pending.generation);
  if (!aborted.success) {
    error = aborted.errorMessage.isEmpty()
        ? QStringLiteral("The display preview journal could not be aborted")
        : aborted.errorMessage;
    deferDisplayRestore(aborted.snapshot, aborted.errorCode);
    return false;
  }

  const auto terminal = DisplayTerminal{
      .token = pending.token,
      .owner = pending.owner,
      .action = action,
      .revision = aborted.snapshot.revision,
      .generation = aborted.snapshot.generationDigest,
  };
  displayConfirmationTimer_.stop();
  clearDisplayOwnerWatch();
  displayConfirmation_.reset();
  displayConfirmationState_ = QStringLiteral("idle");
  displayRestoreTimer_.stop();
  if (!terminal.token.isEmpty()) displayTerminal_ = terminal;
  acceptState(aborted.snapshot, restoredStatus, true);
  return true;
}

void CompositorService::clearDisplayOwnerWatch() {
  if (auto *watcher = displayOwnerWatcher_.release()) {
    // Owner loss can call this from the watcher's own signal. Deferred
    // destruction avoids deleting the signal sender on its active stack.
    watcher->deleteLater();
  }
}

void CompositorService::appendDisplayProperties(QVariantMap &changed) const {
  changed.insert(
      QStringLiteral("DisplayConfirmationState"), displayConfirmationState()
  );
  changed.insert(
      QStringLiteral("DisplayConfirmationRevision"),
      QVariant::fromValue<qulonglong>(displayConfirmationRevision())
  );
  changed.insert(
      QStringLiteral("DisplayConfirmationDeadlineMs"),
      QVariant::fromValue<qulonglong>(displayConfirmationDeadlineMs())
  );
  changed.insert(
      QStringLiteral("DisplayConfirmationGeneration"),
      displayConfirmationGeneration()
  );
}

void CompositorService::publishDisplayProperties() {
  QVariantMap changed;
  appendDisplayProperties(changed);
  publishProperties(changed);
  scheduleSharedVisualReconcile();
}

void CompositorService::scheduleSharedVisualReconcile() {
  if (sharedVisualReconcileScheduled_) return;
  sharedVisualReconcileScheduled_ = true;
  QTimer::singleShot(0, this, &CompositorService::reconcileSharedVisual);
}

void CompositorService::sharedVisualSourceChanged() {
  if (sharedVisualSource_->available()) {
    const auto next = sharedVisualSource_->projection();
    const auto borderPolicyChanged =
        !lastSharedVisualProjection_
        || lastSharedVisualProjection_->syncWindowBorders
            != next.syncWindowBorders
        || sharedBorderReconciler_.valuesFor(*lastSharedVisualProjection_)
            != sharedBorderReconciler_.valuesFor(next)
        ;
    const auto spacingPolicyChanged =
        !lastSharedVisualProjection_
        || lastSharedVisualProjection_->syncWindowSpacing
            != next.syncWindowSpacing
        || sharedSpacingReconciler_.valuesFor(*lastSharedVisualProjection_)
            != sharedSpacingReconciler_.valuesFor(next);
    if (borderPolicyChanged) {
      clearFailedSharedBorderAttempt();
      pendingSharedBorderApply_ = false;
    }
    if (spacingPolicyChanged) {
      clearFailedSharedSpacingAttempt();
      pendingSharedSpacingApply_ = false;
    }
    if (!pendingSharedBorderApply_ && !pendingSharedSpacingApply_) {
      pendingSharedVisualApplyRevision_.reset();
    }
    lastSharedVisualProjection_ = next;
  }
  scheduleSharedVisualReconcile();
}

void CompositorService::setSharedBorderStatus(
    const QString &state,
    const qulonglong sourceRevision,
    const QString &error
) {
  auto boundedError = error;
  if (boundedError.size() > 1024) boundedError.truncate(1024);
  if (state == sharedBorderSyncState_
      && sourceRevision == sharedBorderSourceRevision_
      && boundedError == sharedBorderSyncError_) {
    return;
  }
  sharedBorderSyncState_ = state;
  sharedBorderSourceRevision_ = sourceRevision;
  sharedBorderSyncError_ = boundedError;
  const QVariantMap changed{
      {QStringLiteral("SharedBorderSyncState"), state},
      {
          QStringLiteral("SharedBorderSourceRevision"),
          QVariant::fromValue<qulonglong>(sourceRevision),
      },
      {QStringLiteral("SharedBorderSyncError"), boundedError},
  };
  publishProperties(changed);
}

void CompositorService::setSharedSpacingStatus(
    const QString &state,
    const qulonglong sourceRevision,
    const QString &error
) {
  auto boundedError = error;
  if (boundedError.size() > 1024) boundedError.truncate(1024);
  if (state == sharedSpacingSyncState_
      && sourceRevision == sharedSpacingSourceRevision_
      && boundedError == sharedSpacingSyncError_) {
    return;
  }
  sharedSpacingSyncState_ = state;
  sharedSpacingSourceRevision_ = sourceRevision;
  sharedSpacingSyncError_ = boundedError;
  const QVariantMap changed{
      {QStringLiteral("SharedSpacingSyncState"), state},
      {
          QStringLiteral("SharedSpacingSourceRevision"),
          QVariant::fromValue<qulonglong>(sourceRevision),
      },
      {QStringLiteral("SharedSpacingSyncError"), boundedError},
  };
  publishProperties(changed);
}

QString CompositorService::sharedBorderAttemptKey() const {
  QStringList fields{
      sharedVisualSource_ && sharedVisualSource_->available()
          ? QStringLiteral("source") : QStringLiteral("no-source"),
      QString::number(snapshot_.available),
      QString::number(snapshot_.writable),
      QString::number(snapshot_.revision),
      QString::number(snapshot_.appliedRevision),
      snapshot_.catalogDigest,
      snapshot_.applyState,
      requiredActivationName(snapshot_.requiredActivation),
      snapshot_.generationDigest,
      managementStateName(management_.state),
      management_.managedGeneration,
      displayConfirmationState_,
      QString::number(sharedVisualAuthorityGeneration_),
  };
  if (sharedVisualSource_ && sharedVisualSource_->available()) {
    const auto &projection = sharedVisualSource_->projection();
    fields.append(QString::number(projection.borderEnabled));
    fields.append(QString::number(projection.borderWidth));
    fields.append(QString::number(projection.borderRadius));
    fields.append(QString::number(projection.syncWindowBorders));
  }
  return fields.join(QLatin1Char('|'));
}

QString CompositorService::sharedSpacingAttemptKey() const {
  QStringList fields{
      sharedVisualSource_ && sharedVisualSource_->available()
          ? QStringLiteral("source") : QStringLiteral("no-source"),
      QString::number(snapshot_.available),
      QString::number(snapshot_.writable),
      QString::number(snapshot_.revision),
      QString::number(snapshot_.appliedRevision),
      snapshot_.catalogDigest,
      snapshot_.applyState,
      requiredActivationName(snapshot_.requiredActivation),
      snapshot_.generationDigest,
      managementStateName(management_.state),
      management_.managedGeneration,
      displayConfirmationState_,
      QString::number(sharedVisualAuthorityGeneration_),
  };
  if (sharedVisualSource_ && sharedVisualSource_->available()) {
    const auto &projection = sharedVisualSource_->projection();
    fields.append(QString::number(projection.innerSpacing));
    fields.append(QString::number(projection.outerSpacing));
    fields.append(QString::number(projection.syncWindowSpacing));
  }
  return fields.join(QLatin1Char('|'));
}

bool CompositorService::ensureSharedBorderCatalog(QString &error) {
  if (sharedBorderReconciler_.configuredFor(snapshot_.catalogDigest)) {
    error.clear();
    return true;
  }
  if (!authority_ || snapshot_.catalogDigest.isEmpty()) {
    error = QStringLiteral("The compositor option catalog is unavailable");
    return false;
  }
  return sharedBorderReconciler_.configure(
      authority_->optionCatalog(), snapshot_.catalogDigest, error
  );
}

bool CompositorService::ensureSharedSpacingCatalog(QString &error) {
  if (sharedSpacingReconciler_.configuredFor(snapshot_.catalogDigest)) {
    error.clear();
    return true;
  }
  if (!authority_ || snapshot_.catalogDigest.isEmpty()) {
    error = QStringLiteral("The compositor option catalog is unavailable");
    return false;
  }
  return sharedSpacingReconciler_.configure(
      authority_->optionCatalog(), snapshot_.catalogDigest, error
  );
}

bool CompositorService::sharedVisualReplacementAllowed(
    const QByteArray &candidate,
    QString &error
) {
  error.clear();
  std::optional<SharedVisualProjection> policy;
  if (sharedVisualSource_ && sharedVisualSource_->available()) {
    policy = sharedVisualSource_->projection();
  } else if (lastSharedVisualProjection_) {
    policy = *lastSharedVisualProjection_;
  }

  if (!policy || policy->syncWindowBorders) {
    QString catalogError;
    if (!ensureSharedBorderCatalog(catalogError)) {
      error = catalogError;
      return false;
    }

    std::optional<SharedBorderValues> controlledValues;
    if (policy) {
      controlledValues = sharedBorderReconciler_.valuesFor(*policy);
    } else {
      controlledValues = sharedBorderReconciler_.resolvedValues(
          snapshot_.desiredState, error
      );
      if (!controlledValues) {
        error = QStringLiteral(
            "Window border geometry cannot be safely replaced while shared visual policy is unavailable"
        );
        return false;
      }
    }

    if (!sharedBorderReconciler_.replacementPreserves(
            candidate, *controlledValues, error
        )) {
      error = QStringLiteral(
          "Window border geometry is controlled by shared visual settings"
      );
      return false;
    }
  }

  if (!policy || policy->syncWindowSpacing) {
    QString catalogError;
    if (!ensureSharedSpacingCatalog(catalogError)) {
      error = catalogError;
      return false;
    }
    std::optional<SharedSpacingValues> controlledValues;
    if (policy) {
      controlledValues = sharedSpacingReconciler_.valuesFor(*policy);
    } else {
      controlledValues = sharedSpacingReconciler_.resolvedValues(
          snapshot_.desiredState, error
      );
      if (!controlledValues) {
        error = QStringLiteral(
            "Window spacing cannot be safely replaced while shared visual policy is unavailable"
        );
        return false;
      }
    }
    if (!sharedSpacingReconciler_.replacementPreservesSpacing(
            candidate, *controlledValues, error
        )) {
      error = QStringLiteral(
          "Window spacing is controlled by shared visual settings"
      );
      return false;
    }
  }

  if (!sharedSpacingReconciler_.hasExactFinalProtectedRule(
          candidate, error
      )) {
    error = QStringLiteral(
        "The protected maximized-window spacing rule must be unique and final"
    );
    return false;
  }
  return true;
}

bool CompositorService::sharedVisualActivationAllowed(
    const QByteArray &candidate,
    QString &error
) {
  if (!sharedVisualSource_ || !sharedVisualSource_->available()) {
    error = QStringLiteral(
        "Shared visual settings are unavailable or have not been verified"
    );
    return false;
  }
  if (!sharedVisualReplacementAllowed(candidate, error)) {
    return false;
  }
  if (!sharedSpacingReconciler_.hasExactFinalProtectedRule(
          candidate, error
      )) {
    error = QStringLiteral(
        "The protected maximized-window spacing rule is unavailable"
    );
    return false;
  }
  return true;
}

void CompositorService::clearFailedSharedBorderAttempt() {
  failedSharedBorderAttempt_.clear();
  failedSharedBorderError_.clear();
  failedGroupsShareOperation_ = false;
}

void CompositorService::clearFailedSharedSpacingAttempt() {
  failedSharedSpacingAttempt_.clear();
  failedSharedSpacingError_.clear();
  failedGroupsShareOperation_ = false;
}

void CompositorService::failSharedBorder(const QString &error) {
  failedSharedBorderAttempt_ = sharedBorderAttemptKey();
  failedSharedBorderError_ = error.isEmpty()
      ? QStringLiteral("Shared window border synchronization failed")
      : error;
  if (failedSharedBorderError_.size() > 1024) {
    failedSharedBorderError_.truncate(1024);
  }
  setSharedBorderStatus(
      QStringLiteral("failed"),
      sharedVisualSource_ && sharedVisualSource_->available()
          ? sharedVisualSource_->projection().revision : 0,
      failedSharedBorderError_
  );
}

void CompositorService::failSharedSpacing(const QString &error) {
  failedSharedSpacingAttempt_ = sharedSpacingAttemptKey();
  failedSharedSpacingError_ = error.isEmpty()
      ? QStringLiteral("Shared window spacing synchronization failed")
      : error;
  if (failedSharedSpacingError_.size() > 1024) {
    failedSharedSpacingError_.truncate(1024);
  }
  setSharedSpacingStatus(
      QStringLiteral("failed"),
      sharedVisualSource_ && sharedVisualSource_->available()
          ? sharedVisualSource_->projection().revision : 0,
      failedSharedSpacingError_
  );
}

void CompositorService::failSharedGroups(
    const bool borderChanged,
    const bool spacingChanged,
    const QString &error
) {
  if (borderChanged) failSharedBorder(error);
  if (spacingChanged) failSharedSpacing(error);
  failedGroupsShareOperation_ = borderChanged && spacingChanged;
}

void CompositorService::reconcileSharedVisual() {
  sharedVisualReconcileScheduled_ = false;
  if (sharedVisualReconcileRunning_) {
    scheduleSharedVisualReconcile();
    return;
  }
  sharedVisualReconcileRunning_ = true;
  struct ResetRunning final {
    bool &value;
    ~ResetRunning() { value = false; }
  } resetRunning{sharedVisualReconcileRunning_};

  const auto forceBorder = std::exchange(forceSharedBorderRetry_, false);
  const auto forceSpacing = std::exchange(forceSharedSpacingRetry_, false);
  if (!sharedVisualSource_ || !sharedVisualSource_->available()) {
    const auto sourceError = sharedVisualSource_
        ? sharedVisualSource_->error()
        : QStringLiteral("Shared visual settings are unavailable");
    setSharedBorderStatus(
        QStringLiteral("unavailable"), 0, sourceError
    );
    setSharedSpacingStatus(
        QStringLiteral("unavailable"), 0, sourceError
    );
    return;
  }
  const auto projection = sharedVisualSource_->projection();
  lastSharedVisualProjection_ = projection;
  const auto borderWasCurrent =
      sharedBorderSyncState_ == QStringLiteral("current");
  const auto spacingWasCurrent =
      sharedSpacingSyncState_ == QStringLiteral("current");

  if (unsupportedRuntime_) {
    const auto reason = QStringLiteral(
        "Window settings are read-only on this Hyprland version");
    const auto unavailable = QStringLiteral("unavailable");
    const auto manual = QStringLiteral("override");
    setSharedBorderStatus(projection.syncWindowBorders ? unavailable : manual,
                          projection.revision,
                          projection.syncWindowBorders ? reason : QString());
    setSharedSpacingStatus(projection.syncWindowSpacing ? unavailable : manual,
                           projection.revision,
                           projection.syncWindowSpacing ? reason : QString());
    return;
  }
  if (!authority_ || !snapshot_.available) {
    setSharedBorderStatus(
        projection.syncWindowBorders
            ? QStringLiteral("unavailable") : QStringLiteral("override"),
        projection.revision,
        projection.syncWindowBorders
            ? QStringLiteral("Compositor configuration is unavailable")
            : QString()
    );
    setSharedSpacingStatus(
        QStringLiteral("unavailable"), projection.revision,
        QStringLiteral("Compositor configuration is unavailable")
    );
    return;
  }
  if (displayConfirmationState_ != QStringLiteral("idle")) {
    setSharedBorderStatus(
        projection.syncWindowBorders
            ? QStringLiteral("pending") : QStringLiteral("override"),
        projection.revision
    );
    setSharedSpacingStatus(QStringLiteral("pending"), projection.revision);
    return;
  }

  const auto liveBaseManagement = authorityBoundManagement(
      snapshot_, activationBackend_->status()
  );
  if (liveBaseManagement != management_) {
    acceptState(snapshot_, liveBaseManagement);
  }
  const auto baseWasExactCurrent =
      management_.state == ManagementState::Managed
      && ((snapshot_.applyState == QStringLiteral("current")
           && !snapshot_.requiredActivation.has_value())
          || (snapshot_.sessionConfigurationState == QStringLiteral("staged")
              && snapshot_.stagedRevision == snapshot_.revision
              && !snapshot_.stagedGenerationDigest.isEmpty()))
      && snapshot_.appliedRevision == snapshot_.revision
      && !snapshot_.generationDigest.isEmpty()
      && management_.managedGeneration == snapshot_.generationDigest;

  const auto borderAttemptKey = sharedBorderAttemptKey();
  if (forceBorder || failedSharedBorderAttempt_ != borderAttemptKey) {
    clearFailedSharedBorderAttempt();
  }
  const auto spacingAttemptKey = sharedSpacingAttemptKey();
  if (forceSpacing || failedSharedSpacingAttempt_ != spacingAttemptKey) {
    clearFailedSharedSpacingAttempt();
  }
  const auto borderSuppressed = !forceBorder
      && !failedSharedBorderAttempt_.isEmpty()
      && failedSharedBorderAttempt_ == borderAttemptKey;
  const auto spacingSuppressed = !forceSpacing
      && !failedSharedSpacingAttempt_.isEmpty()
      && failedSharedSpacingAttempt_ == spacingAttemptKey;

  const auto pendingRevisionOwned = pendingSharedVisualApplyRevision_
      && *pendingSharedVisualApplyRevision_ == snapshot_.revision;
  auto pendingBorder = pendingRevisionOwned && pendingSharedBorderApply_;
  auto pendingSpacing = pendingRevisionOwned && pendingSharedSpacingApply_;

  bool borderFailed = false;
  bool spacingFailed = false;
  bool borderNeedsChange = false;
  bool spacingNeedsChange = false;
  QString error;

  if (projection.syncWindowBorders) {
    if (!ensureSharedBorderCatalog(error)) {
      failSharedBorder(error);
      borderFailed = true;
    } else {
      const auto resolved = sharedBorderReconciler_.resolvedValues(
          snapshot_.desiredState, error
      );
      if (!resolved) {
        failSharedBorder(error);
        borderFailed = true;
      } else {
        borderNeedsChange =
            *resolved != sharedBorderReconciler_.valuesFor(projection);
      }
    }
  } else {
    clearFailedSharedBorderAttempt();
    pendingSharedBorderApply_ = false;
    pendingBorder = false;
  }

  bool protectedRuleExact = sharedSpacingReconciler_
      .hasExactFinalProtectedRule(snapshot_.desiredState, error);
  if (projection.syncWindowSpacing) {
    if (!ensureSharedSpacingCatalog(error)) {
      failSharedSpacing(error);
      spacingFailed = true;
    } else {
      const auto resolved = sharedSpacingReconciler_.resolvedValues(
          snapshot_.desiredState, error
      );
      if (!resolved) {
        failSharedSpacing(error);
        spacingFailed = true;
      } else {
        spacingNeedsChange =
            *resolved != sharedSpacingReconciler_.valuesFor(projection);
      }
    }
  }
  spacingNeedsChange = spacingNeedsChange || !protectedRuleExact;

  if (borderSuppressed && (borderNeedsChange || pendingBorder)) {
    setSharedBorderStatus(
        QStringLiteral("failed"), projection.revision,
        failedSharedBorderError_
    );
    borderFailed = true;
  }
  if (spacingSuppressed && (spacingNeedsChange || pendingSpacing)) {
    setSharedSpacingStatus(
        QStringLiteral("failed"), projection.revision,
        failedSharedSpacingError_
    );
    spacingFailed = true;
  }

  auto candidate = snapshot_.desiredState;
  bool borderChanged = false;
  bool spacingChanged = false;
  if (borderNeedsChange && !borderFailed) {
    const auto edit = sharedBorderReconciler_.edit(
        candidate,
        snapshot_.revision,
        snapshot_.catalogDigest,
        projection,
        error
    );
    if (!edit || !edit->changed) {
      failSharedBorder(
          error.isEmpty()
              ? QStringLiteral("Shared window border reconciliation did not produce the required change")
              : error
      );
      borderFailed = true;
    } else {
      candidate = edit->candidate;
      borderChanged = true;
    }
  }
  if (spacingNeedsChange && !spacingFailed) {
    const auto edit = sharedSpacingReconciler_.edit(
        candidate,
        snapshot_.revision,
        snapshot_.catalogDigest,
        projection,
        error
    );
    if (!edit || !edit->changed) {
      failSharedSpacing(
          error.isEmpty()
              ? QStringLiteral("Shared window spacing reconciliation did not produce the required change")
              : error
      );
      spacingFailed = true;
    } else {
      candidate = edit->candidate;
      spacingChanged = true;
    }
  }

  if ((borderChanged || spacingChanged) && !snapshot_.writable) {
    failSharedGroups(
        borderChanged, spacingChanged,
        QStringLiteral("Compositor configuration is read-only")
    );
    borderFailed = borderFailed || borderChanged;
    spacingFailed = spacingFailed || spacingChanged;
    borderChanged = false;
    spacingChanged = false;
  }

  if (borderChanged || spacingChanged) {
    if (borderChanged) {
      setSharedBorderStatus(QStringLiteral("pending"), projection.revision);
    }
    if (spacingChanged) {
      setSharedSpacingStatus(QStringLiteral("pending"), projection.revision);
    }
    const auto replaced = authority_->replaceSnapshot(
        snapshot_.revision, candidate
    );
    if (!replaced.success) {
      if (replaced.snapshot.available
          || replaced.snapshot.applyState == QStringLiteral("failed")) {
        acceptState(replaced.snapshot, activationBackend_->status());
      }
      if (!snapshot_.available) {
        const auto unavailableError = replaced.errorMessage.isEmpty()
            ? QStringLiteral("Compositor configuration is unavailable")
            : replaced.errorMessage;
        setSharedBorderStatus(
            projection.syncWindowBorders
                ? QStringLiteral("unavailable") : QStringLiteral("override"),
            projection.revision,
            projection.syncWindowBorders ? unavailableError : QString()
        );
        setSharedSpacingStatus(
            QStringLiteral("unavailable"), projection.revision,
            unavailableError
        );
        return;
      }
      failSharedGroups(
          borderChanged, spacingChanged, replaced.errorMessage
      );
      borderFailed = borderFailed || borderChanged;
      spacingFailed = spacingFailed || spacingChanged;
      borderChanged = false;
      spacingChanged = false;
    } else {
      acceptState(replaced.snapshot, activationBackend_->status());
      if (baseWasExactCurrent) {
        pendingSharedVisualApplyRevision_ = replaced.snapshot.revision;
        pendingSharedBorderApply_ = borderChanged;
        pendingSharedSpacingApply_ = spacingChanged;
        pendingBorder = borderChanged;
        pendingSpacing = spacingChanged;
      } else {
        pendingSharedVisualApplyRevision_.reset();
        pendingSharedBorderApply_ = false;
        pendingSharedSpacingApply_ = false;
        pendingBorder = false;
        pendingSpacing = false;
      }
    }
  }

  bool borderVerified = !projection.syncWindowBorders;
  bool borderPresentInAppliedState = false;
  if (projection.syncWindowBorders && !borderFailed
      && ensureSharedBorderCatalog(error)) {
    const auto resolved = sharedBorderReconciler_.resolvedValues(
        snapshot_.desiredState, error
    );
    borderVerified = resolved
        && *resolved == sharedBorderReconciler_.valuesFor(projection);
    if (!borderVerified) {
      failSharedBorder(
          error.isEmpty()
              ? QStringLiteral("Shared window border reconciliation could not be verified")
              : error
      );
      borderFailed = true;
    }
    if (borderVerified && !snapshot_.appliedDesiredState.isEmpty()) {
      QString appliedBorderError;
      const auto applied = sharedBorderReconciler_.resolvedValues(
          snapshot_.appliedDesiredState, appliedBorderError
      );
      borderPresentInAppliedState = applied
          && *applied == sharedBorderReconciler_.valuesFor(projection);
    }
  }

  protectedRuleExact = sharedSpacingReconciler_.hasExactFinalProtectedRule(
      snapshot_.desiredState, error
  );
  QString appliedSpacingError;
  const auto protectedRulePresentInAppliedState =
      !snapshot_.appliedDesiredState.isEmpty()
      && sharedSpacingReconciler_.hasExactFinalProtectedRule(
          snapshot_.appliedDesiredState, appliedSpacingError
      );
  bool spacingVerified = protectedRuleExact;
  bool spacingPresentInAppliedState = false;
  if (projection.syncWindowSpacing && !spacingFailed
      && ensureSharedSpacingCatalog(error)) {
    const auto resolved = sharedSpacingReconciler_.resolvedValues(
        snapshot_.desiredState, error
    );
    spacingVerified = spacingVerified && resolved
        && *resolved == sharedSpacingReconciler_.valuesFor(projection);
    if (spacingVerified && protectedRulePresentInAppliedState) {
      const auto applied = sharedSpacingReconciler_.resolvedValues(
          snapshot_.appliedDesiredState, appliedSpacingError
      );
      spacingPresentInAppliedState = applied
          && *applied == sharedSpacingReconciler_.valuesFor(projection);
    }
  }
  if (!spacingVerified && !spacingFailed) {
    failSharedSpacing(
        error.isEmpty()
            ? QStringLiteral("Shared window spacing reconciliation could not be verified")
            : error
    );
    spacingFailed = true;
  }

  const auto liveManagement = authorityBoundManagement(
      snapshot_, activationBackend_->status()
  );
  if (liveManagement != management_) {
    acceptState(snapshot_, liveManagement);
  }
  const auto appliedGenerationLive =
      management_.state == ManagementState::Managed
      && !snapshot_.generationDigest.isEmpty()
      && management_.managedGeneration == snapshot_.generationDigest;
  const auto protectedRuleApplied = protectedRulePresentInAppliedState
      && appliedGenerationLive;
  const auto borderApplied = borderPresentInAppliedState
      && appliedGenerationLive;
  const auto spacingApplied = spacingPresentInAppliedState
      && protectedRuleApplied;
  const auto exactCurrent = management_.state == ManagementState::Managed
      && snapshot_.applyState == QStringLiteral("current")
      && snapshot_.appliedRevision == snapshot_.revision
      && !snapshot_.requiredActivation.has_value()
      && !snapshot_.generationDigest.isEmpty()
      && management_.managedGeneration == snapshot_.generationDigest;
  if (exactCurrent) {
    pendingSharedVisualApplyRevision_.reset();
    pendingSharedBorderApply_ = false;
    pendingSharedSpacingApply_ = false;
    pendingBorder = false;
    pendingSpacing = false;
    if (!borderFailed) {
      clearFailedSharedBorderAttempt();
      setSharedBorderStatus(
          projection.syncWindowBorders
              ? QStringLiteral("current") : QStringLiteral("override"),
          projection.revision
      );
    }
    if (!spacingFailed) {
      clearFailedSharedSpacingAttempt();
      setSharedSpacingStatus(
          projection.syncWindowSpacing
              ? QStringLiteral("current") : QStringLiteral("override"),
          projection.revision
      );
    }
    if (!borderFailed && !spacingFailed && borderVerified && spacingVerified)
      upgradeDefaultCloseShortcut();
    return;
  }

  const auto stableBorderState = [&] {
    if (!projection.syncWindowBorders) return QStringLiteral("override");
    if (borderWasCurrent && borderVerified && borderApplied && !pendingBorder) {
      return QStringLiteral("current");
    }
    return QStringLiteral("saved");
  };
  const auto stableSpacingState = [&] {
    if (!projection.syncWindowSpacing && spacingVerified && !pendingSpacing) {
      return protectedRuleApplied
          ? QStringLiteral("override") : QStringLiteral("saved");
    }
    if (spacingWasCurrent && spacingVerified && spacingApplied
        && !pendingSpacing) {
      return projection.syncWindowSpacing
          ? QStringLiteral("current") : QStringLiteral("override");
    }
    return QStringLiteral("saved");
  };

  if (!borderFailed && !pendingBorder) {
    clearFailedSharedBorderAttempt();
    setSharedBorderStatus(stableBorderState(), projection.revision);
  }
  if (!spacingFailed && !pendingSpacing) {
    clearFailedSharedSpacingAttempt();
    setSharedSpacingStatus(stableSpacingState(), projection.revision);
  }

  if ((!pendingBorder && !pendingSpacing)
      || !borderVerified || !spacingVerified
      || management_.state != ManagementState::Managed
      || !snapshot_.requiredActivation.has_value()
      || !activationBackend_->canSatisfy(ActivationRequirement::Reload)) {
    if (!borderFailed && pendingBorder) {
      setSharedBorderStatus(QStringLiteral("saved"), projection.revision);
    }
    if (!spacingFailed && pendingSpacing) {
      setSharedSpacingStatus(QStringLiteral("saved"), projection.revision);
    }
    return;
  }

  if ((pendingBorder && borderSuppressed && !forceBorder)
      || (pendingSpacing && spacingSuppressed && !forceSpacing)) {
    return;
  }
  if (pendingBorder && !borderFailed) {
    setSharedBorderStatus(QStringLiteral("pending"), projection.revision);
  }
  if (pendingSpacing && !spacingFailed) {
    setSharedSpacingStatus(QStringLiteral("pending"), projection.revision);
  }

  auto completion = completePrepared(
      prepareSessionApply(snapshot_.revision),
      false,
      {},
      ActivationRequirement::Reload
  );
  if (!completion.success) {
    if (completion.snapshot.available
        || completion.snapshot.applyState == QStringLiteral("failed")) {
      acceptCompletion(completion);
    }
    failSharedGroups(
        pendingBorder, pendingSpacing, completion.errorMessage
    );
    return;
  }
  acceptCompletion(completion);
  pendingSharedVisualApplyRevision_.reset();
  pendingSharedBorderApply_ = false;
  pendingSharedSpacingApply_ = false;
  if (pendingBorder) {
    clearFailedSharedBorderAttempt();
    setSharedBorderStatus(
        projection.syncWindowBorders
            ? QStringLiteral("current") : QStringLiteral("override"),
        projection.revision
    );
  }
  if (pendingSpacing) {
    clearFailedSharedSpacingAttempt();
    setSharedSpacingStatus(
        projection.syncWindowSpacing
            ? QStringLiteral("current") : QStringLiteral("override"),
        projection.revision
    );
  }
}

AuthorityResult CompositorService::prepareSessionApply(const quint64 expectedRevision) {
  if (snapshot_.stagedRevision == 0
      && snapshot_.requiredActivation == ActivationRequirement::Reload)
    return authority_->prepareApply(expectedRevision, activationNonce(),
                                    QDateTime::currentDateTimeUtc());
  const auto observed = activationBackend_->sessionConfiguration();
  if (snapshot_.stagedRevision != 0) observeStagedSession(observed);
  if (!observed.success || observed.instanceSignature.isEmpty()
      || (snapshot_.sessionConfigurationState == "observed-at-startup"
          && !observed.conclusive()))
    return {.success = false,
        .errorCode = observed.errorCode.isEmpty() ? QStringLiteral("ActivationRequired") : observed.errorCode,
        .errorMessage = observed.errorMessage.isEmpty()
            ? QStringLiteral("Cannot identify the current compositor session for next-sign-in staging")
            : observed.errorMessage,
        .snapshot = snapshot_};
  const auto current = authority_->snapshot();
  const auto status = activationBackend_->status();
  if (current != snapshot_ || authorityBoundManagement(current, status) != management_)
    acceptState(current, status);
  return authority_->prepareAvailableApply(expectedRevision, activationNonce(),
      QDateTime::currentDateTimeUtc(), observed.instanceSignature);
}

CompositorService::Completion CompositorService::completePrepared(
    AuthorityResult prepared, const bool adoption,
    const QString &expectedEntrypointDigest,
    const std::optional<ActivationRequirement> expectedRequirement,
    const QString &closeShortcutGeneration) {
  auto completion = Completion{
      .success = false,
      .snapshot = prepared.snapshot,
      .management = activationBackend_->status(),
  };
  if (!prepared.success) {
    completion.errorCode =
        boundedErrorCode(prepared.errorCode, QStringLiteral("ApplyFailed"));
    completion.errorMessage = prepared.errorMessage;
    return completion;
  }
  static const QRegularExpression digestExpression(
      QStringLiteral("^[0-9a-f]{64}$"));
  static const QRegularExpression nonceExpression(
      QStringLiteral("^[0-9a-f]{32,128}$"));
  QJsonObject preparedManifest;
  if (prepared.prepared.has_value() && !prepared.prepared->manifest.isEmpty() &&
      prepared.prepared->manifest.size() <=
          Hyprland::maximumDesiredStateBytes) {
    QJsonParseError parseError;
    const auto document =
        QJsonDocument::fromJson(prepared.prepared->manifest, &parseError);
    if (parseError.error == QJsonParseError::NoError && document.isObject()) {
      preparedManifest = document.object();
    }
  }
  const auto generationComplete =
      prepared.prepared.has_value() &&
      digestExpression.match(prepared.prepared->id).hasMatch() &&
      nonceExpression.match(prepared.prepared->nonce).hasMatch() &&
      digestExpression.match(prepared.prepared->snapshotDigest).hasMatch() &&
      QDir::isAbsolutePath(prepared.prepared->directory) &&
      QDir::cleanPath(prepared.prepared->directory) ==
          prepared.prepared->directory &&
      QFileInfo(prepared.prepared->directory).fileName() ==
          prepared.prepared->nonce &&
      QFileInfo(prepared.prepared->directory).dir().dirName() ==
          QStringLiteral("generations") &&
      QDir::isAbsolutePath(prepared.prepared->entrypoint) &&
      QDir::cleanPath(prepared.prepared->entrypoint) ==
          prepared.prepared->entrypoint &&
      prepared.prepared->entrypoint ==
          QDir(prepared.prepared->directory)
              .filePath(QStringLiteral("hyprland.lua")) &&
      !preparedManifest.isEmpty() &&
      preparedManifest.value(QStringLiteral("generation")).toString() ==
          prepared.prepared->id &&
      preparedManifest.value(QStringLiteral("activationNonce")).toString() ==
          prepared.prepared->nonce &&
      preparedManifest.value(QStringLiteral("snapshotDigest")).toString() ==
          prepared.prepared->snapshotDigest &&
      preparedManifest.value(QStringLiteral("revision")).toString() ==
          QString::number(prepared.prepared->revision) &&
      preparedManifest.value(QStringLiteral("entrypoint")).toString() ==
          QStringLiteral("hyprland.lua");
  if (!generationComplete) {
    completion.errorCode = QStringLiteral("VerificationFailed");
    completion.errorMessage =
        QStringLiteral("The prepared compositor generation is incomplete");
    completion.snapshot.available = false;
    completion.snapshot.writable = false;
    completion.snapshot.loadState = QStringLiteral("unavailable");
    completion.snapshot.applyState = QStringLiteral("failed");
    return completion;
  }
  const auto &generation = *prepared.prepared;
  const auto markUnreconciled = [&completion] {
    completion.snapshot.available = false;
    completion.snapshot.writable = false;
    completion.snapshot.loadState = QStringLiteral("unavailable");
    completion.snapshot.applyState = QStringLiteral("failed");
    completion.management.state = ManagementState::Conflict;
    completion.management.entrypointKind = EntrypointKind::Unsafe;
    completion.management.entrypointDigest.clear();
  };
  const auto abortPrepared = [this, &completion, &generation,
                              &markUnreconciled] {
    const auto aborted = authority_->abortApply(generation.id);
    completion.snapshot = aborted.snapshot;
    if (!aborted.success) {
      markUnreconciled();
      return false;
    }
    return true;
  };
  if (expectedRequirement.has_value() &&
      generation.requirement != *expectedRequirement) {
    const auto aborted = abortPrepared();
    completion.errorCode = aborted ? QStringLiteral("VerificationFailed")
                                   : QStringLiteral("ApplyFailed");
    completion.errorMessage =
        aborted
            ? QStringLiteral(
                  "The prepared activation requirement changed unexpectedly")
            : QStringLiteral(
                  "The inconsistent prepared generation could not be aborted");
    return completion;
  }
  if (!activationBackend_->canSatisfy(generation.requirement)) {
    const auto aborted = abortPrepared();
    completion.errorCode = QStringLiteral("ActivationRequired");
    completion.errorMessage =
        aborted
            ? QStringLiteral(
                  "The prepared generation requires an unsupported activation")
            : QStringLiteral(
                  "The unsupported activation could not be safely aborted");
    if (!aborted) {
      completion.errorCode = QStringLiteral("ApplyFailed");
    }
    return completion;
  }

  ReloadCheckpoint checkpoint;
  if (!closeShortcutGeneration.isEmpty()) {
    checkpoint.record = [this, &closeShortcutGeneration] {
      return authority_->recordCloseShortcutAttempt(closeShortcutGeneration);
    };
    checkpoint.discardUnsent = [this] { authority_->discardUnsentCloseShortcutAttempt(); };
  }
  sessionObservation_.retry.setRemainingTime(0);
  auto activated =
      adoption ? activationBackend_->adopt(generation, expectedEntrypointDigest)
               : activationBackend_->activate(generation, checkpoint);
  completion.management = activated.status;
  if (!activated.success) {
    if (activated.activationMayHaveOccurred) {
      const auto rolledBack = activationBackend_->rollback(activated.receipt);
      completion.management = rolledBack.status;
      if (!rolledBack.success) {
        markUnreconciled();
        completion.errorCode = QStringLiteral("ApplyFailed");
        completion.errorMessage = QStringLiteral(
            "Activation failed and live state could not be reconciled");
        return completion;
      }
    }
    if (!abortPrepared()) {
      completion.errorCode = QStringLiteral("ApplyFailed");
      completion.errorMessage = QStringLiteral(
          "Activation failed and its pending transaction could not be aborted");
      return completion;
    }
    completion.errorCode =
        boundedErrorCode(activated.errorCode, QStringLiteral("ApplyFailed"));
    completion.errorMessage = activated.errorMessage;
    return completion;
  }
  if (!activated.activationMayHaveOccurred ||
      activated.generation != generation.id ||
      activated.confirmedRequirement != generation.requirement) {
    const auto rolledBack = activationBackend_->rollback(activated.receipt);
    completion.management = rolledBack.status;
    if (!rolledBack.success) {
      markUnreconciled();
      completion.errorCode = QStringLiteral("ApplyFailed");
      completion.errorMessage = QStringLiteral(
          "A mismatched activation proof could not be rolled back");
      return completion;
    }
    if (!abortPrepared()) {
      completion.errorCode = QStringLiteral("ApplyFailed");
      completion.errorMessage = QStringLiteral(
          "A mismatched activation proof could not be reconciled");
      return completion;
    }
    completion.errorCode = QStringLiteral("VerificationFailed");
    completion.errorMessage = QStringLiteral(
        "The activation proof did not match the prepared generation");
    return completion;
  }

  auto committed = authority_->commitApply(generation.id);
  if (!committed.success) {
    completion.snapshot = committed.snapshot;
    if (!committed.commitDecisionMayExist && !committed.commitDecisionDurable) {
      // The committing marker was definitely not published. Restore the
      // prior live state before removing the still-abortable prepared
      // journal; either failure leaves the authority unavailable. A
      // published-but-not-directory-synced marker is intentionally not
      // rolled back because startup must reconcile that uncertain
      // one-way decision.
      const auto rolledBack = activationBackend_->rollback(activated.receipt);
      completion.management = rolledBack.status;
      if (!rolledBack.success) {
        markUnreconciled();
        completion.errorCode = QStringLiteral("ApplyFailed");
        completion.errorMessage =
            QStringLiteral("The commit decision failed and live state could "
                           "not be rolled back");
        return completion;
      }
      if (!abortPrepared()) {
        completion.errorCode = QStringLiteral("ApplyFailed");
        completion.errorMessage = QStringLiteral(
            "The rolled-back transaction could not be safely aborted");
        return completion;
      }
      completion.errorCode = QStringLiteral("ApplyFailed");
      completion.errorMessage =
          committed.errorMessage.isEmpty()
              ? QStringLiteral(
                    "The compositor commit decision could not be persisted")
              : committed.errorMessage;
      return completion;
    }

    // Once the authoritative one-way decision exists, rolling live state
    // back could diverge from startup roll-forward. Preserve the journal
    // and expose an explicit unavailable/conflict tuple instead.
    markUnreconciled();
    completion.errorCode = QStringLiteral("ApplyFailed");
    completion.errorMessage =
        committed.errorMessage.isEmpty()
            ? QStringLiteral(
                  "The confirmed generation requires startup reconciliation")
            : committed.errorMessage;
    return completion;
  }

  const auto finalized = activationBackend_->finalizeCommitted(
      activated.receipt, generation.id);
  completion.snapshot = committed.snapshot;
  completion.management = finalized.status;
  const auto finalizationMatchesAuthority =
      finalized.success && finalized.status.state == ManagementState::Managed &&
      finalized.status.managedGeneration == generation.id;
  if (!finalizationMatchesAuthority) {
    // The authority decision is already durable and therefore one-way. Keep
    // the backend's bridge for startup finalization and never contradict the
    // committed tuple by rolling live state back or aborting the transaction.
    markUnreconciled();
    completion.errorCode = QStringLiteral("ApplyFailed");
    completion.errorMessage =
        finalized.errorMessage.isEmpty()
            ? QStringLiteral("The committed compositor generation could not be "
                             "durably finalized")
            : finalized.errorMessage;
    return completion;
  }

  completion.success = true;
  return completion;
}

void CompositorService::acceptCompletion(const Completion &completion) {
  if (completion.snapshot.available)
    acceptState(completion.snapshot, completion.management);
  else
    acceptState(completion.snapshot, completion.management, false,
                QStringLiteral("RecoveryRequired"), completion.errorMessage);
}

void CompositorService::acceptUnreconciled(
    const AuthoritySnapshot &authoritySnapshot,
    ManagementStatus liveStatus
) {
  auto unavailable = authoritySnapshot;
  unavailable.available = false;
  unavailable.writable = false;
  unavailable.loadState = QStringLiteral("unavailable");
  unavailable.applyState = QStringLiteral("failed");
  liveStatus.state = ManagementState::Conflict;
  liveStatus.entrypointKind = EntrypointKind::Unsafe;
  liveStatus.entrypointDigest.clear();
  liveStatus.managedGeneration.clear();
  liveStatus.managedNonce.clear();
  displayConfirmationState_ = QStringLiteral("failed");
  acceptState(unavailable, liveStatus, true, QStringLiteral("RecoveryRequired"),
              QStringLiteral("The display change could not be finalized."));
}

void CompositorService::acceptState(const AuthoritySnapshot &next,
                                    const ManagementStatus &nextManagement,
                                    const bool includeDisplayProperties,
                                    QString reasonCode, QString reason) {
  // Authority startup errors, such as a missing version reply or a busy
  // lease, do not imply an entrypoint conflict.
  const auto boundManagement =
      !next.available && nextManagement.state == ManagementState::Unmanaged
          && !reasonCode.isEmpty() && reasonCode != QStringLiteral("RecoveryRequired")
      ? nextManagement : authorityBoundManagement(
          next, nextManagement,
          displayConfirmation_
              ? QStringView(displayConfirmation_->generation) : QStringView()
      );
  QVariantMap changed;
  const auto insert = [&changed](const QString &name, const QVariant &value) {
    changed.insert(name, value);
  };

  const auto currentAvailable = available();
  const auto currentWritable = writable();
  const auto currentRevision = revision();
  const auto nextAvailable = next.available;
  const auto nextWritable = next.available && next.writable && !unsupportedRuntime_;
  const auto nextRevision = next.available ? next.revision : 0;

  if (reason.isEmpty() && !nextAvailable) {
    reasonCode = QStringLiteral("RecoveryRequired");
    reason = QStringLiteral("A compositor change could not be confirmed or restored.");
  } else if (reason.isEmpty() && boundManagement.state == ManagementState::Conflict) {
    reasonCode = QStringLiteral("EntrypointChanged");
    reason = boundManagement.entrypointProblem.isEmpty()
        ? QStringLiteral("Check hyprland.lua and the current managed generation before continuing.")
        : boundManagement.entrypointProblem;
  }
  if (!nextAvailable && reasonCode == QStringLiteral("RecoveryRequired"))
    reason = withAdvice(reason, QStringLiteral("Restart Compositor settings under Desktop services."));
  static const QRegularExpression controls(QStringLiteral("[\\p{Cc}\\p{Zl}\\p{Zp}]"));
  reason = reason.left(4608).replace(controls, QStringLiteral(" "));
  if (reasonCode_ != reasonCode || reason_ != reason) {
    reasonCode_ = reasonCode;
    reason_ = reason;
    insert(QStringLiteral("UnavailableReasonCode"), reasonCode_);
    insert(QStringLiteral("UnavailableReason"), reason_);
    if (!reason_.isEmpty()) qWarning().noquote() << reasonCode_ << reason_;
  }

  if (nextAvailable != currentAvailable) {
    insert(QStringLiteral("Available"), next.available);
  }
  if (nextWritable != currentWritable) {
    insert(QStringLiteral("Writable"), nextWritable);
  }
  if (nextRevision != currentRevision) {
    insert(QStringLiteral("Revision"),
           QVariant::fromValue<qulonglong>(nextRevision));
  }
  const auto previousLoadState = loadState();
  if (next.catalogDigest != snapshot_.catalogDigest) {
    insert(QStringLiteral("CatalogDigest"), next.catalogDigest);
  }
  if (next.actionCatalogDigest != snapshot_.actionCatalogDigest) {
    insert(QStringLiteral("ActionCatalogDigest"), next.actionCatalogDigest);
  }
  if (next.appliedRevision != snapshot_.appliedRevision) {
    insert(QStringLiteral("AppliedRevision"),
           QVariant::fromValue<qulonglong>(next.appliedRevision));
  }
  if (next.applyState != snapshot_.applyState) {
    insert(QStringLiteral("ApplyState"), next.applyState);
  }
  if (next.requiredActivation != snapshot_.requiredActivation) {
    insert(QStringLiteral("RequiredActivation"),
           requiredActivationName(next.requiredActivation));
  }
  if (next.generationDigest != snapshot_.generationDigest) {
    insert(QStringLiteral("GenerationDigest"), next.generationDigest);
  }
  if (next.stagedRevision != snapshot_.stagedRevision)
    insert(QStringLiteral("StagedRevision"), QVariant::fromValue<qulonglong>(next.stagedRevision));
  if (next.stagedGenerationDigest != snapshot_.stagedGenerationDigest)
    insert(QStringLiteral("StagedGenerationDigest"), next.stagedGenerationDigest);
  if (next.sessionConfigurationState != snapshot_.sessionConfigurationState)
    insert(QStringLiteral("SessionConfigurationState"), next.sessionConfigurationState);
  if (boundManagement.state != management_.state) {
    insert(QStringLiteral("ManagementState"),
           managementStateName(boundManagement.state));
  }
  if (boundManagement.entrypointDigest != management_.entrypointDigest) {
    insert(QStringLiteral("EntrypointDigest"), boundManagement.entrypointDigest);
  }
  if (includeDisplayProperties) appendDisplayProperties(changed);

  if (next != snapshot_ || boundManagement != management_) {
    ++sharedVisualAuthorityGeneration_;
  }
  if (pendingSharedVisualApplyRevision_
      && next.revision != *pendingSharedVisualApplyRevision_) {
    pendingSharedVisualApplyRevision_.reset();
    pendingSharedBorderApply_ = false;
    pendingSharedSpacingApply_ = false;
  }
  snapshot_ = next;
  if (unsupportedRuntime_) snapshot_.writable = false;
  management_ = boundManagement;
  if (loadState() != previousLoadState)
    insert(QStringLiteral("LoadState"), loadState());
  publishProperties(changed);
  scheduleSharedVisualReconcile();
}

void CompositorService::configureManagementMonitoring() {
  managementWatchPath_ = activationBackend_->managementWatchPath();
  if (managementWatchPath_.isEmpty()) {
    return;
  }
  managementWatchPath_ = QDir::cleanPath(managementWatchPath_);
  if (!QDir::isAbsolutePath(managementWatchPath_)) {
    managementWatchPath_.clear();
    return;
  }
  rearmManagementWatch();
  managementPollTimer_.start();
}

void CompositorService::rearmManagementWatch() {
  // Keep using the descriptor-based poll while a name is unsafe. Adding
  // a path watch through a replacement symlink would follow its target.
  if (management_.state == ManagementState::Conflict || managementWatchPath_.isEmpty()) {
    return;
  }
  const auto addFile = [this](const QString &path) {
    if (QFileInfo(path).isFile() &&
        !managementWatcher_.files().contains(path)) {
      managementWatcher_.addPath(path);
    }
  };
  const auto addDirectory = [this](const QString &path) {
    if (QFileInfo(path).isDir() &&
        !managementWatcher_.directories().contains(path)) {
      managementWatcher_.addPath(path);
    }
  };

  addFile(managementWatchPath_);
  const auto configRoot = QFileInfo(managementWatchPath_).dir().absolutePath();
  addDirectory(configRoot);
  // Keep a surviving watch across replacement of the config root itself.
  addDirectory(QFileInfo(configRoot).dir().absolutePath());
}

void CompositorService::refreshManagementStatus() {
  if (!authority_ || (!snapshot_.available && !displayConfirmation_)) {
    return;
  }
  if (displayConfirmation_) {
    if (displayConfirmation_->terminationStarted) return;
    const auto target = activationBackend_->verifyPendingTarget(
        displayConfirmation_->receipt, displayConfirmation_->generation
    );
    if (!target.success) {
      QString error;
      static_cast<void>(revertDisplayConfirmation(
          DisplayTerminalAction::Reverted, error
      ));
      rearmManagementWatch();
      return;
    }
    const auto live = authorityBoundManagement(
        snapshot_, target.status, displayConfirmation_->generation
    );
    if (live != management_) acceptState(snapshot_, target.status);
    rearmManagementWatch();
    return;
  }
  const auto status = activationBackend_->status();
  const auto live = authorityBoundManagement(snapshot_, status);
  if (snapshot_.stagedRevision != 0) {
    // Keep checking the entrypoint locally. An authenticated observation
    // survives an inconclusive query. Hyprland can leave the directory behind.
    const auto &directory = sessionObservation_.instanceDirectory;
    const bool lost = (!directory.isEmpty() && !QFileInfo(directory).isDir())
        || HyprlandIpcRuntime::processEnded(sessionObservation_.peerPid,
                                            sessionObservation_.processStartTime);
    if (lost) {
      authority_->forgetSessionConfiguration();
      sessionObservation_ = {};
    }
    const bool retryShortcut = sessionObservation_.retryShortcut;
    SessionConfigurationObservation observed;
    if (live.state == ManagementState::Managed
        && (live != management_ || sessionObservation_.retry.hasExpired())) {
      observed = activationBackend_->sessionConfiguration(250);
      observeStagedSession(observed);
    }
    if (lost || observed.conclusive() || live != management_) {
      auto current = authority_->snapshot();
      if (unsupportedRuntime_) current.writable = false;
      if (current != snapshot_ || live != management_) {
        acceptState(current, status);
      } else if (retryShortcut && observed.conclusive()) {
        upgradeDefaultCloseShortcut(&observed);
      }
    }
  } else if (live != management_) {
    acceptState(snapshot_, live);
  } else if (sessionObservation_.retryShortcut && sessionObservation_.retry.hasExpired()
             && live.state == ManagementState::Managed) {
    upgradeDefaultCloseShortcut();
  }
  rearmManagementWatch();
}

void CompositorService::publishProperties(const QVariantMap &changed) {
  if (changed.isEmpty()) {
    return;
  }
  auto signal = QDBusMessage::createSignal(
      objectPath, QStringLiteral("org.freedesktop.DBus.Properties"),
      QStringLiteral("PropertiesChanged"));
  signal.setArguments({interfaceName, changed, QStringList()});
  connection_.send(signal);
  emit propertiesPublished(changed);
}

void CompositorService::reportError(const QString &code,
                                    const QString &message) const {
  if (calledFromDBus()) {
    sendErrorReply(
        errorPrefix + boundedErrorCode(code, QStringLiteral("ApplyFailed")),
        message.isEmpty() ? QStringLiteral("The operation failed") : message);
  }
}

QString CompositorService::boundedErrorCode(const QString &code,
                                            const QString &fallback) {
  static const QSet<QString> allowed{
      QStringLiteral("Unavailable"),
      QStringLiteral("ReadOnly"),
      QStringLiteral("StaleRevision"),
      QStringLiteral("StaleCatalogDigest"),
      QStringLiteral("InvalidSnapshot"),
      QStringLiteral("RevisionExhausted"),
      QStringLiteral("PersistenceFailed"),
      QStringLiteral("AdoptionRequired"),
      QStringLiteral("EntrypointChanged"),
      QStringLiteral("ActivationRequired"),
      QStringLiteral("VerificationFailed"),
      QStringLiteral("ReloadFailed"),
      QStringLiteral("ApplyFailed"),
      QStringLiteral("RecoveryUnavailable"),
      QStringLiteral("RecoveryFailed"),
      QStringLiteral("RuntimeUnavailable"),
      QStringLiteral("UnsupportedVersion"),
      QStringLiteral("InvalidDisplayProfile"),
      QStringLiteral("DisplayScopeConflict"),
      QStringLiteral("ConfirmationPending"),
      QStringLiteral("DisplayTopologyChanged"),
      QStringLiteral("InvalidCaller"),
      QStringLiteral("NoDisplayConfirmation"),
      QStringLiteral("ConfirmationExpired"),
      QStringLiteral("ControlledByHyprShelld"),
  };
  return allowed.contains(code) ? code : fallback;
}

} // namespace HyprShelld::Compositor
