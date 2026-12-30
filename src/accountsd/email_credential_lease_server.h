#pragma once

#include "account_store.h"
#include "credential_vault.h"
#include "email_credential_lease_protocol.h"

#include <QByteArray>
#include <QDBusConnection>
#include <QHash>
#include <QLocalServer>
#include <QPointer>
#include <QQueue>
#include <QThreadPool>
#include <QTimer>

#include <functional>
#include <memory>
#include <optional>
#include <utility>

#include <sys/types.h>

class QLocalSocket;

namespace HyprShelld::Accounts {

struct EmailCredentialPeerEvidence {
    uid_t socketUid = static_cast<uid_t>(-1);
    pid_t socketPid = -1;
    uid_t sessionUid = static_cast<uid_t>(-1);
    pid_t emailBusOwnerPid = -1;
    QString executablePath;
    QString expectedExecutablePath;
    bool expectedExecutableOwnedByRoot = false;
    bool expectedExecutableImmutable = false;
    bool executableIdentityMatches = false;
    QString userUnit;
    QString processCgroup;
    QString unitControlGroup;
    QByteArray invocationId;
};

bool validEmailCredentialPeerEvidence(const EmailCredentialPeerEvidence &evidence,
                                      const QByteArray &claimedInvocationId,
                                      QString *errorCode = nullptr);

class EmailCredentialPeerEvidenceProvider {
public:
    virtual ~EmailCredentialPeerEvidenceProvider() = default;
    virtual EmailCredentialPeerEvidence evidence(pid_t pid, uid_t uid) = 0;
};

class SystemEmailCredentialPeerEvidenceProvider final
    : public EmailCredentialPeerEvidenceProvider {
public:
    SystemEmailCredentialPeerEvidenceProvider(QDBusConnection bus,
                                               QString expectedExecutablePath);
    EmailCredentialPeerEvidence evidence(pid_t pid, uid_t uid) override;

private:
    QDBusConnection bus_;
    QString expectedExecutablePath_;
};

struct EmailCredentialLeaseResolution {
    bool granted = false;
    QString errorCode;
    EmailCredentialLease::Granted lease;
};

using EmailApiLeaseCompletion = std::function<void(EmailCredentialLeaseResolution)>;
using EmailApiLeaseHandler = std::function<bool(const EmailCredentialLease::Request &,
                                                 EmailApiLeaseCompletion)>;

// Resolves authority only. The returned descriptor carries no secret.
std::optional<EmailCredentialLease::Granted> prepareEmailApiLease(
    const AccountSnapshot &snapshot, const EmailCredentialLease::Request &request,
    QString *accountId = nullptr);

EmailCredentialLeaseResolution resolveEmailCredentialLease(
    const AccountSnapshot &snapshot, CredentialVault &vault,
    const EmailCredentialLease::Request &request);
bool emailCredentialLeaseStillAuthorized(
    const AccountSnapshot &snapshot,
    const EmailCredentialLease::Granted &lease);

class EmailCredentialLeaseServer final : public QObject {
public:
    using SnapshotProvider = std::function<AccountSnapshot()>;

    EmailCredentialLeaseServer(QString socketPath,
                               std::unique_ptr<EmailCredentialPeerEvidenceProvider> evidenceProvider,
                               SnapshotProvider snapshotProvider,
                               std::shared_ptr<CredentialVault> vault,
                               QObject *parent = nullptr);
    ~EmailCredentialLeaseServer() override;

    bool start();
    void setApiLeaseHandler(EmailApiLeaseHandler handler) { apiLeaseHandler_ = std::move(handler); }
    QString socketPath() const { return socketPath_; }
    static QString defaultSocketPath();

private:
    struct ConnectionState {
        QByteArray challenge;
        QByteArray input;
        EmailCredentialPeerEvidence evidence;
        QByteArray claimedInvocationId;
        QString requestId;
        bool requestAccepted = false;
    };

    QString openChannel();
    QTimer retry_;
    int retryMs_ = 2000;
    QString lastFailure_;
    int publishedSocket_ = -1;

    void acceptConnections();
    void readRequest(QLocalSocket *socket);
    void deny(QLocalSocket *socket, const QString &requestId,
              const QString &errorCode);
    void finish(QLocalSocket *socket, EmailCredentialLeaseResolution result);
    void rememberRequest(const QString &requestId);

    QString socketPath_;
    std::unique_ptr<EmailCredentialPeerEvidenceProvider> evidenceProvider_;
    SnapshotProvider snapshotProvider_;
    EmailApiLeaseHandler apiLeaseHandler_;
    std::shared_ptr<CredentialVault> vault_;
    QLocalServer server_;
    QHash<QLocalSocket *, ConnectionState> connections_;
    QSet<QString> recentRequests_;
    QQueue<QString> requestOrder_;
    QThreadPool workers_;
};

} // namespace HyprShelld::Accounts
