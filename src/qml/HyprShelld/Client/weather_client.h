#pragma once

#include <QDBusServiceWatcher>
#include <QFutureWatcher>
#include <QQueue>
#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld
{
class WeatherClient : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(WeatherClient)
    QML_SINGLETON
    Q_PROPERTY(QVariantMap state READ state NOTIFY changed)
    Q_PROPERTY(QVariantMap cached READ cached NOTIFY cachedChanged)
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
  public:
    explicit WeatherClient(QObject *parent = nullptr);
    QVariantMap state() const { return state_; }
    QVariantMap cached() const { return cached_; }
    bool available() const { return available_; }
    bool busy() const { return busy_; }
    QString error() const { return error_; }
    Q_INVOKABLE void subscribe();
    Q_INVOKABLE void unsubscribe();
    Q_INVOKABLE void subscribeCached();
    Q_INVOKABLE void unsubscribeCached();
    Q_INVOKABLE void refresh();
    Q_INVOKABLE QVariantList search(const QString &query) const;
    Q_INVOKABLE QVariantMap place(double latitude, double longitude) const;
    Q_INVOKABLE void configure(const QVariantMap &place, const QString &provider, const QString &units);
    Q_INVOKABLE void setPaused(bool paused);
    Q_INVOKABLE void forget();
    Q_INVOKABLE void removePlace(const QString &id);
    Q_INVOKABLE void movePlace(const QString &id, int offset);
    Q_INVOKABLE void clearCache();
    Q_INVOKABLE void explore(const QString &kind);
    Q_INVOKABLE void watchOutlook(bool enabled, bool notify);
    Q_INVOKABLE void watchAlerts(bool enabled, bool notify);
    Q_INVOKABLE void locate();
    Q_INVOKABLE void pin(const QString &id);
    Q_INVOKABLE void unpin(const QString &id);
    Q_INVOKABLE void refreshPlace(const QString &id);
    Q_INVOKABLE void openPlace(const QString &id, qint64 hour);
    void selectPlace(const QString &id);
    Q_INVOKABLE void openApp(qint64 hour);
    Q_INVOKABLE void openSettings();
    Q_INVOKABLE void openSource();

  signals:
    void changed();
    void cachedChanged();
    void located(QVariantMap place, QString error);
    void configurationFinished(bool ok);
  private slots:
    void read();

  private:
    void dispatch();
    void send(const QVariantMap &request);
    void finished();
    void readCached();
    void setCached(const QVariantMap &data);
    QVariantMap cached_;
    QFutureWatcher<QVariantMap> cacheWorker_;
    QTimer cacheTimer_;
    int cacheSubscribers_ = 0;
    bool cachePending_ = false, cacheAgain_ = false;
    QHash<QString, int> pins_;
    bool locating_ = false;
    int subscribers_ = 0, authorityRetries_ = 0;
    quint64 generation_ = 0, sentGeneration_ = 0;
    QTimer resume_;
    bool available_ = false, busy_ = false, pending_ = false, reading_ = false;
    QString error_;
    QVariantMap state_;
    QQueue<QVariantMap> requests_;
    QFutureWatcher<QVariantMap> worker_;
    QTimer retry_;
    QDBusServiceWatcher watcher_;
};
} // namespace HyprShelld
