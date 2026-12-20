#include "wallpaper_controller.h"
#include "transition_policy.h"
#include <QDBusArgument>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDBusVariant>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QUuid>
#include <functional>
#include <sys/stat.h>

namespace HyprShelld {
namespace {
const QString manager = QStringLiteral("org.freedesktop.systemd1");
const QString managerPath = QStringLiteral("/org/freedesktop/systemd1");
const QString managerInterface =
    QStringLiteral("org.freedesktop.systemd1.Manager");
const QString properties = QStringLiteral("org.freedesktop.DBus.Properties");
const QString unitPath = QStringLiteral(
    "/org/freedesktop/systemd1/unit/hyprshelld_2dhyprpaper_2eservice");
const QString targetPath =
    QStringLiteral("/org/freedesktop/systemd1/unit/hyprshelld_2etarget");
const QString configService = QStringLiteral("org.hyprshelld.Config1");
const QString configPath = QStringLiteral("/org/hyprshelld/Config1");
bool sameRuntimeAssignment(WallpaperAssignment left, WallpaperAssignment right) {
  // Scheduling and pause change future selection, not the image currently
  // submitted to hyprpaper. Keep inactive automation preferences as data.
  left.rotation.schedule = right.rotation.schedule;
  left.rotation.intervalMinutes = right.rotation.intervalMinutes;
  left.rotation.dailyTime = right.rotation.dailyTime;
  left.rotation.paused = right.rotation.paused;
  return left == right;
}
bool sameRuntimePreferences(const WallpaperConfig &left,
                            const WallpaperConfig &right) {
  // The folder library belongs to Settings. Saving its list must not retry a
  // failed renderer or interrupt/reapply otherwise unchanged assignments.
  if (left.enabled != right.enabled || !sameRuntimeAssignment(left.defaultAssignment, right.defaultAssignment)
      || left.outputs.keys() != right.outputs.keys()) return false;
  for (auto it = left.outputs.cbegin(); it != left.outputs.cend(); ++it)
    if (!sameRuntimeAssignment(it.value(), right.outputs.value(it.key()))) return false;
  return true;
}
void call(QObject *context, const QDBusConnection &bus, const QString &service,
          const QString &path, const QString &interface, const QString &method,
          const QVariantList &arguments,
          std::function<void(const QDBusMessage &)> done) {
  auto message =
      QDBusMessage::createMethodCall(service, path, interface, method);
  message.setAutoStartService(false);
  message.setArguments(arguments);
  auto *watcher =
      new QDBusPendingCallWatcher(bus.asyncCall(message, 3000), context);
  QObject::connect(watcher, &QDBusPendingCallWatcher::finished, context,
                   [watcher, done = std::move(done)] {
                     auto reply = watcher->reply();
                     watcher->deleteLater();
                     done(reply);
                   });
}
QVariantMap mapReply(const QDBusMessage &reply) {
  if (reply.type() == QDBusMessage::ErrorMessage ||
      reply.arguments().size() != 1)
    return {};
  return qdbus_cast<QVariantMap>(reply.arguments().first());
}
QByteArray imageIdentity(const QString &path) {
  struct stat info{};
  if (::stat(QFile::encodeName(path).constData(), &info) != 0)
    return {};
  return QByteArray::number(qulonglong(info.st_dev)) + ':' +
         QByteArray::number(qulonglong(info.st_ino)) + ':' +
         QByteArray::number(qlonglong(info.st_size)) + ':' +
         QByteArray::number(qlonglong(info.st_mtim.tv_sec)) + ':' +
         QByteArray::number(qlonglong(info.st_mtim.tv_nsec)) + ':' +
         QByteArray::number(qlonglong(info.st_ctim.tv_sec)) + ':' +
         QByteArray::number(qlonglong(info.st_ctim.tv_nsec));
}
} // namespace
WallpaperController::WallpaperController(QDBusConnection connection,
                                         QObject *parent,
                                         const QString &ipcHelper,
                                         const QString &imageHelper,
                                         const QString &displayExecutable,
                                         WallpaperRotationController::Clock clock)
    : QObject(parent), connection_(std::move(connection)),
      paper_(nullptr, ipcHelper), media_(nullptr, imageHelper),
      discovery_(nullptr, displayExecutable), rotations_(this, imageHelper, std::move(clock)) {
  connect(&rotations_, &WallpaperRotationController::changed, this, [this] { publish(); });
  connect(&rotations_, &WallpaperRotationController::selectionChanged, this, [this] {
    forceApply_ = true;
    pendingRotationApply_ = true;
    configureSourceWatches(rotationRuntimeActive_);
    applyPlan();
  });
  connect(&rotations_, &WallpaperRotationController::settled, this, &WallpaperController::applyPlan);
  presentationTimer_.setSingleShot(true);
  connect(&presentationTimer_, &QTimer::timeout, this, [this] {
    presentationFinished(presentationToken_, false,
        QStringLiteral("Animation timed out. The static wallpaper path remains available."));
  });
  startupTimer_.setSingleShot(true);
  sourceTimer_.setSingleShot(true);
  sourceTimer_.setInterval(150);
  connect(&sourceWatcher_, &QFileSystemWatcher::fileChanged, this,
          [this] { sourceTimer_.start(); });
  connect(&sourceWatcher_, &QFileSystemWatcher::directoryChanged, this,
          [this] { sourceTimer_.start(); });
  connect(&sourceTimer_, &QTimer::timeout, this,
          &WallpaperController::refreshSources);
  connect(&startupTimer_, &QTimer::timeout, this, [this] {
    unitOperation_ = false;
    startupTimedOut_ = true;
    reconcile();
  });
  connect(&paper_, &HyprpaperClient::readyChanged, this, [this](bool ready) {
    if (ready && configAvailable_ && config_.enabled) {
      configureRotations(!displayRefreshPending_);
      applyPlan();
    }
  });
  connect(&paper_, &HyprpaperClient::connectionFailed, this,
          [this](const QString &reason) {
            cancelPresentation();
            queue_.clear();
            media_.cancel();
            rotations_.suspend();
            rotationRuntimeActive_ = false;
            publish(
                QStringLiteral("failed"),
                QStringLiteral("Cannot reach the owned hyprpaper process: %1")
                    .arg(reason));
          });
  connect(&paper_, &HyprpaperClient::activeWallpaper, this,
          [this](const QString &monitor, const QString &path) {
            reported_[monitor] = path;
            if (rotationRuntimeActive_) configureRotations(true);
            for (auto &value : outputs_) {
              auto row = value.toMap();
              if (row.value("name").toString() == monitor) {
                row["reportedPath"] = path;
                value = row;
              }
            }
            publish();
          });
  connect(&paper_, &HyprpaperClient::requestFinished, this,
          [this](quint64 token, bool success, const QString &reason) {
            if (token != applyToken_ || currentOutput_.isEmpty())
              return;
            for (auto &value : outputs_) {
              auto row = value.toMap();
              if (row.value("name").toString() != currentOutput_)
                continue;
              row["status"] = success ? currentFallback_
                                            ? QStringLiteral("fallback")
                                            : QStringLiteral("accepted")
                                      : QStringLiteral("failed");
              row["message"] =
                  success
                      ? currentFallback_
                            ? QStringLiteral(
                                  "The display image is unavailable; hyprpaper "
                                  "accepted the configured default image.")
                            : QStringLiteral(
                                  "Accepted by hyprpaper; this is not a "
                                  "frame-presentation receipt.")
                      : reason;
              value = row;
            }
            if (success) {
              acceptedAssignments_[currentOutput_] = {.path = currentPath_, .fit = currentFit_};
              acceptedIdentities_[currentOutput_] = currentIdentity_;
              rotations_.accepted(assignmentKey(currentOutput_, currentFallback_), currentPath_);
            } else {
              rotations_.rejected(assignmentKey(currentOutput_, currentFallback_), currentPath_, reason);
            }
            if (success && !presentationToken_.isEmpty()) {
              const auto token = presentationToken_;
              presentationPhase_ = QStringLiteral("running");
              transitionStatus_ = QStringLiteral("running");
              transitionMessage_ = QStringLiteral("Animating the wallpaper change.");
              publish();
              call(this, connection_, wallpaperPresentationService, wallpaperPresentationPath,
                  wallpaperPresentationService, "Begin", {token}, [this, token](const QDBusMessage &reply) {
                    if (token != presentationToken_) return;
                    if (reply.type() == QDBusMessage::ErrorMessage || reply.arguments().size() != 1
                        || reply.arguments().first().metaType().id() != QMetaType::Bool
                        || !reply.arguments().first().toBool())
                      presentationFinished(token, false, QStringLiteral("Animation surface unavailable; hyprpaper accepted the static change."));
                  });
            } else {
              cancelPresentation();
              finishImage();
            }
          });
  connect(&media_, &WallpaperMediaProbe::finished, this,
          [this](uint token, const QString &path, bool valid,
                 const QString &message) {
            if (token != validationToken_ || currentOutput_.isEmpty())
              return;
            if (valid) {
              validated_.insert(path);
              const auto assignment =
                  currentFallback_
                      ? config_.defaultAssignment
                      : config_.outputs.value(currentOutput_,
                                              config_.defaultAssignment);
              startImage(path, assignment.fit);
            } else {
              rotations_.rejected(assignmentKey(currentOutput_, currentFallback_), path, message);
              const auto fallbackPath = assignmentPath({});
              if (!currentFallback_ &&
                  config_.outputs.contains(currentOutput_) &&
                  reported_.value(currentOutput_).isEmpty() &&
                  !fallbackPath.isEmpty() && fallbackPath != path) {
                currentFallback_ = true;
                validationToken_ = validatePath(fallbackPath);
                return;
              }
              for (auto &value : outputs_) {
                auto row = value.toMap();
                if (row.value("name").toString() == currentOutput_) {
                  row["status"] = QStringLiteral("missing-image");
                  row["message"] = message;
                  value = row;
                }
              }
              currentOutput_.clear();
              nextImage();
            }
          });
  connect(&discovery_, &WallpaperDisplayDiscovery::finished, this,
          [this](const QVariantList &displays, const QString &error) {
            displayRefreshPending_ = false;
            if (!error.isEmpty()) {
              invalidatePlan();
              if (configAvailable_ && config_.enabled &&
                  status_ != "shell-stopped")
                publish(QStringLiteral("unavailable"), error);
              return;
            }
            QJsonObject geometry;
            for (const auto &display : displays) {
              const auto name = display.toMap().value("name").toString();
              geometry.insert(name, QJsonObject::fromVariantMap(discovery_.geometryForOutput(name)));
            }
            const auto geometryBytes = QJsonDocument(geometry).toJson(QJsonDocument::Compact);
            const bool changed = displays_ != displays || displayGeometry_ != geometryBytes;
            displayGeometry_ = geometryBytes;
            displays_ = displays;
            publish();
            if (configAvailable_ && config_.enabled && changed) {
              invalidatePlan();
              reconcile();
            } else if (forceApply_ && paper_.isReady()) {
              configureRotations(true);
              applyPlan();
            }
          });
  connect(&events_, &QLocalSocket::readyRead, this, [this] {
    eventBytes_ += events_.readAll();
    if (eventBytes_.size() > 64 * 1024) {
      eventBytes_.clear();
      RefreshDisplays();
      return;
    }
    bool changed = false;
    while (eventBytes_.contains('\n')) {
      const auto end = eventBytes_.indexOf('\n');
      const auto line = eventBytes_.first(end);
      eventBytes_.remove(0, end + 1);
      changed |= line.startsWith("monitoradded>>") ||
                 line.startsWith("monitoraddedv2>>") ||
                 line.startsWith("monitorremoved>>") ||
                 line.startsWith("monitorremovedv2>>");
    }
    if (changed)
      RefreshDisplays();
  });
  connect(&events_, &QLocalSocket::disconnected, this, [this] {
    if (configAvailable_ && config_.enabled)
      publish(QStringLiteral("unavailable"),
              QStringLiteral(
                  "Display event connection closed. Retry to reconnect."));
  });
}
void WallpaperController::start() {
  if (started_)
    return;
  started_ = true;
  connection_.connect(wallpaperPresentationService, wallpaperPresentationPath,
      wallpaperPresentationService, "Ready", this, SLOT(presentationReady(QString,bool,QString)));
  connection_.connect(wallpaperPresentationService, wallpaperPresentationPath,
      wallpaperPresentationService, "Finished", this, SLOT(presentationFinished(QString,bool,QString)));
  auto *presenterWatcher = new QDBusServiceWatcher(wallpaperPresentationService, connection_,
      QDBusServiceWatcher::WatchForOwnerChange, this);
  connect(presenterWatcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
      [this](const QString &, const QString &, const QString &) {
        if (!presentationToken_.isEmpty()) presentationFinished(presentationToken_, false,
            QStringLiteral("The wallpaper animation surface stopped. Using the static renderer."));
      });
  connection_.connect(configService, configPath, properties,
                      QStringLiteral("PropertiesChanged"), this,
                      SLOT(configChanged(QString, QVariantMap, QStringList)));
  connection_.connect(manager, targetPath, properties,
                      QStringLiteral("PropertiesChanged"), this,
                      SLOT(targetChanged(QString, QVariantMap, QStringList)));
  connection_.connect(manager, unitPath, properties,
                      QStringLiteral("PropertiesChanged"), this,
                      SLOT(unitChanged(QString, QVariantMap, QStringList)));
  connection_.connect(
      manager, managerPath, managerInterface, QStringLiteral("JobRemoved"),
      this, SLOT(jobRemoved(uint, QDBusObjectPath, QString, QString)));
  auto *watcher =
      new QDBusServiceWatcher(configService, connection_,
                              QDBusServiceWatcher::WatchForOwnerChange, this);
  connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
          [this](const QString &, const QString &, const QString &owner) {
            ++configRequest_;
            ++generation_;
            configAvailable_ = false;
            effectiveAppearanceMode_.clear();
            invalidatePlan();
            if (owner.isEmpty()) {
              configureSourceWatches(false);
              publish(
                  QStringLiteral("unavailable"),
                  QStringLiteral("Saved wallpaper settings are unavailable; "
                                 "the existing wallpaper is retained."));
            } else
              fetchConfig();
          });
  fetchConfig();
}
QString WallpaperController::snapshotJson() const {
  return QString::fromUtf8(
      QJsonDocument(
          QJsonObject{{"status", status_},
                      {"message", message_},
                      {"revision", revision_},
                      {"transitionStatus", transitionStatus_},
                      {"transitionMessage", transitionMessage_},
                      {"rotations", rotations_.snapshot()},
                      {"displays", QJsonArray::fromVariantList(displays_)},
                      {"outputs", QJsonArray::fromVariantList(outputs_)}})
          .toJson(QJsonDocument::Compact));
}
void WallpaperController::publish(const QString &status,
                                  const QString &message) {
  if (!status.isEmpty()) {
    status_ = status;
    message_ = message;
  }
  emit SnapshotChanged(snapshotJson());
}
QString WallpaperController::socketPath() const {
  const auto runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
  const auto instance = qEnvironmentVariable("HYPRLAND_INSTANCE_SIGNATURE");
  if (!runtime.startsWith('/') ||
      !QRegularExpression("^[A-Za-z0-9_-]{1,128}$").match(instance).hasMatch())
    return {};
  return runtime + "/hypr/" + instance + "/.hyprpaper.sock";
}
void WallpaperController::invalidatePlan() {
  pendingRotationApply_ = false;
  rotationOnlyApply_ = false;
  rotations_.suspend();
  rotations_.setApplying(false);
  rotationRuntimeActive_ = false;
  cancelPresentation();
  ++applyToken_;
  ++validationToken_;
  currentOutput_.clear();
  queue_.clear();
  validated_.clear();
  media_.cancel();
  paper_.disconnectFromServer();
  forceApply_ = true;
}
void WallpaperController::configureSourceWatches(bool enabled) {
  QStringList paths;
  if (enabled) {
    paths.append(assignmentPath({}));
    for (auto it = config_.outputs.cbegin(); it != config_.outputs.cend(); ++it)
      paths.append(assignmentPath(it.key()));
    paths.removeAll(QString{});
    paths.removeDuplicates();
    paths.sort();
  }
  if (paths != sourceIdentities_.keys()) {
    sourceTimer_.stop();
    if (!sourceWatcher_.files().isEmpty())
      sourceWatcher_.removePaths(sourceWatcher_.files());
    if (!sourceWatcher_.directories().isEmpty())
      sourceWatcher_.removePaths(sourceWatcher_.directories());
    sourceIdentities_.clear();
    for (const auto &path : paths)
      sourceIdentities_.insert(path, imageIdentity(path));
  }
  // Watch exact files and their immediate parents for atomic replacement or
  // recreation. No directory enumeration, recursive watch, or idle polling.
  for (const auto &path : paths) {
    const QFileInfo info(path);
    if (info.isFile() && !sourceWatcher_.files().contains(path))
      sourceWatcher_.addPath(path);
    const auto parent = info.absolutePath();
    if (QFileInfo(parent).isDir() &&
        !sourceWatcher_.directories().contains(parent))
      sourceWatcher_.addPath(parent);
  }
}
QString WallpaperController::assignmentKey(const QString &output, bool fallback) const {
  return !fallback && config_.outputs.contains(output) ? output : QString{};
}
QString WallpaperController::assignmentPath(const QString &key) const {
  const auto assignment = key.isEmpty() ? config_.defaultAssignment : config_.outputs.value(key);
  return assignment.mode == "rotation" ? rotations_.selectedPath(key)
      : wallpaperPathForAppearance(assignment, effectiveAppearanceMode_);
}
uint WallpaperController::validatePath(const QString &path) {
  const auto key = assignmentKey(currentOutput_, currentFallback_);
  const auto assignment = key.isEmpty() ? config_.defaultAssignment : config_.outputs.value(key);
  return assignment.mode == "rotation"
      ? media_.validateLibraryEntry(path, rotations_.sourceIdentity(key)) : media_.validate(path);
}
void WallpaperController::configureRotations(bool active) {
  rotationRuntimeActive_ = active && configAvailable_ && config_.enabled && paper_.isReady()
      && !displayRefreshPending_ && !(usesAppearance() && effectiveAppearanceMode_.isEmpty());
  QMap<QString, WallpaperAssignment> assignments;
  if (config_.defaultAssignment.mode == "rotation") assignments.insert({}, config_.defaultAssignment);
  for (auto it = config_.outputs.cbegin(); it != config_.outputs.cend(); ++it)
    if (it->mode == "rotation") assignments.insert(it.key(), it.value());
  QSet<QString> eligible;
  QMap<QString, QString> reported;
  if (rotationRuntimeActive_) {
    for (const auto &display : displays_) {
      const auto output = display.toMap().value("name").toString();
      if (assignments.contains(output)) eligible.insert(output);
      const auto key = assignmentKey(output);
      if (assignments.contains(key) && !reported_.value(output).isEmpty() && !reported.contains(key))
        reported.insert(key, reported_.value(output));
    }
    if (!displays_.isEmpty() && assignments.contains(QString{})) eligible.insert({});
  }
  rotations_.configure(assignments, eligible, reported);
}
bool WallpaperController::StepRotation(const QString &assignment, int direction, const QString &expectedRevision) {
  if (!configAvailable_ || !config_.enabled || !rotationRuntimeActive_ || expectedRevision != revision_
      || revision_.isEmpty() || !paper_.isReady() || displayRefreshPending_ || reconciling_
      || unitOperation_ || !currentOutput_.isEmpty() || !queue_.isEmpty()) return false;
  return rotations_.step(assignment, direction);
}
void WallpaperController::refreshSources() {
  if (!configAvailable_ || !config_.enabled || status_ == "shell-stopped")
    return;
  bool changed = false;
  for (auto it = sourceIdentities_.begin(); it != sourceIdentities_.end();
       ++it) {
    const auto identity = imageIdentity(it.key());
    if (identity != it.value()) {
      changed = true;
      it.value() = identity;
    }
  }
  configureSourceWatches(true);
  if (changed) {
    invalidatePlan();
    reconcile();
  }
}
void WallpaperController::configChanged(const QString &interface,
                                        const QVariantMap &changed,
                                        const QStringList &invalidated) {
  if (interface != configService)
    return;
  const bool wallpaperChanged = changed.contains("WallpaperJson") ||
                                invalidated.contains("WallpaperJson");
  bool runtimeChanged = wallpaperChanged;
  if (configAvailable_ && !invalidated.contains("WallpaperJson") &&
      changed.value("WallpaperJson").metaType().id() == QMetaType::QString) {
    QString error;
    const auto candidate = wallpaperConfigFromJson(
        changed.value("WallpaperJson").toString(), error);
    if (candidate && sameRuntimePreferences(config_, *candidate))
      runtimeChanged = false;
  }
  const bool appearanceChanged =
      invalidated.contains("EffectiveAppearanceMode") ||
      (changed.contains("EffectiveAppearanceMode") &&
       (changed.value("EffectiveAppearanceMode").metaType().id() !=
            QMetaType::QString ||
        changed.value("EffectiveAppearanceMode").toString() !=
            effectiveAppearanceMode_));
  if (runtimeChanged) {
    invalidatePlan();
    configAvailable_ = false;
    ++generation_;
  } else if (appearanceChanged && usesAppearance()) {
    // Stop stale preparation immediately, before the authoritative refresh.
    // The renderer itself stays running with its previously accepted image.
    invalidatePlan();
    effectiveAppearanceMode_.clear();
    appearanceRefreshPending_ = true;
    ++generation_;
  }
  if (wallpaperChanged || appearanceChanged || changed.contains("Revision") ||
      invalidated.contains("Revision"))
    fetchConfig();
}
void WallpaperController::targetChanged(const QString &interface,
                                        const QVariantMap &changed,
                                        const QStringList &invalidated) {
  // Looking up an inactive renderer can load and immediately unload the
  // unit. systemd then republishes the target's unchanged ActiveState.
  if (interface != QStringLiteral("org.freedesktop.systemd1.Unit"))
    return;
  if (invalidated.contains("ActiveState")) {
    targetState_.clear();
  } else {
    const auto state = changed.value("ActiveState").toString();
    if (state.isEmpty() || state == targetState_)
      return;
    targetState_ = state;
  }
  invalidatePlan();
  ++generation_;
  reconcile();
}

