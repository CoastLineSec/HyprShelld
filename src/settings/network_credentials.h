#pragma once

#include "network/share_credentials.h"

#include <QObject>

namespace HyprShelld::Settings {

class NetworkCredentials final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QVariantList items READ items NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QString notice READ notice NOTIFY changed)

public:
    using QObject::QObject;
    ~NetworkCredentials() override;
    bool busy() const { return bool(cancel_); }
    QVariantList items() const;
    QString error() const { return error_; }
    QString notice() const { return notice_; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void updatePassword(const QString &id, const QString &password);
    Q_INVOKABLE void forget(const QString &id);

signals:
    void changed();

private:
    void start(Shares::Action action, const QString &id = {}, const Shares::Secret &password = {});
    QList<Shares::Account> accounts_;
    std::shared_ptr<_GCancellable> cancel_;
    QString error_, notice_;
};

} // namespace HyprShelld::Settings
