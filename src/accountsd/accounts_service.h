#pragma once

#include "account_store.h"
#include "credential_vault.h"
#include "email_credential_lease_server.h"
#include "icloud_drive_adapter.h"
#include <QDBusConnection>
#include <QDBusContext>
#include <QHash>
#include <QObject>
#include <QThreadPool>
#include <QTimer>
#include <functional>
#include <memory>

namespace HyprShelld {
class NextcloudProvider;
class GoogleProvider;
class MicrosoftProvider;
class FastmailProvider;
class CalDavProvider;
class WebDavProvider;
class DropboxProvider;
class CalendarBridge;
class ProtonDriveCompanion;
struct ProtonDriveCompanionResult;
struct CalDavDiscovery;
struct WebDavDiscovery;

namespace Accounts {
class MailProbe;
class ProtonBridgeCompanion;
class EmailConsumerBridge;
struct EmailReconcileResult;
struct ProtonBridgeCompanionResult;
struct MailConnection;
struct MailProbeResult;
}

class AccountsService final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.Accounts1")
public:
    explicit AccountsService(QDBusConnection bus,
        QString registry = Accounts::AccountStore::defaultPath(),
        std::shared_ptr<Accounts::CredentialVault> vault = {},
        NextcloudProvider *provider = nullptr, QObject *parent = nullptr, GoogleProvider *google = nullptr,
        MicrosoftProvider *microsoft = nullptr, FastmailProvider *fastmail = nullptr,
        CalDavProvider *caldav = nullptr, std::shared_ptr<Accounts::MailProbe> mailProbe = {},
        WebDavProvider *webdav = nullptr, DropboxProvider *dropbox = nullptr,
        Accounts::ProtonBridgeCompanion *protonBridge = nullptr,
        ProtonDriveCompanion *protonDrive = nullptr,
        ICloudDriveAdapter *icloudDrive = nullptr,
        Accounts::EmailConsumerBridge *emailConsumerBridge = nullptr);
    ~AccountsService() override;
    void setContactsDependency(std::function<bool(const QString &)> check) {
        contactsDependency_ = std::move(check);
    }