void WallpaperController::unitChanged(const QString &,
                                      const QVariantMap &changed,
                                      const QStringList &invalidated) {
  if (!invalidated.contains("ActiveState") && !invalidated.contains("MainPID")
      && !changed.contains("ActiveState") && !changed.contains("MainPID"))
    return;
  invalidatePlan();
  ++generation_;
  reconcile();
}
void WallpaperController::jobRemoved(uint, const QDBusObjectPath &,
                                     const QString &unit, const QString &) {
  if (unit != "hyprshelld-hyprpaper.service" && unit != "hyprshelld.target")
    return;
  unitOperation_ = false;
  startupTimer_.stop();
  reconcile();
}
void WallpaperController::fetchConfig() {
  const auto request = ++configRequest_;
  call(this, connection_, configService, configPath, properties,
       QStringLiteral("GetAll"), {configService},
       [this, request](const QDBusMessage &reply) {
         if (request != configRequest_)
           return;
         const auto values = mapReply(reply);
         const auto json = values.value("WallpaperJson").toString();
         QString error;
         const auto parsed = wallpaperConfigFromJson(json, error);
         if (!parsed ||
             values.value("WallpaperJson").metaType().id() !=
                 QMetaType::QString ||
             values.value("Revision").metaType().id() != QMetaType::ULongLong) {
           configAvailable_ = false;
           invalidatePlan();
           configureSourceWatches(false);
           ++generation_;
           publish(QStringLiteral("unavailable"),
                   QStringLiteral("Saved wallpaper settings are unavailable."));
           return;
         }
         const bool changed = !configAvailable_ ||
                              !sameRuntimePreferences(config_, *parsed);
         const auto modeValue = values.value("EffectiveAppearanceMode");
         const auto mode = modeValue.metaType().id() == QMetaType::QString &&
                                   (modeValue.toString() == "light" ||
                                    modeValue.toString() == "dark")
                               ? modeValue.toString()
                               : QString{};
         const bool appearanceChanged = mode != effectiveAppearanceMode_;
         // Invalidating the shared mode clears it before this read. Even an
         // unavailable result must settle that invalidation, but unrelated
         // folder/revision saves must not retry pending or failed renderer IPC.
         const bool appearanceRefreshPending = appearanceRefreshPending_;
         appearanceRefreshPending_ = false;
         configAvailable_ = true;
         config_ = *parsed;
         effectiveAppearanceMode_ = mode;
         revision_ = QString::number(values.value("Revision").toULongLong());
         configureRotations(rotationRuntimeActive_);
         if (changed || (usesAppearance() &&
                         (appearanceChanged || appearanceRefreshPending))) {
           invalidatePlan();
           if (changed) {
             explicitRetry_ = true;
             startupTimedOut_ = false;
           }
           reconcile();
         } else
           publish();
       });
}
bool WallpaperController::usesAppearance() const {
  if (config_.defaultAssignment.mode == "appearance")
    return true;
  for (const auto &assignment : config_.outputs)
    if (assignment.mode == "appearance")
      return true;
  return false;
}
void WallpaperController::Retry() {
  explicitRetry_ = true;
  startupTimedOut_ = false;
  invalidatePlan();
  rotations_.retry();
  fetchConfig();
  reconcile();
  RefreshDisplays();
}
void WallpaperController::RefreshDisplays() { displayRefreshPending_ = true; discovery_.refresh(); }
void WallpaperController::reconcile() {
  if (!configAvailable_)
    return;
  if (reconciling_) {
    reconcileAgain_ = true;
    return;
  }
  reconciling_ = true;
  const auto generation = ++generation_;
  call(this, connection_, manager, targetPath, properties,
       QStringLiteral("GetAll"),
       {QStringLiteral("org.freedesktop.systemd1.Unit")},
       [this, generation](const QDBusMessage &reply) {
         if (reply.type() == QDBusMessage::ErrorMessage ||
             mapReply(reply).value("ActiveState").metaType().id() !=
                 QMetaType::QString) {
           reconciling_ = false;
           if (generation == generation_) {
             invalidatePlan();
             configureSourceWatches(false);
             publish(QStringLiteral("unavailable"),
                     QStringLiteral(
                         "Cannot read the HyprShelld target state from the "
                         "user service manager. Retry when it is available."));
           }
           if (reconcileAgain_ && configAvailable_) {
             reconcileAgain_ = false;
             QTimer::singleShot(0, this, &WallpaperController::reconcile);
           }
           return;
         }
         const auto state = mapReply(reply).value("ActiveState").toString();
         if (generation == generation_) targetState_ = state;
         checkUnit(generation, state == "active");
       });
}
void WallpaperController::checkUnit(quint64 generation, bool targetActive) {
  call(this, connection_, manager, unitPath, properties,
       QStringLiteral("GetAll"),
       {QStringLiteral("org.freedesktop.systemd1.Unit")},
       [this, generation, targetActive](const QDBusMessage &reply) {
         const auto values = mapReply(reply);
         const auto state = values.value("ActiveState").toString();
         call(
             this, connection_, manager, unitPath, properties,
             QStringLiteral("GetAll"),
             {QStringLiteral("org.freedesktop.systemd1.Service")},
             [this, generation, targetActive,
              state](const QDBusMessage &serviceReply) {
               reconciling_ = false;
               if (generation != generation_ || !configAvailable_) {
                 if (reconcileAgain_ && configAvailable_) {
                   reconcileAgain_ = false;
                   QTimer::singleShot(0, this, &WallpaperController::reconcile);
                 }
                 return;
               }
               const auto pid =
                   mapReply(serviceReply).value("MainPID").toLongLong();
               const bool changed = ownedPid_ != pid || unitState_ != state;
               if (ownedPid_ != pid) {
                 reported_.clear();
                 acceptedAssignments_.clear(); acceptedIdentities_.clear();
               }
               ownedPid_ = pid;
               unitState_ = state;
               if (!config_.enabled || !targetActive) {
                 invalidatePlan();
                 configureSourceWatches(false);
                 events_.abort();
                 if (!unitOperation_)
                   startupTimer_.stop();
                 publish(config_.enabled ? QStringLiteral("shell-stopped")
                                         : QStringLiteral("off"),
                         config_.enabled
                             ? QStringLiteral("Saved. Wallpaper will apply "
                                              "when HyprShelld runs.")
                             : QStringLiteral("Wallpaper management is off; "
                                              "saved choices are retained."));
                 if (state == "active" || state == "activating") {
                   if (startupTimedOut_) {
                     publish(QStringLiteral("failed"),
                             QStringLiteral("The HyprShelld-owned wallpaper "
                                            "service did not stop in time. "
                                            "Check its status, then Retry."));
                   } else if (!unitOperation_) {
                     controlUnit(false);
                   }
                 }
               } else if (usesAppearance() &&
                          effectiveAppearanceMode_.isEmpty()) {
                 invalidatePlan();
                 configureSourceWatches(false);
                 publish(
                     QStringLiteral("unavailable"),
                     QStringLiteral(
                         "The shared appearance mode is unavailable. Wallpaper "
                         "changes are paused and the existing image is "
                         "retained."));
               } else if (socketPath().isEmpty()) {
                 publish(
                     QStringLiteral("unavailable"),
                     QStringLiteral("No valid Hyprland session is available."));
               } else if (state == "active" && pid > 0) {
                 configureSourceWatches(true);
                 startupTimer_.stop();
                 unitOperation_ = false;
                 if (events_.state() == QLocalSocket::UnconnectedState) {
                   eventBytes_.clear();
                   events_.connectToServer(
                       socketPath().chopped(
                           QStringLiteral(".hyprpaper.sock").size()) +
                           ".socket2.sock",
                       QIODevice::ReadOnly);
                 }
                 if (changed || forceApply_) {
                   ++applyToken_;
                   currentOutput_.clear();
                   queue_.clear();
                   media_.cancel();
                   publish(QStringLiteral("starting"),
                           QStringLiteral(
                               "Connecting to the owned hyprpaper process."));
                   displayRefreshPending_ = true;
                   paper_.connectToServer(socketPath(), pid);
                   discovery_.refresh();
                 }
               } else if (startupTimedOut_) {
                 publish(QStringLiteral("failed"),
                         QStringLiteral(
                             "The wallpaper service did not become ready in "
                             "time. Check its status, then Retry."));
               } else if (state == "activating" || unitOperation_) {
                 if (!startupTimer_.isActive())
                   startupTimer_.start(5000);
                 publish(QStringLiteral("starting"),
                         QStringLiteral("Starting hyprpaper."));
               } else if (state == "failed" && !explicitRetry_) {
                 publish(QStringLiteral("failed"),
                         QStringLiteral(
                             "The wallpaper service failed. Resolve the "
                             "dependency or socket conflict, then Retry."));
               } else {
                 struct stat info{};
                 const auto socket = QFile::encodeName(socketPath());
                 if (lstat(socket.constData(), &info) == 0 || errno != ENOENT)
                   publish(
                       QStringLiteral("external-owner"),
                       QStringLiteral("An existing hyprpaper socket blocks "
                                      "startup. HyprShelld will not replace it "
                                      "or stop another wallpaper service."));
                 else if (!unitOperation_) {
                   explicitRetry_ = false;
                   controlUnit(true);
                 }
               }
               if (reconcileAgain_) {
                 reconcileAgain_ = false;
                 QTimer::singleShot(0, this, &WallpaperController::reconcile);
               }
             });
       });
}
void WallpaperController::controlUnit(bool start) {
  unitOperation_ = true;
  publish(QStringLiteral("starting"),
          start ? QStringLiteral("Starting hyprpaper.")
                : QStringLiteral(
                      "Stopping the HyprShelld-owned wallpaper service."));
  call(this, connection_, manager, managerPath, managerInterface,
       start ? QStringLiteral("StartUnit") : QStringLiteral("StopUnit"),
       {QStringLiteral("hyprshelld-hyprpaper.service"),
        QStringLiteral("replace")},
       [this](const QDBusMessage &reply) {
         if (reply.type() == QDBusMessage::ErrorMessage) {
           unitOperation_ = false;
           publish(QStringLiteral("failed"),
                   QStringLiteral(
                       "The owned wallpaper service is unavailable. Check the "
                       "installed hyprpaper dependency and unit, then Retry."));
         } else {
           startupTimer_.start(5000);
           reconcile();
         }
       });
}
void WallpaperController::applyPlan() {
  if (!configAvailable_ || !config_.enabled || !paper_.isReady() ||
      !forceApply_ || !currentOutput_.isEmpty() || rotations_.busy() || displayRefreshPending_
      || (usesAppearance() && effectiveAppearanceMode_.isEmpty()))
    return;
  rotations_.setApplying(true);
  rotationOnlyApply_ = pendingRotationApply_;
  pendingRotationApply_ = false;
  forceApply_ = false;
  ++applyToken_;
  media_.cancel();
  currentOutput_.clear();
  queue_.clear();
  outputs_.clear();
  validated_.clear();
  for (const auto &display : displays_) {
    const auto name = display.toMap().value("name").toString();
    const auto assignment =
        config_.outputs.value(name, config_.defaultAssignment);
    outputs_.append(QVariantMap{
        {"name", name},
        {"path",
         assignmentPath(assignmentKey(name))},
        {"fit", assignment.fit},
        {"reportedPath", reported_.value(name)},
        {"status", QStringLiteral("pending")},
        {"message", QString{}}});
    queue_.append(name);
  }
  nextImage();
}
void WallpaperController::nextImage() {
  if (!configAvailable_ || !config_.enabled || !paper_.isReady() ||
      (usesAppearance() && effectiveAppearanceMode_.isEmpty()))
    return;
  if (queue_.isEmpty()) {
    rotations_.setApplying(false);
    bool failed = false;
    for (const auto &value : outputs_)
      failed |= value.toMap().value("status").toString() != "accepted";
    publish(
        outputs_.isEmpty() ? QStringLiteral("unavailable")
        : failed           ? QStringLiteral("partial")
                           : QStringLiteral("ready"),
        outputs_.isEmpty()
            ? QStringLiteral("No connected displays are available.")
        : failed
            ? QStringLiteral(
                  "Some images were not applied. Existing rendered images are "
                  "retained where possible; Retry after correcting the source.")
            : QStringLiteral(
                  "Wallpaper requests accepted by hyprpaper. Reported paths do "
                  "not verify fit or frame presentation."));
    if (forceApply_) QTimer::singleShot(0, this, &WallpaperController::applyPlan);
    return;
  }
  currentOutput_ = queue_.takeFirst();
  currentFallback_ = false;
  const auto assignment =
      config_.outputs.value(currentOutput_, config_.defaultAssignment);
  const auto path = assignmentPath(assignmentKey(currentOutput_));
  publish(QStringLiteral("applying"),
          QStringLiteral("Validating and applying saved wallpaper choices."));
  if (validated_.contains(path)) {
    startImage(path, assignment.fit);
  } else
    validationToken_ = validatePath(path);
}

