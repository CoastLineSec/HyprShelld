#pragma once
#include "wallpaper/media_probe.h"
#include <QDBusConnection>
#include <QUrl>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {
// Thumbnail requests must never cancel the Wallpaper editor's save validation.
class WallpaperThumbnail : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString path READ path WRITE setPath NOTIFY pathChanged)
    Q_PROPERTY(QUrl source READ source NOTIFY changed)
    Q_PROPERTY(QSize imageSize READ imageSize NOTIFY changed)
public:
    explicit WallpaperThumbnail(QObject *parent = nullptr);
    QString path() const { return path_; }
    void setPath(const QString &path);
    QUrl source() const { return probe_.previewUrl(path_); }
    QSize imageSize() const { return probe_.previewImageSize(path_); }
signals:
    void pathChanged();
    void changed();
private:
    WallpaperMediaProbe probe_;
    QTimer load_;
    QString path_;
};

class WallpaperClient final : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QString transitionStatus READ transitionStatus NOTIFY changed)
    Q_PROPERTY(QString transitionMessage READ transitionMessage NOTIFY changed)
    Q_PROPERTY(QVariantList displays READ displays NOTIFY changed)
    Q_PROPERTY(QVariantList outputs READ outputs NOTIFY changed)
    Q_PROPERTY(QVariantList rotations READ rotations NOTIFY changed)
    Q_PROPERTY(bool rotationSupported READ rotationSupported NOTIFY changed)
    Q_PROPERTY(QString revisionToken READ revisionToken NOTIFY changed)
    Q_PROPERTY(QString builtInLightPath READ builtInLightPath CONSTANT)
    Q_PROPERTY(QString builtInDarkPath READ builtInDarkPath CONSTANT)
public:
    explicit WallpaperClient(QObject *parent = nullptr);
    WallpaperClient(QDBusConnection connection, QObject *parent);
    bool available() const { return available_; }
    bool busy() const { return status_ == "starting" || status_ == "applying"; }
    QString status() const { return status_; }
    QString message() const { return message_; }
    QString transitionStatus() const { return transitionStatus_; }
    QString transitionMessage() const { return transitionMessage_; }
    QVariantList displays() const { return displays_; }
    QVariantList outputs() const { return outputs_; }
    QVariantList rotations() const { return rotations_; }
    bool rotationSupported() const { return rotationSupported_; }
    QString revisionToken() const { return revision_; }
    QString builtInLightPath() const { return builtInLightPath_; }
    QString builtInDarkPath() const { return builtInDarkPath_; }
    Q_INVOKABLE void retry();
    Q_INVOKABLE void refreshDisplays();
    Q_INVOKABLE void stepRotation(const QString &assignment, int direction, const QString &expectedRevision);
    Q_INVOKABLE uint validateImage(const QString &path);
    Q_INVOKABLE QUrl fileUrl(const QString &path) const;
    Q_INVOKABLE QUrl previewUrl(const QString &path) const;
    Q_INVOKABLE QSize previewImageSize(const QString &path) const { return media_.previewImageSize(path); }
    Q_INVOKABLE QString localFilePath(const QUrl &url) const;
signals:
    void changed();
    void validationFinished(uint token, const QString &path, bool valid, const QString &message);
private slots:
    void snapshotChanged(const QString &json);
private:
    void refresh();
    void invoke(const QString &method);
    QDBusConnection connection_;
    const QString builtInLightPath_;
    const QString builtInDarkPath_;
    WallpaperMediaProbe media_;
    WallpaperDisplayDiscovery discovery_;
    quint64 generation_ = 0;
    quint64 refreshSerial_ = 0;
    bool available_ = false;
    QString status_ = QStringLiteral("shell-stopped");
    QString message_ = QStringLiteral("The shell is stopped. Choices can be saved without starting wallpaper.");
    QVariantList displays_;
    QVariantList outputs_;
    QVariantList rotations_;
    bool rotationSupported_ = false;
    QString revision_;
    QString transitionStatus_ = QStringLiteral("idle");
    QString transitionMessage_;
};
}
