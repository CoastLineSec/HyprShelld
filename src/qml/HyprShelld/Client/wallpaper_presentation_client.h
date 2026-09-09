#pragma once
#include "wallpaper/transition_images.h"
#include <QDBusConnection>
#include <QDBusContext>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {
// Instantiated only by surfaced. Settings never registers this endpoint.
class WallpaperPresentationClient : public QObject, protected QDBusContext {
    Q_OBJECT
    QML_ELEMENT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.WallpaperPresentation1")
    Q_PROPERTY(QVariantMap request READ request NOTIFY requestChanged)
    Q_PROPERTY(QUrl oldImage READ oldImage NOTIFY imagesChanged)
    Q_PROPERTY(QUrl newImage READ newImage NOTIFY imagesChanged)
public:
    explicit WallpaperPresentationClient(QObject *parent = nullptr);
    WallpaperPresentationClient(QDBusConnection connection, QObject *parent, const QString &imageHelper = {});
    ~WallpaperPresentationClient() override;
    QVariantMap request() const { return request_; }
    QUrl oldImage() const { return images_.oldImage(); }
    QUrl newImage() const { return images_.newImage(); }
    Q_INVOKABLE bool start();
    Q_INVOKABLE void prepareImages(const QString &token, int width, int height, double scale);
    Q_INVOKABLE void prepared(const QString &token);
    Q_INVOKABLE void completed(const QString &token);
    Q_INVOKABLE void fail(const QString &token, const QString &reason);
public slots:
    Q_SCRIPTABLE bool Prepare(const QString &json);
    Q_SCRIPTABLE bool Begin(const QString &token);
    Q_SCRIPTABLE void Cancel(const QString &token);
signals:
    void requestChanged();
    void imagesChanged();
    void beginRequested(const QString &token);
    Q_SCRIPTABLE void Ready(const QString &token, bool success, const QString &message);
    Q_SCRIPTABLE void Finished(const QString &token, bool success, const QString &message);
private:
    bool authorized() const;
    bool current(const QString &token) const;
    void clear();
    QDBusConnection connection_;
    WallpaperTransitionImages images_;
    QVariantMap request_;
    QTimer deadline_;
    QTimer retirement_;
    QString coordinatorOwner_;
    uint preparationToken_ = 0;
    bool started_ = false;
    bool ready_ = false;
    bool running_ = false;
};
}
