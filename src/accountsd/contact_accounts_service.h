#pragma once

#include "contact_accounts.h"

#include <QDBusConnection>
#include <QDBusContext>
#include <QDBusMessage>
#include <QDBusServiceWatcher>
#include <QThreadPool>
#include <QTimer>

namespace HyprShelld::Accounts {

class ContactAccountsService final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.Accounts.Contacts1")
public:
    ContactAccountsService(QDBusConnection bus, const QString &path,
                           std::shared_ptr<CredentialVault> vault);
    ~ContactAccountsService() override;
    bool dependsOn(const QString &account) const;

public slots:
    QByteArray Manage(const QByteArray &request);
    QByteArray Transfer(const QByteArray &request);

signals:
    void Changed();
    // Introspection only. The sign-in link is sent to its requesting peer.
    void AuthorizationRequired(const QString &requestId, const QString &url);

private:
    struct Call {
        QDBusMessage message;
        bool settings;
        QVariantMap request;
    };
    bool admitted(const QString &owner, bool settings) const;
    QByteArray receive(const QByteArray &request, bool settings);
    void start(Call call);
    void finished(const Call &call, const QVariantMap &reply);

    QDBusConnection bus_;
    ContactAccounts accounts_;
    QThreadPool worker_;
    QTimer deadline_;
    QTimer expiry_;
    QDBusServiceWatcher owners_;
    std::shared_ptr<ContactCancellation> active_;
    QString activeOwner_, activeId_;
    bool managing_ = false;
    bool connecting_ = false;
    QString discoveryOwner_;
    QString browserRequest_;
    RegisteredServiceAuthorization authorize(const QString &requestId, const ResolvedAccount &account,
        const Credential &credential, const ContactCancellation &cancel);
    std::optional<Call> pending_;
};

} // namespace HyprShelld::Accounts
