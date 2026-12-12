#pragma once
#include "network/metrics/network_usage_store.h"
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {
class NetworkMetricsClient : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY demandChanged)
    Q_PROPERTY(bool historyActive READ historyActive WRITE setHistoryActive NOTIFY demandChanged)
    Q_PROPERTY(QString interfaceName READ interfaceName WRITE setInterfaceName NOTIFY selectionChanged)
    Q_PROPERTY(int days READ days WRITE setDays NOTIFY selectionChanged)
    Q_PROPERTY(QStringList interfaces READ interfaces NOTIFY changed)
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(double down READ down NOTIFY changed)
    Q_PROPERTY(double up READ up NOTIFY changed)
    Q_PROPERTY(QVariantList samples READ samples NOTIFY changed)
    Q_PROPERTY(QVariantList history READ history NOTIFY changed)
    Q_PROPERTY(bool recordingEnabled READ recordingEnabled NOTIFY changed)
    Q_PROPERTY(bool recordingRunning READ recordingRunning NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
public:
    explicit NetworkMetricsClient(QObject *parent = nullptr);
    bool active() const { return active_; }
    bool historyActive() const { return historyActive_; }
    void setActive(bool value);
    void setHistoryActive(bool value);
    QString interfaceName() const { return interface_; }
    void setInterfaceName(const QString &value);
    int days() const { return days_; }
    void setDays(int value);
    QStringList interfaces() const;
    bool available() const { return ready_; }
    QString status() const;
    double down() const { return down_; }
    double up() const { return up_; }
    QVariantList samples() const { return samples_; }
    QVariantList history() const { return history_; }
    bool recordingEnabled() const { return recordingEnabled_; }
    bool recordingRunning() const { return recordingRunning_; }
    bool busy() const { return busy_; }
    QString error() const {
        if (!error_.isEmpty()) return error_;
        return historyError_.isEmpty() ? managerError_ : historyError_;
    }
    Q_INVOKABLE void setRecording(bool enable);
    Q_INVOKABLE void clearHistory();
signals:
    void changed();
    void selectionChanged();
    void demandChanged();

private:
    void receive(qint64 when, int interval, const NetworkCountersByName &rows);
    void resetLive();
    void refreshHistory();
    void unitCommand(const QStringList &args, bool query);
    NetworkSampleSource source_;
    NetworkUsageStore store_;
    QTimer timer_;
    QString interface_, error_, historyError_, managerError_;
    int days_ = 7;
    bool active_ = false, historyActive_ = false, ready_ = false, busy_ = false, querying_ = false;
    bool recordingEnabled_ = false, recordingRunning_ = false;
    QStringList currentNames_, historyNames_;
    QVariantList samples_, history_;
    NetworkCounters previous_;
    qint64 time_ = 0;
    double down_ = 0, up_ = 0;
};
}
