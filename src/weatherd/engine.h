#pragma once

#include "application/sync_conditions.h"

#include <QNetworkAccessManager>
#include <QPointer>
#include <QTimer>
#include <QVariantMap>

namespace HyprShelld::Weather {

class Engine final : public QObject {
    Q_OBJECT
public:
    explicit Engine(QString directory, QNetworkAccessManager &network);
    void setAllowed(bool enabled);
    void setConditions(const SyncConditions &conditions);
    QVariantMap request(const QVariantMap &op);
    QVariantMap snapshot() const;
    void tick();

signals:
    void changed();

private:
    bool commit(const QVariantMap &preferences);
    void restore();
    void cancel();
    void update(bool manual);
    void finish(QNetworkReply *reply);
    void rollForward();

    QString directory_;
    QNetworkAccessManager &network_;
    QPointer<QNetworkReply> reply_;
    SyncConditions conditions_;
    QTimer clock_;
    QVariantMap settings_;
    QVariantMap forecast_;
    QByteArray data_, modified_;
    qint64 updated_ = 0;
    qint64 next_ = 0;
    qint64 retry_ = 0;
    int failures_ = 0;
    bool allowed_ = false;
    QString error_;
};

} // namespace HyprShelld::Weather
