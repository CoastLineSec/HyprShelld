#pragma once

#include "credential_vault.h"

#include <QDBusConnection>
#include <QDBusContext>
#include <QDBusMessage>
#include <QDBusServiceWatcher>
#include <QJsonObject>
#include <QThreadPool>
#include <QTimer>

namespace HyprShelld {
class AccountsService;
}

namespace HyprShelld::Accounts {
class FastmailNotesProvider;
class NextcloudNotesProvider;

class NoteGrants final {
public:
    explicit NoteGrants(const QString &path);
    QByteArray status(const AccountSnapshot &snapshot) const;
    QByteArray list(const AccountSnapshot &snapshot) const;
    bool setEnabled(const AccountSnapshot &snapshot, const QString &accountId,
                    const QString &revision, bool enabled);
    bool permits(const AccountSnapshot &snapshot, const QString &accountId,
                 const QString &generation) const;
    void reconcile(const AccountSnapshot &snapshot);

private:
    QJsonObject state(const AccountSnapshot &snapshot, const AccountRecord &account) const;
    bool save(const QJsonObject &rows);
    AccountStore store_;
    QJsonObject grants_;
    bool ready_ = false;
};

class NoteAccountsService final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.Accounts.Notes1")

public:
    NoteAccountsService(QDBusConnection bus, const QString &path, AccountsService &accounts,
                        std::shared_ptr<CredentialVault> vault);
    ~NoteAccountsService() override;

public slots:
    QByteArray Status();
    bool SetEnabled(const QString &accountId, const QString &revision, bool enabled);
    QByteArray List();
    QByteArray Request(const QString &accountId, const QString &generation, const QByteArray &request);

signals:
    void Changed();

private:
    struct Call {
        QDBusMessage message;
        QString accountId;
        QString generation;
        QByteArray request;
    };
    bool editor(const QString &sender) const;
    bool authorized() const;
    void notify();
    void startProvider(VaultResult result);
    void abort();
    void finish(const QByteArray &response);

    QDBusConnection bus_;
    AccountsService &accounts_;
    std::shared_ptr<CredentialVault> vault_;
    NoteGrants grants_;
    QByteArray lastStatus_, lastList_;
    QDBusServiceWatcher owners_;
    QTimer deadline_;
    QThreadPool worker_;
    std::shared_ptr<GCancellable> cancellation_;
    std::optional<Call> active_;
    NextcloudNotesProvider *provider_ = nullptr;
    FastmailNotesProvider *fastmail_ = nullptr;
};

} // namespace HyprShelld::Accounts
