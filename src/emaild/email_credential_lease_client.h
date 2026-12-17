#pragma once

#include "email_credential_lease_protocol.h"

#include <QByteArray>
#include <QString>

#include <optional>
#include <sys/types.h>

namespace HyprShelld::Emaild {

struct AccountsCredentialPeerEvidence {
    uid_t socketUid = static_cast<uid_t>(-1);
    pid_t socketPid = -1;
    uid_t sessionUid = static_cast<uid_t>(-1);
    pid_t accountsBusOwnerPid = -1;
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

bool validAccountsCredentialPeerEvidence(
    const AccountsCredentialPeerEvidence &evidence,
    QString *errorCode = nullptr);

// Returns no value when the payload is not a denial. A decoded denial is
// accepted only when it is bound to the request that is currently in flight.
std::optional<QString> emailCredentialLeaseDenialError(
    const QByteArray &payload, const QString &expectedRequestId);

class SecureLeaseBytes final {
public:
    SecureLeaseBytes() = default;
    explicit SecureLeaseBytes(QByteArray bytes) : bytes_(std::move(bytes)) {}
    ~SecureLeaseBytes() { clear(); }
    SecureLeaseBytes(const SecureLeaseBytes &) = delete;
    SecureLeaseBytes &operator=(const SecureLeaseBytes &) = delete;
    SecureLeaseBytes(SecureLeaseBytes &&other) noexcept
        : bytes_(std::move(other.bytes_)) {}
    SecureLeaseBytes &operator=(SecureLeaseBytes &&other) noexcept
    {
        if (this != &other) {
            clear();
            bytes_ = std::move(other.bytes_);
        }
        return *this;
    }

    const QByteArray &bytes() const { return bytes_; }
    bool isEmpty() const { return bytes_.isEmpty(); }
    void clear()
    {
        bytes_.detach();
        bytes_.fill('\0');
        bytes_.clear();
        bytes_.squeeze();
    }

private:
    QByteArray bytes_;
};

struct EmailCredentialLeaseResult {
    bool granted = false;
    QString errorCode;
    QString requestId;
    QString profileId;
    QString role;
    QString bindingReceipt;
    quint64 bindingGeneration = 0;
    QString credentialGeneration;
    QString audience;
    QString loginName;
    EmailCredentialLease::EndpointDescriptor endpoint;
    qint64 expiresAtUnixMs = 0;
    SecureLeaseBytes secret;

    EmailCredentialLeaseResult() = default;
    EmailCredentialLeaseResult(const EmailCredentialLeaseResult &) = delete;
    EmailCredentialLeaseResult &operator=(const EmailCredentialLeaseResult &) = delete;
    EmailCredentialLeaseResult(EmailCredentialLeaseResult &&) noexcept = default;
    EmailCredentialLeaseResult &operator=(EmailCredentialLeaseResult &&) noexcept = default;
};

// Dormant until a provider adapter requests a role. It performs one blocking,
// bounded exchange and therefore belongs on an Emaild worker, never the UI or
// D-Bus service thread.
class EmailCredentialLeaseClient final {
public:
    explicit EmailCredentialLeaseClient(QString socketPath = {});
    EmailCredentialLeaseResult acquire(EmailCredentialLease::Request request,
                                       int timeoutMilliseconds = 3000) const;
    static QString defaultSocketPath();

private:
    bool authenticateServer(qintptr socketDescriptor) const;
    QString socketPath_;
};

} // namespace HyprShelld::Emaild
