#pragma once

#include <QObject>
#include <QProcess>
#include <QSize>
#include <QTimer>
#include <QUrl>

namespace HyprShelld {

// One current pair, decoded and fitted only by the constrained image helper.
// The caller owns output lifetime and must discard the pair when it is retired.
class WallpaperTransitionImages final : public QObject {
    Q_OBJECT
public:
    explicit WallpaperTransitionImages(QObject *parent = nullptr, const QString &helperExecutable = {});
    ~WallpaperTransitionImages() override;
    uint prepare(const QString &oldPath, const QString &oldFit, const QString &newPath,
        const QString &newFit, const QSize &physicalSize, qreal outputScale = 1.0);
    void cancel();
    void discard();
    QUrl oldImage() const { return oldImage_; }
    QUrl newImage() const { return newImage_; }
    bool sourcesCurrent() const;
    static QString identityForPath(const QString &path);
signals:
    void finished(uint token, bool valid, const QString &message);
private:
    void startImage();
    void completeImage(int code, QProcess::ExitStatus status);
    void finish(bool valid, const QString &message);
    void stop();

    QString helperExecutable_;
    QProcess process_;
    QTimer timer_;
    QByteArray response_;
    QString oldPath_, newPath_, oldFit_, newFit_, oldIdentity_, newIdentity_;
    QUrl oldImage_, newImage_;
    QSize size_;
    qreal scale_ = 1.0;
    uint token_ = 0;
    bool pending_ = false;
    bool preparingOld_ = true;
};

}
