#pragma once

#include <QObject>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <functional>
#include <memory>
#include <vector>

class QLockFile;

namespace HyprShelld {

class WifiBackend;

class WifiClient : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    Q_PROPERTY(QVariantList adapters READ adapters NOTIFY changed)
    Q_PROPERTY(QVariantList networks READ networks NOTIFY changed)
    Q_PROPERTY(QVariantList radios READ radios NOTIFY changed)
    Q_PROPERTY(QVariantList wired READ wired NOTIFY changed)
    Q_PROPERTY(QVariantList savedNetworks READ savedNetworks NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)

public:
    explicit WifiClient(QObject *parent = nullptr);
    ~WifiClient() override;
    bool active() const { return active_; }
    void setActive(bool active);
    QVariantList adapters() const;
    QVariantList networks() const;
    QVariantList radios() const;
    QVariantList wired() const;
    QVariantList savedNetworks() const;
    QString status() const;
    QString error() const;
    bool busy() const;

    Q_INVOKABLE void scan(const QString &adapter);
    Q_INVOKABLE void join(const QString &adapter, const QString &network, const QString &password);
    Q_INVOKABLE void joinEnterprise(const QString &adapter, const QString &network, const QVariantMap &form);
    Q_INVOKABLE void disconnectWifi(const QString &adapter);
    Q_INVOKABLE void joinHidden(const QString &adapter, const QString &ssid, const QString &security,
                                const QString &password);
    Q_INVOKABLE void setRadioEnabled(const QString &id, bool enabled);
    Q_INVOKABLE void setWiredConnected(const QString &id, bool connected);
    Q_INVOKABLE void setAutoConnect(const QString &id, bool enabled);
    Q_INVOKABLE void forgetNetwork(const QString &id);
    Q_INVOKABLE void cancel();

signals:
    void activeChanged();
    void changed();

private:
    using Inventory = QVariantList WifiBackend::*;
    using Dispatch = std::function<void(WifiBackend &, const QString &)>;
    using Reservations = std::vector<std::unique_ptr<QLockFile>>;
    void perform(Inventory inventory, const QString &id, const Dispatch &dispatch, bool reserve = true);
    void reject(const QString &message);
    bool reserveResources(QStringList names);
    void providerChanged();
    void releaseProviders();
    QVariantList rows(Inventory inventory) const;

    bool active_ = false;
    WifiBackend *nm_ = nullptr;
    WifiBackend *iwd_ = nullptr;
    WifiBackend *operation_ = nullptr;
    QString localError_;
    Reservations reservations_;
};

} // namespace HyprShelld
