#pragma once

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
    virtual bool consume(qint64 timestamp, int interval, const QJsonObject &state) = 0;

private:
    const QStringList modules_;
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
