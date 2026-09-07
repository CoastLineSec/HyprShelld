#include "wallpaper_controller.h"
#include <QDBusArgument>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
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
bool sameRuntimePreferences(const WallpaperConfig &left,
                            const WallpaperConfig &right) {
  // The folder library belongs to Settings. Saving its list must not retry a
  // failed renderer or interrupt/reapply otherwise unchanged assignments.
  return left.enabled == right.enabled &&
         left.defaultAssignment == right.defaultAssignment &&
         left.outputs == right.outputs;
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
                                         const QString &displayExecutable)
    : QObject(parent), connection_(std::move(connection)),
      paper_(nullptr, ipcHelper), media_(nullptr, imageHelper),
      discovery_(nullptr, displayExecutable) {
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
    if (ready && configAvailable_ && config_.enabled)
      applyPlan();
  });
  connect(&paper_, &HyprpaperClient::connectionFailed, this,
          [this](const QString &reason) {
            queue_.clear();
            media_.cancel();
            publish(
                QStringLiteral("failed"),
                QStringLiteral("Cannot reach the owned hyprpaper process: %1")
                    .arg(reason));
          });
  connect(&paper_, &HyprpaperClient::activeWallpaper, this,
          [this](const QString &monitor, const QString &path) {
            reported_[monitor] = path;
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
            currentOutput_.clear();
            nextImage();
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
              const auto fit = assignment.fit == "contain"
                                   ? HyprpaperClient::FitMode::Contain
                               : assignment.fit == "tile"
                                   ? HyprpaperClient::FitMode::Tile
                                   : HyprpaperClient::FitMode::Cover;
              paper_.apply(++applyToken_, currentOutput_, path, fit);
            } else {
              const auto fallbackPath = wallpaperPathForAppearance(
                  config_.defaultAssignment, effectiveAppearanceMode_);
              if (!currentFallback_ &&
                  config_.outputs.contains(currentOutput_) &&
                  reported_.value(currentOutput_).isEmpty() &&
                  !fallbackPath.isEmpty() && fallbackPath != path) {
                currentFallback_ = true;
                validationToken_ = media_.validate(fallbackPath);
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
            if (!error.isEmpty()) {
              if (configAvailable_ && config_.enabled &&
                  status_ != "shell-stopped")
                publish(QStringLiteral("unavailable"), error);
              return;
            }
            const bool changed = displays_ != displays;
            displays_ = displays;
            publish();
            if (configAvailable_ && config_.enabled && changed) {
              invalidatePlan();
              reconcile();
            } else if (forceApply_ && paper_.isReady()) {
              applyPlan();
            }
          });
  connect(&events_, &QLocalSocket::readyRead, this, [this] {
    eventBytes_ += events_.readAll();
    if (eventBytes_.size() > 64 * 1024) {
      eventBytes_.clear();
      discovery_.refresh();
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
      discovery_.refresh();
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
  connection_.connect(configService, configPath, properties,
                      QStringLiteral("PropertiesChanged"), this,
                      SLOT(configChanged(QString, QVariantMap, QStringList)));
  for (const auto &path : {unitPath, targetPath})
    connection_.connect(manager, path, properties,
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
    paths.append(wallpaperPathForAppearance(config_.defaultAssignment,
                                            effectiveAppearanceMode_));
    for (const auto &assignment : config_.outputs)
      paths.append(
          wallpaperPathForAppearance(assignment, effectiveAppearanceMode_));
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
void WallpaperController::unitChanged(const QString &,
                                      const QVariantMap &changed,
                                      const QStringList &invalidated) {
  if (!invalidated.isEmpty() || changed.contains("ActiveState") ||
      changed.contains("MainPID")) {
    invalidatePlan();
    ++generation_;
  }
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
  fetchConfig();
  reconcile();
  discovery_.refresh();
}
void WallpaperController::RefreshDisplays() { discovery_.refresh(); }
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
         checkUnit(generation,
                   mapReply(reply).value("ActiveState").toString() == "active");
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
               if (ownedPid_ != pid)
                 reported_.clear();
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
      !forceApply_ || (usesAppearance() && effectiveAppearanceMode_.isEmpty()))
    return;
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
         wallpaperPathForAppearance(assignment, effectiveAppearanceMode_)},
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
    return;
  }
  currentOutput_ = queue_.takeFirst();
  currentFallback_ = false;
  const auto assignment =
      config_.outputs.value(currentOutput_, config_.defaultAssignment);
  const auto path =
      wallpaperPathForAppearance(assignment, effectiveAppearanceMode_);
  publish(QStringLiteral("applying"),
          QStringLiteral("Validating and applying saved wallpaper choices."));
  if (validated_.contains(path)) {
    const auto fit =
        assignment.fit == "contain" ? HyprpaperClient::FitMode::Contain
        : assignment.fit == "tile"  ? HyprpaperClient::FitMode::Tile
                                    : HyprpaperClient::FitMode::Cover;
    paper_.apply(++applyToken_, currentOutput_, path, fit);
  } else
    validationToken_ = media_.validate(path);
}
} // namespace HyprShelld
