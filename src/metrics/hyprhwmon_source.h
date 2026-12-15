#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QLocalSocket>
#include <QStringList>
#include <QTimer>

namespace HyprShelld {

// The daemon can include modules requested by other subscribers. Keep the raw
// frame in native code and project only the fields needed by this consumer.
class HyprhwmonSource : public QObject {
    Q_OBJECT
public:
    ~HyprhwmonSource() override;
    void setDemand(bool enabled);
    bool active() const { return wanted_; }
    bool available() const { return available_; }
    QString status() const { return status_; }

signals:
    void availabilityChanged();
    void interrupted();

protected:
    HyprhwmonSource(const QStringList &modules, QObject *parent, QString socketName);
    void setOptionalModules(const QStringList &modules);
    void setGpuIds(const QStringList &ids);
    enum class Report { CachedDriveHealth, BoardSensors, ApplicationUsage };
    qint64 requestReport(Report report, const QJsonObject &params = {});
    virtual void receiveReport(qint64, const QJsonObject &) {}
    bool supports(const QString &module) const { return capabilities_.contains(module); }
    virtual bool consume(qint64 timestamp, int interval, const QJsonObject &state) = 0;

private:
    const QStringList modules_;
    QStringList optionalModules_;
    QJsonArray capabilities_;
    void sendModules();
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
    qint64 nextReportId_ = 5;
    qint64 previousSequence_ = -1;
};
}
