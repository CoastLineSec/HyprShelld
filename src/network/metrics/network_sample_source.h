#pragma once
#include <QMap>
#include <QObject>
#include <QLocalSocket>
#include <QTimer>

namespace HyprShelld {
struct NetworkCounters {
    qint64 received = 0;
    qint64 sent = 0;
    double receiveRate = 0;
    double sendRate = 0;
    int ifindex = 0;
};
using NetworkCountersByName = QMap<QString, NetworkCounters>;

class NetworkSampleSource : public QObject {
    Q_OBJECT
public:
    explicit NetworkSampleSource(QObject *parent = nullptr, QString socketName = { });
    void setDemand(bool enabled);
    bool available() const { return available_; }
    QString status() const { return status_; }
signals:
    void availabilityChanged();
    void sample(qint64 timestamp, int interval, const HyprShelld::NetworkCountersByName &interfaces);
    void interrupted();

private:
    void open();
    void read();
    void retry(const QString &reason);
    void setStatus(bool available, const QString &text);
    QString path_;
    QLocalSocket socket_;
    QTimer retry_;
    QTimer watchdog_;
    QString status_;
    bool wanted_ = false;
    bool greeted_ = false;
    bool available_ = false;
    qint64 previousSequence_ = -1;
};
}