    // Private in-process handoff to the AF_UNIX lease server. This snapshot
    // contains no credential bytes; the lease resolver separately reads the
    // exact authorized generation from Secret Service.
    bool credentialLeaseReady() const { return storeReady_; }
    Accounts::AccountSnapshot credentialLeaseSnapshot() const;
    Accounts::AccountSnapshot emailCredentialLeaseSnapshot() const { return credentialLeaseSnapshot(); }
    using DriveRenewal = std::function<void(const Accounts::AccountSnapshot &, const Accounts::AccountSnapshot &,
                                              const QString &)>;
    void setDriveRenewal(DriveRenewal renew) { driveRenewal_ = std::move(renew); }
    bool requestDriveCredential(const QString &connectionId, std::function<void(QByteArray)> completed);
    bool requestEmailApiLease(const EmailCredentialLease::Request &request,
                              Accounts::EmailApiLeaseCompletion completed);

public slots:
    QString GetSnapshot() const;
    bool BeginNextcloud(const QString &requestId, const QString &server, const QString &reconnectAccountId);
    bool BeginGoogle(const QString &requestId, const QString &reconnectAccountId);
    bool BeginMicrosoft(const QString &requestId, const QString &reconnectAccountId);
    bool BeginFastmail(const QString &requestId, const QString &reconnectAccountId);
    bool BeginServiceAuthorization(const QString &requestId, const QString &accountId, const QString &serviceKind);
    bool BeginDropboxFiles(const QString &requestId, const QString &reconnectAccountId);
    bool BeginProtonBridgeEmail(const QString &requestId, const QString &reconnectAccountId,
                               const QString &mailboxIdentity, const QString &bridgePassword,
                               int imapPort, const QString &imapSecurity,
                               int smtpPort, const QString &smtpSecurity,
                               const QString &certificateSha256);
    bool BeginProtonDriveFiles(const QString &requestId, const QString &reconnectAccountId);
    bool BeginICloudDriveFiles(const QString &requestId, const QString &accountId,
                              const QString &appleAccount, const QString &primaryPassword,
                              bool retainPrimaryPassword);
    bool SubmitICloudDriveChallenge(const QString &requestId, const QString &response);
    bool BeginCalDav(const QString &requestId, const QString &provider, const QString &server,
                    const QString &loginName, const QString &appPassword, const QString &reconnectAccountId);
    bool ConnectCalendars(const QString &requestId, const QString &accountId,
                          const QString &loginName, const QString &appPassword);
    bool CheckCalendars(const QString &requestId, const QString &accountId);
    bool DisconnectCalendars(const QString &requestId, const QString &accountId);
    bool BeginMailPassword(const QString &requestId, const QString &accountId,
                           const QString &provider, const QString &incomingHost,
                           int incomingPort, const QString &incomingSecurity,
                           const QString &incomingLogin, const QString &incomingPassword,
                           const QString &outgoingHost, int outgoingPort,
                           const QString &outgoingSecurity, const QString &outgoingLogin,
                           const QString &outgoingPassword);
    bool CheckEmail(const QString &requestId, const QString &accountId);
    bool DisconnectEmail(const QString &requestId, const QString &accountId);
    bool SetEmailConsumerState(const QString &requestId, const QString &accountId,
                               const QString &activationState, bool backgroundEnabled);
    bool ConnectFiles(const QString &requestId, const QString &accountId,
                      const QString &provider, const QString &server,
                      const QString &loginName, const QString &appPassword);
    bool CheckFiles(const QString &requestId, const QString &accountId);
    bool DisconnectFiles(const QString &requestId, const QString &accountId);
    bool SetCalendarSharing(const QString &requestId, const QString &accountId, bool enabled);
    bool RequestCalendarAuthentication(const QString &sourceUid);
    bool CheckAccount(const QString &requestId, const QString &accountId);
    bool RemoveAccount(const QString &requestId, const QString &accountId);
    bool Cancel(const QString &requestId);

signals:
    void SnapshotChanged(const QString &snapshotJson);
    // Declared for introspection only. Sensitive/operation replies are sent
    // explicitly to the initiating unique name, never emitted as broadcasts.
    void AuthorizationRequired(const QString &requestId, const QString &loginUrl);
    void ICloudDriveChallenge(const QString &requestId, const QString &challenge,
                              const QString &hint);
    void OperationFinished(const QString &requestId, const QString &code, const QString &accountId);
    void operationCompleted(const QString &owner, const QString &requestId, const QString &code, const QString &accountId);
    void authorizationRequested(const QString &owner, const QString &requestId, const QString &loginUrl);
    void icloudDriveChallengeRequested(const QString &owner, const QString &requestId,
                                       const QString &challenge, const QString &hint);

private slots:
    void ownerChanged(const QString &name, const QString &oldOwner, const QString &newOwner);

private:
    struct Operation;
    QString caller() const;
    bool reject(const QString &name, const QString &message);
    bool admit(const QString &requestId, const QString &kind, const QString &accountId);
    bool save(Accounts::AccountSnapshot candidate);
    int indexOf(const QString &accountId) const;
    void publish();
    void finish(const QString &code = {});
    void cancelOperation();
    void vaultWork(std::function<Accounts::VaultResult(Accounts::CredentialVault &, GCancellable *)> work,
                   std::function<void(Accounts::VaultResult)> completed);
    void loginAuthenticated(const QString &server, const QString &loginName, const QString &password,
                            const QString &identity, const QString &displayName);
    bool beginSignIn(const QString &requestId, const QString &providerId, const QString &server,
                     const QString &reconnectAccountId);
    void oauthAuthenticated(const QString &providerId, const QString &identity, const QString &displayName, bool emailVerified,
                             const QStringList &scopes, const Accounts::Credential &credential);
    void registeredServiceAuthorized(const Accounts::RegisteredServiceAuthorization &authorization);
    void protonBridgeQualified(const Accounts::ProtonBridgeCompanionResult &bridgeResult);
    void protonDriveChecked(const ProtonDriveCompanionResult &result);
    void protonDriveFailed(const QString &code);
    void icloudDriveChallenge(const HyprShelld::ICloudDriveChallenge &challenge);
    void icloudDriveCompleted(const ICloudDriveResult &result);
    void icloudDriveFailed(ICloudDriveError error);
    void readICloudIdentityCredential();
    void readICloudRetainedPassword();
    void readICloudSessionCredential();
    void prepareICloudDriveCandidate(const ICloudDriveResult &result);
    bool checkRegisteredService(const QString &requestId, const QString &accountId, const QString &kind);
    void retainCredential(Accounts::ResolvedAccount candidate, const Accounts::Credential &credential);
    void calendarDiscovered(const CalDavDiscovery &discovery);
    void beginCalendarDiscovery(const Accounts::ResolvedAccount &account, const Accounts::Credential &credential);
    void mailWork(const Accounts::MailConnection &connection, QByteArray password,
                  std::function<void(Accounts::MailProbeResult)> completed);
    void beginMailProbes();
    void readEmailCredential(qsizetype index);
    void mailProbeCompleted(bool incoming, const Accounts::MailProbeResult &result);
    void prepareMailCandidate();
    void beginFilesDiscovery(const Accounts::ResolvedAccount &account,
                             const Accounts::Credential &credential, bool reusePrimary);
    void readFilesCredential();
    void webDavDiscovered(const WebDavDiscovery &discovery);
    void webDavFailed(const QString &code);
    void prepareFilesCandidate(const WebDavDiscovery &discovery);
    void stageServiceCandidate();
    void writeServiceCredential(qsizetype index);
    void commitServiceCandidate();
    void abandonServiceCandidate(const QString &code);
    bool disconnectService(const QString &requestId, const QString &accountId, const QString &kind);
    bool calendarOperation(const QString &requestId, const QString &accountId,
                           const QString &loginName, const QString &appPassword, bool checkOnly);
    void checked(const QString &identity, const QString &displayName);
    void providerFailed(const QString &code);
    void cleanReferences(const QString &accountId, bool allowPrompt, std::function<void(QString)> completed);
    void abandonCandidate(const QString &code);
    void startRemoval();
    void removeCredentials();
    bool rebuildCalendarBindings(Accounts::AccountSnapshot &snapshot, const QString &accountId,
                                 const QString &loginName = {}, bool includeNew = false);
    void calendarSourceChanged(const QString &sourceUid, const QString &syncState,
                               const QString &status, const QString &errorCode, bool published);
    void finishCalendarSharing();
    void replayEmailConsumerBindings();
    void replayNextEmailConsumerBinding(quint64 serial);
    void reconcileEmailBinding(const QString &requestId,
                               const Accounts::EmailConsumerBinding &binding,
                               std::function<void(Accounts::EmailReconcileResult)> completed);
    void markEmailPauseUnconfirmed(quint64 operationGeneration,
                                   const QString &expectedReceipt,
                                   const QString &code);
    static QString vaultError(Accounts::VaultStatus status);