void WallpaperController::startImage(const QString &path, const QString &fit) {
  currentPath_ = path; currentFit_ = fit; currentIdentity_ = imageIdentity(path);
  const auto old = acceptedAssignments_.value(currentOutput_);
  if (rotationOnlyApply_ && old.path == path && old.fit == fit
      && reported_.value(currentOutput_) == path
      && acceptedIdentities_.value(currentOutput_) == currentIdentity_) {
    for (auto &value : outputs_) {
      auto row = value.toMap();
      if (row.value("name").toString() != currentOutput_) continue;
      row["status"] = QStringLiteral("accepted");
      row["message"] = QStringLiteral("The unchanged wallpaper was already accepted by hyprpaper.");
      value = row;
    }
    rotations_.accepted(assignmentKey(currentOutput_, currentFallback_), path);
    finishImage();
    return;
  }
  transitionStatus_ = QStringLiteral("static"); transitionMessage_.clear();
  if (config_.transition.effect == "none" || old.path.isEmpty()
      || reported_.value(currentOutput_) != old.path || imageIdentity(old.path).isEmpty()
      || imageIdentity(old.path) != acceptedIdentities_.value(currentOutput_)
      || (old.path == path && old.fit == fit)) {
    transitionMessage_ = config_.transition.effect == "none"
        ? QStringLiteral("Immediate wallpaper changes are selected.")
        : QStringLiteral("An initial, unchanged or externally modified image uses a static change.");
    applyCurrentImage(); return;
  }
  presentationToken_ = QUuid::createUuid().toString(QUuid::Id128);
  const auto token = presentationToken_;
  presentationPhase_ = QStringLiteral("preparing");
  transitionStatus_ = QStringLiteral("preparing");
  presentationTimer_.start(20000);
  publish();
  call(this, connection_, "org.hyprshelld.Compositor1", "/org/hyprshelld/Compositor1", properties,
      "Get", {QStringLiteral("org.hyprshelld.Compositor1"), QStringLiteral("WallpaperTransitionRulesReady")},
      [this, token, old](const QDBusMessage &reply) {
        if (token != presentationToken_) return;
        const auto ready = reply.arguments().size() == 1
            ? qvariant_cast<QDBusVariant>(reply.arguments().first()).variant() : QVariant{};
        if (reply.type() == QDBusMessage::ErrorMessage || ready.metaType().id() != QMetaType::Bool || !ready.toBool()) {
          presentationReady(token, false, QStringLiteral("Static change: apply a current managed Hyprland configuration to enable wallpaper layer rules."));
          return;
        }
        const auto geometry = discovery_.geometryForOutput(currentOutput_);
        if (geometry.isEmpty()) {
          presentationReady(token, false, QStringLiteral("Native output geometry is unavailable. Using a static wallpaper change."));
          return;
        }
        const auto request = QString::fromUtf8(QJsonDocument(QJsonObject{
            {"token", token}, {"output", currentOutput_}, {"oldPath", old.path}, {"oldFit", old.fit},
            {"newPath", currentPath_}, {"newFit", currentFit_}, {"effect", config_.transition.effect},
            {"durationMs", config_.transition.durationMs}, {"direction", config_.transition.direction},
            {"width", geometry.value("width").toInt()}, {"height", geometry.value("height").toInt()},
            {"scale", geometry.value("scale").toDouble()}}).toJson(QJsonDocument::Compact));
        call(this, connection_, wallpaperPresentationService, wallpaperPresentationPath, wallpaperPresentationService,
            "Prepare", {request}, [this, token](const QDBusMessage &reply) {
              if (token != presentationToken_ || presentationPhase_ != "preparing") return;
              if (reply.type() == QDBusMessage::ErrorMessage || reply.arguments().size() != 1
                  || reply.arguments().first().metaType().id() != QMetaType::Bool || !reply.arguments().first().toBool())
                presentationReady(token, false, QStringLiteral("The animation surface is unavailable. Using a static wallpaper change."));
            });
      });
}
void WallpaperController::applyCurrentImage() {
  if (currentOutput_.isEmpty() || !configAvailable_ || !config_.enabled || !paper_.isReady()) return;
  if (!currentIdentity_.isEmpty() && imageIdentity(currentPath_) != currentIdentity_) {
    cancelPresentation(); validated_.remove(currentPath_);
    transitionStatus_ = QStringLiteral("static");
    transitionMessage_ = QStringLiteral("The image changed during preparation. Revalidating before any wallpaper request.");
    validationToken_ = validatePath(currentPath_);
    return;
  }
  if (!presentationToken_.isEmpty()) presentationPhase_ = QStringLiteral("applying");
  const auto fit = currentFit_ == "contain" ? HyprpaperClient::FitMode::Contain
      : currentFit_ == "tile" ? HyprpaperClient::FitMode::Tile : HyprpaperClient::FitMode::Cover;
  paper_.apply(++applyToken_, currentOutput_, currentPath_, fit);
}
void WallpaperController::presentationReady(const QString &token, bool success, const QString &message) {
  if (token.isEmpty() || token != presentationToken_ || presentationPhase_ != "preparing") return;
  presentationTimer_.start(10000);
  const auto old = acceptedAssignments_.value(currentOutput_);
  if (!success || imageIdentity(currentPath_) != currentIdentity_
      || imageIdentity(old.path) != acceptedIdentities_.value(currentOutput_)) {
    cancelPresentation();
    transitionStatus_ = QStringLiteral("static");
    transitionMessage_ = message.isEmpty() ? QStringLiteral("The image changed during animation preparation. Using a static change.") : message;
  }
  applyCurrentImage(); publish();
}
void WallpaperController::presentationFinished(const QString &token, bool success, const QString &message) {
  if (token.isEmpty() || token != presentationToken_) return;
  if (presentationPhase_ == "preparing") { presentationReady(token, false, message); return; }
  const bool applyPending = presentationPhase_ == "applying";
  cancelPresentation();
  transitionStatus_ = success ? QStringLiteral("complete") : QStringLiteral("static");
  transitionMessage_ = success ? QStringLiteral("Animation completed; hyprpaper remains the permanent renderer.") : message;
  if (!applyPending) finishImage();
  else publish();
}
void WallpaperController::cancelPresentation() {
  presentationTimer_.stop();
  if (transitionStatus_ == "preparing" || transitionStatus_ == "running") {
    transitionStatus_ = QStringLiteral("idle"); transitionMessage_.clear();
  }
  if (!presentationToken_.isEmpty()) {
    auto message = QDBusMessage::createMethodCall(wallpaperPresentationService, wallpaperPresentationPath,
        wallpaperPresentationService, "Cancel");
    message.setAutoStartService(false); message.setArguments({presentationToken_});
    connection_.asyncCall(message, 1000);
  }
  presentationToken_.clear(); presentationPhase_.clear();
}
void WallpaperController::finishImage() {
  currentOutput_.clear(); currentPath_.clear(); currentFit_.clear();
  nextImage();
}
} // namespace HyprShelld
