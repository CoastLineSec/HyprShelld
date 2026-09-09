#pragma once

#include "color/color_core.h"
#include "config/color_config.h"
#include "config/wallpaper_config.h"

#include <QDBusConnection>
#include <QDBusContext>
#include <QDBusMessage>
#include <QFileSystemWatcher>
#include <QObject>
#include <QTimer>
#include <memory>

namespace HyprShelld {

class ColorService final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.Color1")
public:
    explicit ColorService(QDBusConnection connection, QString helperExecutable, QObject *parent = nullptr);
    ~ColorService() override;
    void start();
    void setInputs(const ColorConfig &colors, const WallpaperConfig &wallpaper,
                   const QString &revision, const QString &mode);
    void setUnavailable(const QString &error);
    static QString imageHelperExecutable();

public slots:
    QString GetSnapshot() const;
    QString Preview(const QString &colorsJson);
    bool Cancel(const QString &requestId);
    void RetrySavedSource();

signals:
    void SnapshotChanged(const QString &snapshotJson);
    void PreviewReady(const QString &requestId, const QString &snapshotJson);
    void previewFinished(const QString &owner, const QString &requestId, const QString &snapshotJson);

private slots:
    void configChanged(const QString &interfaceName, const QVariantMap &properties,
                       const QStringList &invalidated, const QDBusMessage &message);
    void ownerChanged(const QString &name, const QString &oldOwner, const QString &newOwner);
    void wallpaperChanged(const QString &json, const QDBusMessage &message);

private:
    struct Extraction;
    struct Request;
    struct Job;
    QString caller() const;
    void refreshConfig();
    void refreshWallpaper();
    void acceptWallpaper(const QString &json);
    void invalidateWallpaper();
    void reconcileWallpaperSources(const QPair<QString, QString> &previous);
    QPair<QString, QString> sourcePaths(const ColorConfig &config) const;
    void requestSaved();
    void enqueue(const QString &id, const QString &owner, const ColorConfig &config);
    void pump();
    void finishJob(Job *job, const QString &failure = {});
    void finishRequest(const QString &id);
    void cancelRequest(const QString &id);
    void publish(const QString &status, const QString &error = {});
    void watchSources();
    QJsonObject snapshot(const Colors::PalettePair &palettes, const QJsonObject &sources,
                         const QString &status, const QString &error) const;

    QDBusConnection connection_;
    QString helperExecutable_;
    QString configOwner_;
    QString wallpaperOwner_;
    QString wallpaperRevision_;
    QMap<QString, QString> rotationPaths_;
    quint64 wallpaperObservation_ = 0;
    bool wallpaperReady_ = false;
    bool configRefreshPending_ = false;
    quint64 observation_ = 0;
    quint64 generation_ = 0;
    quint64 requestSerial_ = 0;
    bool inputsReady_ = false;
    ColorConfig config_;
    WallpaperConfig wallpaper_;
    QString revision_;
    QString mode_ = QStringLiteral("dark");
    Colors::PalettePair palettes_ = Colors::defaults();
    QJsonObject sources_;
    QString snapshot_;
    QMap<QString, std::shared_ptr<Request>> requests_;
    QList<Job *> jobs_;
    QMap<QString, std::shared_ptr<Extraction>> cache_;
    QStringList cacheOrder_;
    QFileSystemWatcher files_;
    QTimer fileDebounce_;
    QTimer configDebounce_;
};

} // namespace HyprShelld
