#pragma once

#include "wallpaper/media_probe.h"
#include <QPointer>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {

// A transient, explicit-folder browser, not a catalog or a wallpaper writer.
// Only this page's thumbnails survive; originals are always referenced in place.
class WallpaperLibrary : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY changed)
    Q_PROPERTY(QString folder READ folder WRITE setFolder NOTIFY changed)
    Q_PROPERTY(QVariantList entries READ entries NOTIFY entriesChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY changed)
    Q_PROPERTY(QString notice READ notice NOTIFY changed)
    Q_PROPERTY(int page READ page NOTIFY changed)
    Q_PROPERTY(int pageCount READ pageCount NOTIFY changed)
    Q_PROPERTY(int totalCount READ totalCount NOTIFY changed)
    Q_PROPERTY(QString generationToken READ generationToken NOTIFY changed)
public:
    explicit WallpaperLibrary(QObject *parent = nullptr);
    WallpaperLibrary(QObject *parent, const QString &helperExecutable);
    ~WallpaperLibrary() override;

    bool active() const { return active_; }
    void setActive(bool active);
    QString folder() const { return folder_; }
    void setFolder(const QString &folder);
    QVariantList entries() const { return entries_; }
    bool busy() const { return busy_; }
    QString errorMessage() const { return errorMessage_; }
    QString notice() const { return notice_; }
    int page() const { return page_; }
    int pageCount() const { return (int(candidates_.size()) + pageSize - 1) / pageSize; }
    int totalCount() const { return int(candidates_.size()); }
    QString generationToken() const { return QString::number(generation_); }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void previousPage();
    Q_INVOKABLE void nextPage();
    Q_INVOKABLE QString localFolderPath(const QUrl &url) const;

signals:
    void changed();
    void entriesChanged();

private:
    struct Candidate { QString path; QString fileName; QString identity; };
    static constexpr int pageSize = 24;
    void cancelWork();
    void fail(const QString &message);
    void readEnumeration(QProcess *process);
    void acceptEnumeration(QProcess *process, quint64 generation, int code, QProcess::ExitStatus status);
    void showPage(int page);
    void startNextImage(quint64 generation);

    QString helperExecutable_;
    WallpaperMediaProbe media_;
    QPointer<QProcess> enumeration_;
    QTimer timer_;
    QByteArray response_;
    QList<Candidate> candidates_;
    QVariantList entries_;
    QString folder_;
    QString errorMessage_;
    QString notice_;
    quint64 generation_ = 0;
    quint64 imageGeneration_ = 0;
    uint imageToken_ = 0;
    int page_ = 0;
    int imageIndex_ = 0;
    bool active_ = false;
    bool busy_ = false;
};

} // namespace HyprShelld
