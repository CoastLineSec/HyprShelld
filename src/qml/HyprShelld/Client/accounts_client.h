#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <QObject>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>
#include <functional>

namespace HyprShelld {

class AccountsClient final : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY changed)
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(bool storeReady READ storeReady NOTIFY changed)
    Q_PROPERTY(bool googleAvailable READ googleAvailable NOTIFY changed)
    Q_PROPERTY(bool microsoftAvailable READ microsoftAvailable NOTIFY changed)
    Q_PROPERTY(bool fastmailAvailable READ fastmailAvailable NOTIFY changed)
    Q_PROPERTY(bool dropboxAvailable READ dropboxAvailable NOTIFY changed)
    Q_PROPERTY(bool protonMailAvailable READ protonMailAvailable NOTIFY changed)
    Q_PROPERTY(bool protonDriveAvailable READ protonDriveAvailable NOTIFY changed)
    Q_PROPERTY(bool icloudDriveAvailable READ icloudDriveAvailable NOTIFY changed)
    Q_PROPERTY(bool caldavAvailable READ caldavAvailable NOTIFY changed)
    Q_PROPERTY(bool calendarSharingAvailable READ calendarSharingAvailable NOTIFY changed)
    Q_PROPERTY(int serviceModelVersion READ serviceModelVersion NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QVariantList accounts READ accounts NOTIFY changed)
    Q_PROPERTY(QVariantMap driveAccess READ driveAccess NOTIFY driveAccessChanged)
    Q_PROPERTY(bool savingDriveAccess READ savingDriveAccess NOTIFY driveAccessChanged)
    Q_PROPERTY(QString driveAccessError READ driveAccessError NOTIFY driveAccessChanged)
    Q_PROPERTY(QString notesAccountId READ notesAccountId WRITE setNotesAccountId NOTIFY notesAccessChanged)
    Q_PROPERTY(QVariantMap notesAccess READ notesAccess NOTIFY notesAccessChanged)
    Q_PROPERTY(bool savingNotesAccess READ savingNotesAccess NOTIFY notesAccessChanged)
    Q_PROPERTY(QString notesAccessError READ notesAccessError NOTIFY notesAccessChanged)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY changed)
    Q_PROPERTY(QString notice READ notice NOTIFY changed)
    Q_PROPERTY(QString operation READ operation NOTIFY changed)
    Q_PROPERTY(QString icloudDriveChallenge READ icloudDriveChallenge NOTIFY changed)
    Q_PROPERTY(QString icloudDriveChallengeHint READ icloudDriveChallengeHint NOTIFY changed)
    Q_PROPERTY(bool cancelling READ cancelling NOTIFY changed)
