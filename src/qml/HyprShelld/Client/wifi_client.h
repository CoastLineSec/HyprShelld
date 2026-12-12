#pragma once

#include <QObject>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <memory>

class QLockFile;

namespace HyprShelld {

class WifiBackend;

class WifiClient : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    Q_PROPERTY(QVariantList adapters READ adapters NOTIFY changed)
    Q_PROPERTY(QVariantList networks READ networks NOTIFY changed)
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
    QString status() const;
    QString error() const;
    bool busy() const;

    Q_INVOKABLE void scan(const QString &adapter);
    Q_INVOKABLE void join(const QString &adapter, const QString &network, const QString &password);
    Q_INVOKABLE void disconnectWifi(const QString &adapter);
    Q_INVOKABLE void cancel();

signals:
    void activeChanged();
    void changed();

private:
    enum class Action { Scan, Join, Disconnect };
    void perform(Action action, const QString &adapter, const QString &network = {}, const QString &password = {});
    void providerChanged();
    void releaseProviders();
    QVariantList rows(bool listNetworks) const;

    bool active_ = false;
    WifiBackend *nm_ = nullptr;
    WifiBackend *iwd_ = nullptr;
    WifiBackend *operation_ = nullptr;
    QString localError_;
    std::unique_ptr<QLockFile> operationLock_;
};

} // namespace HyprShelld
