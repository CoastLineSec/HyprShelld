#pragma once

#include "application/sync_conditions.h"

#include <QNetworkAccessManager>
#include <QPointer>
#include <QTimer>
#include <QVariantMap>

#include <functional>

namespace HyprShelld::Weather {

class Feed final : public QObject {
    Q_OBJECT
public:
    using Clock = std::function<qint64()>;

    Feed(QString path, QNetworkAccessManager &network, QObject *parent);
    Feed(QString path, QNetworkAccessManager &network, Clock clock, QObject *parent);
    ~Feed() override;
    void apply(const QVariantMap &settings, const SyncConditions &conditions, bool manual);
    void clearCache();
    void update(bool manual);
    QVariantMap snapshot() const;
    QVariantMap currentSummary() const;
    static QVariantMap savedSummary(const QString &path, QNetworkAccessManager &network,
                                    const QVariantMap &settings);
    void tick();
    QString provider() const { return settings_.value("provider").toString(); }

signals:
    void changed();

private:
    void restore();
    bool save() const;
    void cancel(bool throttle);
    void finish(QNetworkReply *reply);
    bool rollForward();
    void decorate(QVariantMap data, qint64 now);
    bool stale() const;
    int refreshInterval() const;

    QString cachePath_;
    QNetworkAccessManager &network_;
    Clock now_;
    QTimer resume_;
    QPointer<QNetworkReply> reply_;
    SyncConditions conditions_;
    QVariantMap settings_;
    QVariantMap forecast_;
    QByteArray data_, modified_;
    qint64 rendered_ = 0;
    qint64 rollAt_ = 0;
    qint64 updated_ = 0;
    qint64 next_ = 0;
    qint64 retry_ = 0;
    int failures_ = 0;
    bool publishedStale_ = false;
    bool authorized_ = true;
    QString error_;
};

} // namespace HyprShelld::Weather