public:
    explicit AccountsClient(QObject *parent = nullptr);
    AccountsClient(QDBusConnection connection, std::function<bool(const QUrl &)> openBrowser,
                   QObject *parent = nullptr);
    ~AccountsClient() override;
    bool active() const { return active_; }
    bool available() const { return available_; }
    bool storeReady() const { return storeReady_; }
    bool googleAvailable() const { return available_ && googleAvailable_; }
    bool microsoftAvailable() const { return available_ && microsoftAvailable_; }
    bool fastmailAvailable() const { return available_ && fastmailAvailable_; }
    bool dropboxAvailable() const { return available_ && dropboxAvailable_; }
    bool protonMailAvailable() const { return available_ && protonMailAvailable_; }
    bool protonDriveAvailable() const { return available_ && protonDriveAvailable_; }
    bool icloudDriveAvailable() const { return available_ && icloudDriveAvailable_; }
    bool caldavAvailable() const { return available_ && caldavAvailable_; }
    bool calendarSharingAvailable() const { return available_ && calendarSharingAvailable_; }
    int serviceModelVersion() const { return serviceModelVersion_; }
    bool busy() const { return serverBusy_ || !requestId_.isEmpty(); }
    QVariantList accounts() const { return accounts_; }
    QVariantMap driveAccess() const { return driveAccess_; }
    bool savingDriveAccess() const { return savingDriveAccess_; }
    QString driveAccessError() const { return driveAccessError_; }
    Q_INVOKABLE void setDriveVisible(const QString &accountId, const QString &revision, bool enabled);
    QString notesAccountId() const { return notesAccountId_; }
    void setNotesAccountId(const QString &accountId);
    QVariantMap notesAccess() const { return notesAccess_; }
    bool savingNotesAccess() const { return savingNotesAccess_; }
    QString notesAccessError() const { return notesAccessError_; }
    Q_INVOKABLE void setNotesEnabled(const QString &accountId, const QString &revision, bool enabled);
    // Native-only, validated non-secret EDS descriptors. Not a credential API.
    QVariantList calendarSources() const { return calendarSources_; }
    QString errorMessage() const { return error_; }
    QString notice() const { return notice_; }
    QString operation() const { return operation_; }
    QString icloudDriveChallenge() const { return icloudDriveChallenge_; }
    QString icloudDriveChallengeHint() const { return icloudDriveChallengeHint_; }
    bool cancelling() const { return cancellationRequested_; }
    void setActive(bool active);
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void beginNextcloud(const QString &server, const QString &reconnectAccountId = {});
    Q_INVOKABLE void beginGoogle(const QString &reconnectAccountId = {});
    Q_INVOKABLE void beginMicrosoft(const QString &reconnectAccountId = {});
    Q_INVOKABLE void beginFastmail(const QString &reconnectAccountId = {});
    Q_INVOKABLE void authorizeService(const QString &accountId, const QString &serviceKind);
    Q_INVOKABLE void beginDropboxFiles(const QString &reconnectAccountId = {});
    Q_INVOKABLE void beginProtonBridgeEmail(const QString &reconnectAccountId,
                                            const QString &mailboxIdentity,
                                            const QString &bridgePassword,
                                            int imapPort, const QString &imapSecurity,
                                            int smtpPort, const QString &smtpSecurity,
                                            const QString &certificateSha256);
    Q_INVOKABLE void beginProtonDriveFiles(const QString &reconnectAccountId = {});
    Q_INVOKABLE void beginICloudDriveFiles(const QString &accountId, const QString &appleAccount,
                                           const QString &primaryPassword, bool retainPrimaryPassword);
    Q_INVOKABLE void submitICloudDriveChallenge(const QString &response);
    Q_INVOKABLE void clearICloudDrivePrompt();
    Q_INVOKABLE void beginCalDav(const QString &provider, const QString &server, const QString &loginName,
                                const QString &appPassword, const QString &reconnectAccountId = {});
    Q_INVOKABLE void connectCalendars(const QString &accountId, const QString &loginName = {}, const QString &appPassword = {});
    Q_INVOKABLE void checkCalendars(const QString &accountId);
    Q_INVOKABLE void disconnectCalendars(const QString &accountId);
    Q_INVOKABLE void setCalendarSharing(const QString &accountId, bool enabled);
    Q_INVOKABLE void beginMailPassword(const QString &accountId, const QString &provider,
                                       const QString &incomingHost, int incomingPort,
                                       const QString &incomingSecurity, const QString &incomingLogin,
                                       const QString &incomingPassword, const QString &outgoingHost,
                                       int outgoingPort, const QString &outgoingSecurity,
                                       const QString &outgoingLogin, const QString &outgoingPassword);
    Q_INVOKABLE void checkEmail(const QString &accountId);
    Q_INVOKABLE void disconnectEmail(const QString &accountId);
    Q_INVOKABLE void setEmailConsumerState(const QString &accountId,
                                           const QString &activationState,
                                           bool backgroundEnabled);
    Q_INVOKABLE void connectFiles(const QString &accountId, const QString &provider,
                                  const QString &server, const QString &loginName,
                                  const QString &appPassword);
    Q_INVOKABLE void checkFiles(const QString &accountId);
    Q_INVOKABLE void disconnectFiles(const QString &accountId);
    Q_INVOKABLE void checkAccount(const QString &accountId);
    Q_INVOKABLE void removeAccount(const QString &accountId);
    Q_INVOKABLE void cancel();
signals:
    void changed();
    void driveAccessChanged();
    void notesAccessChanged();
private slots:
    void refreshDriveAccess();
    void refreshNotesAccess(bool changeFailed = false);
    void snapshotChanged(const QString &json, const QDBusMessage &message);
    void authorizationRequired(const QString &requestId, const QString &url, const QDBusMessage &message);
    void icloudDriveChallengeRequired(const QString &requestId, const QString &challenge,
                                      const QString &hint, const QDBusMessage &message);
    void operationFinished(const QString &requestId, const QString &code, const QString &accountId,
                           const QDBusMessage &message);
private:
    bool acceptSnapshot(const QString &json);
    void refreshSnapshot(bool preserveError);
    void clearNotesAccess();
    bool selectedNotesIdentity(bool enabling = false) const;
    bool canOperate() const;
    bool hasAccount(const QString &id, bool allowPendingRemoval, const QString &provider = {}) const;
    void beginOperation(const QString &operation, const QString &method, QVariantList args, const QString &provider = {});
    void finish(QString code);
    void cancelRemote();
    static QString errorMessageFor(const QString &code);
    QDBusConnection connection_;
    std::function<bool(const QUrl &)> openBrowser_;
    QTimer deadline_;
    QString owner_;
    quint64 observation_ = 0;
    bool active_ = false;
    bool available_ = false;
    bool storeReady_ = false;
    bool googleAvailable_ = false;
    bool microsoftAvailable_ = false;
    bool fastmailAvailable_ = false;
    bool dropboxAvailable_ = false;
    bool protonMailAvailable_ = false;
    bool protonDriveAvailable_ = false;
    bool icloudDriveAvailable_ = false;
    bool caldavAvailable_ = false;
    bool calendarSharingAvailable_ = false;
    int serviceModelVersion_ = 0;
    bool serverBusy_ = false;
    bool browserOpened_ = false;
    bool cancellationRequested_ = false;
    QString cancellationError_;
    QVariantList accounts_;
    quint64 driveObservation_ = 0;
    bool savingDriveAccess_ = false;
    QString driveAccessError_;
    QVariantMap driveAccess_;
    QString notesAccountId_;
    quint64 notesObservation_ = 0;
    bool savingNotesAccess_ = false;
    QString notesAccessError_;
    QVariantMap notesAccess_;
    QVariantList calendarSources_;
    QString requestId_;
    QString operation_;
    QString operationProvider_;
    QString icloudDriveChallenge_;
    QString icloudDriveChallengeHint_;
    QString error_;
    QString notice_;
};

} // namespace HyprShelld
