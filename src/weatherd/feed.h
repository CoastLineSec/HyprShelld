#pragma once

#include "application/sync_conditions.h"

#include <QNetworkAccessManager>
#include <QPointer>
#include <QTimer>
#include <QVariantMap>

namespace HyprShelld::Weather {

class Feed final : public QObject {
    Q_OBJECT
public:
    Feed(QString path, QNetworkAccessManager &network, QObject *parent);
    ~Feed() override;
    void apply(const QVariantMap &settings, const SyncConditions &conditions, bool manual);
    void update(bool manual);
    QVariantMap snapshot() const;
    void tick();
    QString provider() const { return settings_.value("provider").toString(); }

signals:
    void changed();

private:
    void restore();
    void cancel();
    void finish(QNetworkReply *reply);
    void rollForward();

    QString cachePath_;
    QNetworkAccessManager &network_;
    QPointer<QNetworkReply> reply_;
    SyncConditions conditions_;
    QVariantMap settings_;
    QVariantMap forecast_;
    QByteArray data_, modified_;
    qint64 updated_ = 0;
    qint64 next_ = 0;
    qint64 retry_ = 0;
    int failures_ = 0;
    QString error_;
};

} // namespace HyprShelld::Weather