    DriveRenewal driveRenewal_;
    std::function<bool(const QString &)> contactsDependency_;
    QDBusConnection bus_;
    Accounts::AccountStore store_;
    Accounts::AccountSnapshot saved_;
    bool storeReady_ = false;
    bool sharingReady_ = false;
    bool lastSaveMayHaveCommitted_ = false;
    std::shared_ptr<Accounts::CredentialVault> vault_;
    NextcloudProvider *provider_;
    GoogleProvider *google_;
    MicrosoftProvider *microsoft_;
    FastmailProvider *fastmail_;
    CalDavProvider *caldav_;
    std::shared_ptr<Accounts::MailProbe> mailProbe_;
    WebDavProvider *webdav_;
    DropboxProvider *dropbox_;
    Accounts::ProtonBridgeCompanion *protonBridge_;
    ProtonDriveCompanion *protonDrive_;
    ICloudDriveAdapter *icloudDrive_;
    Accounts::EmailConsumerBridge *emailConsumerBridge_ = nullptr;
    QThreadPool workers_;
    QTimer vaultDeadline_;
    std::shared_ptr<GCancellable> cancellation_;
    bool vaultBusy_ = false;
    std::unique_ptr<Operation> operation_;
    std::unique_ptr<Operation> queuedRemoval_;
    quint64 generation_ = 0;
    QHash<QString, QString> status_;
    QHash<QString, QString> calendarStatus_;
    QHash<QString, QString> emailStatus_;
    QHash<QString, QString> filesStatus_;
    std::unique_ptr<CalendarBridge> calendarBridge_;
    QHash<QString, QString> sourceStatus_;
    QHash<QString, QString> sourceErrors_;
    QHash<QString, QString> sourceReceipts_;
    QTimer sharingDeadline_;
    QStringList emailReplayAccounts_;
    qsizetype emailReplayIndex_ = 0;
    quint64 emailReplaySerial_ = 0;
};
} // namespace HyprShelld
