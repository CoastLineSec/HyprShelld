#pragma once
#include "config/wallpaper_config.h"
#include "hyprpaper_client.h"
#include "media_probe.h"
#include "rotation.h"
#include <QDBusConnection>
#include <QDBusObjectPath>
#include <QFileSystemWatcher>
#include <QLocalSocket>
#include <QSet>
#include <QTimer>

namespace HyprShelld {
class WallpaperController final : public QObject {
  Q_OBJECT
  Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.Wallpaper1")
  Q_PROPERTY(QString SnapshotJson READ snapshotJson)
public:
  explicit WallpaperController(QDBusConnection connection,
                               QObject *parent = nullptr,
                               const QString &ipcHelper = {},
                               const QString &imageHelper = {},
                               const QString &displayExecutable = {},
                               WallpaperRotationController::Clock clock = {});
  void start();
  QString snapshotJson() const;
public slots:
  Q_SCRIPTABLE void Retry();
  Q_SCRIPTABLE void RefreshDisplays();
  Q_SCRIPTABLE bool StepRotation(const QString &assignment, int direction, const QString &expectedRevision);
signals:
  Q_SCRIPTABLE void SnapshotChanged(const QString &json);
private slots:
  void configChanged(const QString &, const QVariantMap &, const QStringList &);
  void targetChanged(const QString &, const QVariantMap &, const QStringList &);
  void unitChanged(const QString &, const QVariantMap &, const QStringList &);
  void jobRemoved(uint, const QDBusObjectPath &, const QString &,
                  const QString &);
  void presentationReady(const QString &token, bool success, const QString &message);
  void presentationFinished(const QString &token, bool success, const QString &message);

private:
  void fetchConfig();
  bool usesAppearance() const;
  void invalidatePlan();
  void configureSourceWatches(bool enabled);
  void configureRotations(bool active);
  QString assignmentKey(const QString &output, bool fallback = false) const;
  QString assignmentPath(const QString &key) const;
  uint validatePath(const QString &path);
  void refreshSources();
  void reconcile();
  void checkUnit(quint64 generation, bool targetActive);
  void applyPlan();
  void nextImage();
  void startImage(const QString &path, const QString &fit);
  void applyCurrentImage();
  void cancelPresentation();
  void finishImage();
  void publish(const QString &status = {}, const QString &message = {});
  void controlUnit(bool start);
  QString socketPath() const;
  QDBusConnection connection_;
  WallpaperConfig config_;
  QString effectiveAppearanceMode_;
  QString revision_;
  bool configAvailable_ = false;
  bool started_ = false;
  bool unitOperation_ = false;
  bool reconciling_ = false;
  bool reconcileAgain_ = false;
  bool explicitRetry_ = false;
  bool forceApply_ = true;
  bool appearanceRefreshPending_ = false;
  bool startupTimedOut_ = false;
  bool currentFallback_ = false;
  QString status_ = QStringLiteral("unavailable");
  QString message_ = QStringLiteral("Waiting for saved wallpaper settings.");
  QString targetState_;
  QString unitState_;
  qint64 ownedPid_ = 0;
  quint64 generation_ = 0;
  quint64 configRequest_ = 0;
  quint64 applyToken_ = 0;
  uint validationToken_ = 0;
  QVariantList displays_;
  QVariantList outputs_;
  QStringList queue_;
  QString currentOutput_;
  QMap<QString, QString> reported_;
  QSet<QString> validated_;
  HyprpaperClient paper_;
  WallpaperMediaProbe media_;
  WallpaperDisplayDiscovery discovery_;
  WallpaperRotationController rotations_;
  bool rotationRuntimeActive_ = false;
  bool rotationOnlyApply_ = false;
  bool pendingRotationApply_ = false;
  QLocalSocket events_;
  QByteArray eventBytes_;
  QTimer startupTimer_;
  QFileSystemWatcher sourceWatcher_;
  QTimer sourceTimer_;
  QMap<QString, QByteArray> sourceIdentities_;
  QMap<QString, WallpaperAssignment> acceptedAssignments_;
  QMap<QString, QByteArray> acceptedIdentities_;
  QString currentPath_;
  QString currentFit_;
  QString presentationToken_;
  QString presentationPhase_;
  QString transitionStatus_ = QStringLiteral("idle");
  QString transitionMessage_;
  QTimer presentationTimer_;
  QByteArray currentIdentity_;
  QByteArray displayGeometry_;
  bool displayRefreshPending_ = false;
};
} // namespace HyprShelld
