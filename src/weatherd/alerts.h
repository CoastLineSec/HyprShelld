#pragma once

#include <QDBusConnection>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <QVariantMap>

#include <functional>

namespace HyprShelld::Weather {

class Alerts final : public QObject {
    Q_OBJECT
public:
    using PeerCheck = std::function<bool(const QDBusConnection &, const QString &)>;
    using Clock = std::function<qint64()>;

    Alerts(QString directory, QNetworkAccessManager &network, QObject *parent = nullptr);
    Alerts(QString directory, QNetworkAccessManager &network, QDBusConnection bus,
           PeerCheck trusted, Clock clock, QObject *parent = nullptr);
    ~Alerts() override;

    static bool supports(const QVariantMap &place);
    void setWatches(const QVariantList &places, bool enabled);
    QVariantMap snapshot(const QString &id) const;
    void tick();

signals:
    void changed();

private:
    struct Watch {
        QVariantMap place;
        bool notify = false;
        qint64 updated = 0;
        qint64 next = 0;
        int failures = 0;
        QByteArray body;
        QVariantList items;
        QString error;
        QString notificationError;
    };

    void restore(const QVariantMap &cache);
    void save();
    void fetch(const QString &id);
    void finish(const QString &id, QNetworkReply *reply);
    void notify(const QString &id);
    void cancel();

    const QString path_;
    QNetworkAccessManager &network_;
    QDBusConnection bus_;
    PeerCheck trusted_;
    Clock now_;
    QTimer timer_;
    QMap<QString, Watch> watches_;
    QVariantMap delivered_;
    QSet<QString> pending_;
    QPointer<QNetworkReply> reply_;
    QString fetching_;
    qint64 notBefore_ = 0;
    bool running_ = false;
    bool initialized_ = false;
};

} // namespace HyprShelld::Weather
