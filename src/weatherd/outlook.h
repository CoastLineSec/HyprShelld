#pragma once

#include "notice.h"

#include <QNetworkAccessManager>
#include <QPointer>
#include <QTimer>
#include <QVariantMap>

namespace HyprShelld::Weather {

class Outlook final : public QObject {
    Q_OBJECT
public:
    using Clock = std::function<qint64()>;

    Outlook(QString directory, QNetworkAccessManager &network, QObject *parent = nullptr);
    Outlook(QString directory, QNetworkAccessManager &network, Notifier notifier, Clock clock,
            QObject *parent = nullptr);
    ~Outlook() override;

    static bool supportsRain(const QVariantMap &place);
    void setWatches(const QVariantList &places, bool enabled);
    bool clearCache();
    QVariantMap snapshot(const QString &id) const;
    void tick();

signals:
    void changed();

private:
    struct Forecast {
        qint64 updated = 0;
        qint64 next = 0;
        int failures = 0;
        QString error;
        QByteArray data;
        QVariantList rows;
    };
    struct Watch {
        QVariantMap place;
        Forecast air;
        Forecast rain;
        bool rainSupported = false;
        bool notify = false;
        bool pending = false;
        qint64 quietUntil = 0;
        QString notificationError;
    };

    void restore(const QVariantMap &cache);
    void save();
    void fetch(const QString &id, bool rain);
    void finish(const QString &id, bool rain, QNetworkReply *reply);
    void notify(const QString &id);
    void cancel();

    const QString path_;
    QNetworkAccessManager &network_;
    Notifier notifier_;
    Clock now_;
    QTimer timer_;
    QMap<QString, Watch> watches_;
    QPointer<QNetworkReply> reply_;
    QString fetching_;
    qint64 notBefore_ = 0;
    qint64 lastPeriod_ = 0;
    quint64 generation_ = 0;
    bool running_ = false;
    bool initialized_ = false;
};

} // namespace HyprShelld::Weather
