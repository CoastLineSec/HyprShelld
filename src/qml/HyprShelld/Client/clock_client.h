#pragma once

#include <QDBusServiceWatcher>
#include <QFutureWatcher>
#include <QQueue>
#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {
class ClockClient : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(ClockClient)
    QML_SINGLETON
    Q_PROPERTY(QVariantMap state READ state NOTIFY changed)
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(qint64 nowMs READ nowMs NOTIFY tick)
public:
    explicit ClockClient(QObject *parent = nullptr);
    QVariantMap state() const { return state_; }
    bool available() const { return available_; }
    bool busy() const { return !commands_.isEmpty() || writing_ || opening_; }
    QString error() const { return error_; }
    qint64 nowMs() const;
    Q_INVOKABLE qint64 remaining(const QVariantMap &timer, qint64 now) const;
    Q_INVOKABLE qint64 elapsed(const QVariantMap &watch, qint64 now) const;
    Q_INVOKABLE void smooth(bool active);
    Q_INVOKABLE void subscribe();
    Q_INVOKABLE void unsubscribe();
    Q_INVOKABLE void subscribeBar();
    Q_INVOKABLE void unsubscribeBar();
    Q_INVOKABLE void openApp();
    Q_INVOKABLE void request(const QVariantMap &command);
signals:
    void changed();
    void tick();
private slots:
    void read();

private:
    void dispatch();
    void finished();
    void invalidate();
    QDBusServiceWatcher owner_;
    QFutureWatcher<QVariantMap> task_;
    QFutureWatcher<QString> launch_;
    QTimer ticker_, retry_;
    QQueue<QVariantMap> commands_;
    QVariantMap state_;
    QString error_;
    int subscriptions_ = 0, appSubscriptions_ = 0;
    bool opening_ = false;
    bool available_ = false, reading_ = false, writing_ = false;
    bool invalidated_ = false, pending_ = false;
};
} // namespace HyprShelld
