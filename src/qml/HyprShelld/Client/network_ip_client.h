#pragma once

#include <QElapsedTimer>
#include <QProcess>
#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {

class NetworkIpClient : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString phase READ phase NOTIFY changed)
    Q_PROPERTY(QString interfaceName READ interfaceName NOTIFY changed)
    Q_PROPERTY(QString description READ description NOTIFY changed)
    Q_PROPERTY(QString scope READ scope NOTIFY changed)
    Q_PROPERTY(QStringList effectiveDns READ effectiveDns NOTIFY changed)
    Q_PROPERTY(QVariantMap details READ details NOTIFY changed)
    Q_PROPERTY(QVariantMap config READ config NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(int secondsRemaining READ secondsRemaining NOTIFY changed)

public:
    explicit NetworkIpClient(QObject *parent = nullptr);
    NetworkIpClient(QString nmHelper, QString nativeHelper, QString pkexec, QObject *parent);
    ~NetworkIpClient() override;
    QString phase() const { return phase_; }
    QString interfaceName() const { return interface_; }
    QString description() const { return description_; }
    QString scope() const { return scope_; }
    QStringList effectiveDns() const { return dns_; }
    QVariantMap details() const { return details_; }
    QVariantMap config() const { return config_; }
    QString error() const { return error_; }
    int secondsRemaining() const;

    Q_INVOKABLE void load(const QString &adapterId, const QString &interfaceName);
    Q_INVOKABLE QString validate(const QVariantMap &config) const;
    Q_INVOKABLE void apply(const QVariantMap &config);
    Q_INVOKABLE void keep();
    Q_INVOKABLE void revert();

signals:
    void changed();

private:
    void run(const QString &verb);
    void finish(const QString &verb, const QVariantMap &reply);
    void tick();
    void setPhase(const QString &phase, const QString &error = {});

    QString nmHelper_, nativeHelper_, pkexec_;
    QString phase_ = QStringLiteral("idle");
    QString interface_, description_, scope_, revision_, token_, error_;
    QStringList dns_;
    QVariantMap config_, proposed_, details_;
    bool native_ = false;
    QTimer countdown_;
    QElapsedTimer trial_;
    int timeout_ = 0;
    QProcess *running_ = nullptr;
};

} // namespace HyprShelld
