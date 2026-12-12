#pragma once
#include <QProcess>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {
class NetworkSharingClient : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QVariantMap snapshot READ snapshot NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)

public:
    explicit NetworkSharingClient(QObject* parent = nullptr);
    ~NetworkSharingClient() override;
    bool active() const
    {
        return active_;
    }
    void setActive(bool value);
    bool busy() const
    {
        return writing_;
    }
    QVariantMap snapshot() const
    {
        return snapshot_;
    }
    QString error() const
    {
        return error_;
    }
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void startHotspot(
        const QVariantMap& adapter, const QString& uplink, const QString& ssid, const QString& password);
    Q_INVOKABLE void stopHotspot(const QString& id);
    Q_INVOKABLE void tunnelAction(const QString& id, const QString& verb);
    Q_INVOKABLE void importWireGuard(const QString& provider, const QString& name, const QUrl& file);
signals:
    void changed();
    void completed();

private:
    void run(const QString& verb, const QVariantMap& input, bool auth);
    bool active_ = false;
    bool writing_ = false;
    bool inspectError_ = false;
    QString error_;
    QVariantMap snapshot_;
    QTimer refreshTimer_;
    QProcess* process_ = nullptr;
};
}
