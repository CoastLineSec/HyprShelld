#pragma once
#include <QObject>
#include <QProcess>
#include <QSize>
#include <QMap>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QUrl>

namespace HyprShelld {
class WallpaperMediaProbe final : public QObject {
    Q_OBJECT
public:
    explicit WallpaperMediaProbe(QObject *parent = nullptr, const QString &helperExecutable = {});
    ~WallpaperMediaProbe() override;
    static QString imageHelperExecutable();
    uint validate(const QString &path);
    uint validateLibraryEntry(const QString &path, const QString &identity);
    void cancel();
    void discardPreview();
    QUrl previewUrl(const QString &path) const;
    QSize previewImageSize(const QString &path) const { return path == previewPath_ ? previewSize_ : QSize{}; }
signals:
    void finished(uint token, const QString &path, bool valid, const QString &message);
private:
    uint startValidation(const QString &path, const QStringList &arguments);
    void finish(bool valid, const QString &message);
    QProcess process_;
    QTimer timer_;
    QByteArray response_;
    QString path_;
    QString helperExecutable_;
    QString previewPath_;
    QSize previewSize_;
    QUrl preview_;
    uint token_ = 0;
    bool pending_ = false;
};

class WallpaperDisplayDiscovery final : public QObject {
    Q_OBJECT
public:
    explicit WallpaperDisplayDiscovery(QObject *parent = nullptr, const QString &executable = {});
    ~WallpaperDisplayDiscovery() override;
    void refresh();
    QVariantMap geometryForOutput(const QString &name) const;
signals:
    void finished(const QVariantList &displays, const QString &message);
private:
    void finish(const QString &error = {});
    QString executable_;
    QProcess process_;
    QTimer timer_;
    QByteArray response_;
    QMap<QString, QVariantMap> geometries_;
    bool pending_ = false;
};
}
