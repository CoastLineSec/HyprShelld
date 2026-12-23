#pragma once

#include <QCache>
#include <QDeadlineTimer>
#include <QElapsedTimer>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld::Weather {

// Map images stay in the application and are discarded on close. Neither
// image bytes nor the viewport pass through the shared forecast service.
class MapEngine : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QVariantMap state READ state NOTIFY changed)
public:
    explicit MapEngine(QObject *parent = nullptr);
    explicit MapEngine(QNetworkAccessManager &network);
    ~MapEngine() override;
    QVariantMap state() const { return state_; }
    Q_INVOKABLE void request(const QString &layer, const QVariantMap &area, qint64 requestedTime);
    Q_INVOKABLE void clear();
signals:
    void changed();

private:
    struct Cached {
        QByteArray data;
        QDeadlineTimer expiry;
    };
    void cancel();
    void advance();
    void fail(const QString &message);
    QByteArray fetch(const QUrl &url, int limit, int lifetime);
    QNetworkAccessManager *network_;
    QPointer<QNetworkReply> reply_;
    QCache<QUrl, Cached> cache_{12 * 1024 * 1024};
    QElapsedTimer lastRequest_;
    QTimer wait_;
    QString layer_;
    QVariantMap area_;
    qint64 time_ = 0;
    QVariantMap state_;
};

} // namespace HyprShelld::Weather
