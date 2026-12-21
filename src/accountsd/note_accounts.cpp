#include "note_accounts.h"

#include "accounts_service.h"
#include "application/first_party_application_gate.h"
#include "application/session_bus_peer.h"
#include "component/strict_json.h"
#include "fastmail_notes_provider.h"
#include "nextcloud_notes_provider.h"
#include "nextcloud_provider.h"

#include <QCryptographicHash>
#include <QDBusConnectionInterface>
#include <QDBusReply>
#include <QJsonArray>
#include <QJsonDocument>
#include <QScopeGuard>
#include <QSet>
#include <QUuid>

namespace HyprShelld::Accounts {
namespace {
constexpr qsizetype transferLimit = 5 * 1024 * 1024;
constexpr qsizetype fastmailReplyLimit = 16 * 1024 * 1024;
const QByteArray denied = R"({"error":"denied"})";
const QByteArray unavailable = R"({"error":"unavailable"})";
const QByteArray uncertain = R"({"error":"uncertain"})";

QString receipt(const QJsonArray &values)
{
    return QString::fromLatin1(QCryptographicHash::hash(
        QJsonDocument(values).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex());
}

struct NotesAccess {
    const AuthorizationGrant *grant = nullptr;
    QString loginName;
    QString binding;
};

// Fastmail IMAP may be a standalone service or attached to another identity.
// Only its tested incoming credential is eligible. Emaild has separate consent.
NotesAccess notesAccess(const AccountSnapshot &snapshot, const AccountRecord &account)
{
    if (account.removalPending || !validAccountId(account.id)
        || !validAccountId(account.primaryGrantId) || !account.lastCheckedUtc.isValid()
        || account.identity.isEmpty())
        return {};
    const bool fastmail = account.providerId == "fastmail";
    const auto *mail = fastmail ? findEmailConnection(snapshot, account.id) : nullptr;
    if (fastmail && (!mail || mail->adapter != "imap-smtp" || !validAccountId(mail->id)
        || !mail->lastCheckedUtc.isValid() || !mail->email || mail->registered || mail->companion
        || mail->experimental || (mail->grantIds.size() != 1 && mail->grantIds.size() != 2)))
        return {};
    const auto *grant = findGrant(snapshot, fastmail ? mail->grantIds.first() : account.primaryGrantId);
    if (!grant || !validAccountId(grant->id) || grant->accountId != account.id
        || grant->credential.accountId != account.id || !validCredentialReference(grant->credential)
        || grant->renewalPending || !grant->clientId.isEmpty() || !grant->grantedScopes.isEmpty())
        return {};
    if (fastmail) {
        const auto &incoming = mail->email->incoming;
        const auto authority = canonicalMailAuthority(incoming);
        const bool shared = mail->grantIds.size() == 1;
        QStringList roles{"incoming"}, audiences{authority};
        if (shared) {
            roles.append("outgoing");
            audiences.append("smtps://smtp.fastmail.com:465");
        }
        if (grant->authType != "mail-password" || grant->roles != roles || grant->audiences != audiences
            || !validStoredMailEndpoint(incoming, "incoming") || !incoming.certificateSha256.isEmpty()
            || authority != "imaps://imap.fastmail.com:993"
            || (shared && (canonicalMailAuthority(mail->email->outgoing) != audiences.last()
                || mail->email->outgoing.loginName != incoming.loginName)))
            return {};
        return {grant, incoming.loginName, receipt({account.id, account.providerId, mail->id,
            authority, incoming.loginName, grant->id, grant->authType, grant->credential.generation})};
    }
    // Keep the original Nextcloud receipt so existing opt-ins survive upgrades.
    if (account.providerId != "nextcloud" || account.server.isEmpty()
        || NextcloudProvider::canonicalServer(account.server) != account.server
        || grant->authType != "nextcloud-login"
        || !grant->audiences.isEmpty() || !grant->roles.isEmpty())
        return {};
    return {grant, {}, receipt({account.id, account.providerId, account.server, account.identity,
                    grant->id, grant->authType, grant->credential.generation})};
}
}

NoteGrants::NoteGrants(const QString &path) : store_(path)
{
    const auto [status, data] = store_.loadNoteGrants();
    if (status != StoreStatus::Ready)
        return;
    if (!data.isEmpty()) {
        const auto result = Components::parseStrictJsonObject(data, {32 * 1024, 4});
        if (!result || result.value->size() != 2 || result.value->value("version") != 1
            || !result.value->value("notes").isObject())
            return;
        grants_ = result.value->value("notes").toObject();
        if (grants_.size() > 32)
            return;
        QSet<QString> generations;
        for (auto it = grants_.constBegin(); it != grants_.constEnd(); ++it) {
            const auto row = it.value().toObject();
            const auto hash = row.value("binding").toString().toLatin1();
            const auto generation = row.value("generation").toString();
            if (!validAccountId(it.key()) || row.size() != 3 || hash.size() != 64
                || QByteArray::fromHex(hash).toHex() != hash || !row.value("enabled").isBool()
                || !validAccountId(generation) || generations.contains(generation))
                return;
            generations.insert(generation);
        }
    }
    ready_ = true;
}

QJsonObject NoteGrants::state(const AccountSnapshot &snapshot, const AccountRecord &account) const
{
    const auto hash = notesAccess(snapshot, account).binding;
    if (!ready_ || hash.isEmpty())
        return {};
    const auto row = grants_.value(account.id).toObject();
    const bool enabled = row.value("enabled").toBool() && row.value("binding") == hash;
    return {{"enabled", enabled}, {"revision", receipt({hash, row.value("generation").toString(), enabled})}};
}

QByteArray NoteGrants::status(const AccountSnapshot &snapshot) const
{
    if (!ready_)
        return {};
    QJsonObject rows;
    for (const auto &account : snapshot.accounts) {
        const auto row = state(snapshot, account);
        if (!row.isEmpty())
            rows.insert(account.id, row);
    }
    return QJsonDocument(rows).toJson(QJsonDocument::Compact);
}

QByteArray NoteGrants::list(const AccountSnapshot &snapshot) const
{
    if (!ready_)
        return {};
    QList<const AccountRecord *> enabled;
    for (const auto &account : snapshot.accounts) {
        if (state(snapshot, account).value("enabled").toBool())
            enabled.append(&account);
    }
    QJsonArray rows;
    for (const auto *account : enabled) {
        auto label = account->displayName.trimmed().isEmpty() ? account->identity : account->displayName;
        if (account->providerId == "fastmail") {
            label = notesAccess(snapshot, *account).loginName;
        } else if (enabled.size() > 1) {
            const auto host = QUrl(account->server).authority(QUrl::FullyEncoded);
            label = account->identity + " · " + host;
            // Separate installations can share a host and username. Keep
            // their private instance paths out of the editor's library.
            for (const auto *other : enabled) {
                if (other != account && other->identity == account->identity
                    && QUrl(other->server).authority(QUrl::FullyEncoded) == host) {
                    label += " · " + account->id.left(8);
                    break;
                }
            }
            if (label.size() > 1024)
                label = account->id + " · " + host.left(512);
        }
        const auto generation = grants_.value(account->id).toObject().value("generation");
        QJsonObject row{{"id", account->id}, {"generation", generation}, {"label", label}};
        if (account->providerId == "fastmail")
            row.insert("provider", "fastmail");
        rows.append(row);
    }
    return QJsonDocument(rows).toJson(QJsonDocument::Compact);
}

bool NoteGrants::save(const QJsonObject &rows)
{
    const auto data = QJsonDocument(QJsonObject{{"version", 1}, {"notes", rows}}).toJson(QJsonDocument::Compact);
    if (store_.saveNoteGrants(data) != StoreStatus::Ready) {
        // A rename may have succeeded before directory synchronization failed.
        ready_ = false;
        return false;
    }
    grants_ = rows;
    return true;
}

void NoteGrants::reconcile(const AccountSnapshot &snapshot)
{
    if (!ready_ || grants_.isEmpty())
        return;
    QJsonObject rows;
    for (const auto &account : snapshot.accounts) {
        const auto row = grants_.value(account.id).toObject();
        if (!row.isEmpty() && row.value("binding") == notesAccess(snapshot, account).binding)
            rows.insert(account.id, row);
    }
    if (rows != grants_)
        save(rows);
}

bool NoteGrants::setEnabled(const AccountSnapshot &snapshot, const QString &accountId,
                            const QString &revision, bool enabled)
{
    const auto *account = findAccount(snapshot, accountId);
    if (!account || revision.size() != 64)
        return false;
    const auto current = state(snapshot, *account);
    if (current.value("revision") != revision || current.value("enabled") == enabled)
        return false;
    // Keep a fresh revision even when disabled so replaying the initial
    // opt-in after disconnect cannot silently reauthorize this account.
    auto rows = grants_;
    rows.insert(accountId, QJsonObject{{"binding", notesAccess(snapshot, *account).binding}, {"enabled", enabled},
        {"generation", QUuid::createUuid().toString(QUuid::WithoutBraces)}});
    return save(rows);
}

bool NoteGrants::permits(const AccountSnapshot &snapshot, const QString &accountId,
                         const QString &generation) const
{
    const auto *account = findAccount(snapshot, accountId);
    return account && validAccountId(generation)
        && grants_.value(accountId).toObject().value("generation") == generation
        && state(snapshot, *account).value("enabled").toBool();
}

NoteAccountsService::NoteAccountsService(QDBusConnection bus, const QString &path, AccountsService &accounts,
                                         std::shared_ptr<CredentialVault> vault)
    : bus_(std::move(bus)), accounts_(accounts), vault_(std::move(vault)), grants_(path),
      owners_(notepaddBus, bus_, QDBusServiceWatcher::WatchForOwnerChange)
{
    worker_.setMaxThreadCount(1);
    deadline_.setSingleShot(true);
    connect(&deadline_, &QTimer::timeout, this, &NoteAccountsService::abort);
    connect(&owners_, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &oldOwner, const QString &) {
        if (active_ && active_->message.service() == oldOwner)
            abort();
    });
    connect(&accounts_, &AccountsService::SnapshotChanged, this, &NoteAccountsService::notify);
    notify();
}

NoteAccountsService::~NoteAccountsService()
{
    abort();
    worker_.waitForDone();
}

void NoteAccountsService::notify()
{
    const auto snapshot = accounts_.credentialLeaseSnapshot();
    const bool ready = accounts_.credentialLeaseReady();
    if (ready)
        grants_.reconcile(snapshot);
    if (active_ && !grants_.permits(snapshot, active_->accountId, active_->generation))
        abort();
    const auto status = ready ? grants_.status(snapshot) : QByteArray{};
    const auto list = ready ? grants_.list(snapshot) : QByteArray{};
    if (lastStatus_ != status || lastList_ != list) {
        lastStatus_ = status;
        lastList_ = list;
        emit Changed();
    }
}

bool NoteAccountsService::editor(const QString &sender) const
{
    return bus_.interface() && bus_.interface()->serviceOwner(notepaddBus).value() == sender
        && isSessionBusPeer(bus_, sender, "hyprshelld-notepadd.service", HYPRSHELLD_NOTEPADD_PATH);
}

bool NoteAccountsService::authorized() const
{
    return active_ && grants_.permits(accounts_.credentialLeaseSnapshot(), active_->accountId,
                                      active_->generation) && editor(active_->message.service());
}

QByteArray NoteAccountsService::Status()
{
    if (!calledFromDBus() || !isSessionBusPeer(bus_, message().service(), nullptr, HYPRSHELLD_SETTINGS_PATH))
        return {};
    return lastStatus_;
}

bool NoteAccountsService::SetEnabled(const QString &accountId, const QString &revision, bool enabled)
{
    if (!calledFromDBus() || !isSessionBusPeer(bus_, message().service(), nullptr, HYPRSHELLD_SETTINGS_PATH))
        return false;
    const bool saved = grants_.setEnabled(accounts_.credentialLeaseSnapshot(), accountId, revision, enabled);
    notify();
    return saved;
}

QByteArray NoteAccountsService::List()
{
    if (!calledFromDBus() || !editor(message().service()))
        return {};
    return lastList_;
}

QByteArray NoteAccountsService::Request(const QString &accountId, const QString &generation,
                                        const QByteArray &request)
{
    if (!calledFromDBus() || !editor(message().service()))
        return denied;
    const auto snapshot = accounts_.credentialLeaseSnapshot();
    if (!grants_.permits(snapshot, accountId, generation))
        return denied;
    if (request.isEmpty() || request.size() > transferLimit)
        return R"({"error":"invalid"})";
    if (active_ || cancellation_)
        return R"({"error":"busy"})";
    const auto *account = findAccount(snapshot, accountId);
    const auto reference = notesAccess(snapshot, *account).grant->credential;
    setDelayedReply(true);
    active_ = Call{message(), accountId, generation, request};
    cancellation_ = makeVaultCancellation();
    deadline_.start(5000);
    worker_.start([this, reference, cancel = cancellation_] {
        auto result = vault_->read(reference, false, cancel.get());
        QMetaObject::invokeMethod(this, [this, result = std::move(result)]() mutable {
            startProvider(std::move(result));
        }, Qt::QueuedConnection);
    });
    return {};
}

void NoteAccountsService::startProvider(VaultResult result)
{
    cancellation_.reset();
    auto &credential = result.credential;
    const auto clear = qScopeGuard([&] {
        credential.password.fill('\0');
        credential.loginName.fill(QChar{});
    });
    if (!active_)
        return;
    if (!authorized() || result.status != VaultStatus::Ready
        || credential.password.isEmpty() || !credential.password.isValidUtf8()) {
        finish(unavailable);
        return;
    }
    const auto snapshot = accounts_.credentialLeaseSnapshot();
    const auto *account = findAccount(snapshot, active_->accountId);
    const auto access = notesAccess(snapshot, *account);
    const bool fastmail = account->providerId == "fastmail";
    Credential expected{fastmail ? access.loginName : credential.loginName, credential.password};
    if (fastmail) {
        expected.providerId = "mail-password";
        expected.authorities = access.grant->audiences;
    }
    if (credential != expected) {
        finish(unavailable);
        return;
    }
    deadline_.start(35000);
    auto password = QString::fromUtf8(credential.password);
    auto start = [this, account, &credential, &password]<typename Provider>(Provider *provider) {
        provider->setAuthorized([this] { return authorized(); });
        connect(provider, &Provider::finished, this, &NoteAccountsService::finish);
        provider->start(account->server, credential.loginName, password, active_->request);
    };
    if (fastmail) {
        fastmail_ = new FastmailNotesProvider(this);
        start(fastmail_);
    } else {
        provider_ = new NextcloudNotesProvider(this);
        start(provider_);
    }
    password.fill(QChar{});
}

void NoteAccountsService::abort()
{
    // Retain the worker slot until read() actually returns, even if a vault
    // implementation ignores cancellation. No late result can start a request.
    if (cancellation_)
        cancelVaultOperation(cancellation_);
    if (provider_)
        provider_->cancel();
    if (fastmail_)
        fastmail_->cancel();
    if (active_)
        finish({});
}

void NoteAccountsService::finish(const QByteArray &response)
{
    deadline_.stop();
    const auto replyLimit = fastmail_ ? fastmailReplyLimit : transferLimit;
    const bool submitted = (provider_ && provider_->mutationSubmitted())
        || (fastmail_ && fastmail_->mutationSubmitted());
    if (fastmail_) {
        fastmail_->disconnect(this);
        fastmail_->deleteLater();
        fastmail_ = nullptr;
    }
    if (provider_) {
        provider_->disconnect(this);
        provider_->deleteLater();
        provider_ = nullptr;
    }
    if (!active_)
        return;
    // Never return note content after revocation. A submitted write may
    // already have reached the server and must not be blindly retried.
    auto reply = response;
    if (!authorized())
        reply = submitted ? uncertain : denied;
    else if (response.isEmpty() || response.size() > replyLimit)
        reply = submitted ? uncertain : unavailable;
    bus_.send(active_->message.createReply(QVariant(reply)));
    active_.reset();
}

} // namespace HyprShelld::Accounts
