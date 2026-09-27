#include "accounts_service.h"
#include "nextcloud_provider.h"
#include "google_provider.h"
#include "microsoft_provider.h"
#include "fastmail_provider.h"
#include "caldav_provider.h"
#include "calendar_bridge.h"
#include <QDBusMessage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRunnable>
#include <QUuid>
#include <utility>

namespace HyprShelld {
using namespace Accounts;
namespace {
const QString interface = QStringLiteral("org.hyprshelld.Accounts1");
const QString objectPath = QStringLiteral("/org/hyprshelld/Accounts1");
QString uuid() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
VaultResult result(VaultStatus status) { return {status, {}}; }
bool calendarAccount(const QString &provider) {
    return provider == "icloud" || provider == "yahoo" || provider == "caldav";
}
bool calendarProvider(const QString &provider) {
    return calendarAccount(provider) || provider == "nextcloud" || provider == "fastmail";
}
bool calendarAccount(const ResolvedAccount &account) {
    return calendarAccount(account.providerId) || (account.providerId == "fastmail" && account.clientId.isEmpty());
}
bool calendarInput(const QString &login, const QString &password) {
    if (login.isEmpty() || login.size() > 1024 || password.isEmpty() || password.size() > 4096
        || !login.isValidUtf16() || !password.isValidUtf16() || login.contains(u':')) return false;
    for (const auto &text : {login, password}) for (const auto character : text)
        if (character.isNull() || character.category() == QChar::Other_Control
            || character.category() == QChar::Other_Format || character == QChar::LineSeparator
            || character == QChar::ParagraphSeparator) return false;
    return true;
}

QList<CalendarSourceBinding> calendarSources(const AccountSnapshot &snapshot) {
    QList<CalendarSourceBinding> result;
    for (const auto &binding : snapshot.consumerBindings)
        if (binding.consumer == "eds-calendar") result.append(binding.sources);
    return result;
}

qsizetype calendarSourceCount(const AccountSnapshot &snapshot) {
    qsizetype result = 0;
    for (const auto &binding : snapshot.consumerBindings)
        if (binding.consumer == "eds-calendar") result += binding.sources.size();
    return result;
}

QString authTypeFor(const QString &provider, bool calendarCredential) {
    if (calendarCredential) return QStringLiteral("caldav-password");
    if (provider == "nextcloud") return QStringLiteral("nextcloud-login");
    if (provider == "google") return QStringLiteral("google-oauth");
    if (provider == "microsoft") return QStringLiteral("microsoft-oauth");
    if (provider == "fastmail") return QStringLiteral("fastmail-oauth");
    return QStringLiteral("caldav-password");
}

void eraseAccountGraph(AccountSnapshot &snapshot, const QString &accountId) {
    snapshot.accounts.removeIf([&](const AccountRecord &value) { return value.id == accountId; });
    snapshot.grants.removeIf([&](const AuthorizationGrant &value) { return value.accountId == accountId; });
    snapshot.serviceConnections.removeIf([&](const ServiceConnection &value) { return value.accountId == accountId; });
    snapshot.consumerBindings.removeIf([&](const ConsumerBinding &value) { return value.accountId == accountId; });
    snapshot.cleanupRecords.removeIf([&](const CleanupRecord &value) { return value.credential.accountId == accountId; });
}

void detachAccountGraph(AccountSnapshot &snapshot, const QString &accountId) {
    snapshot.accounts.removeIf([&](const AccountRecord &value) { return value.id == accountId; });
    snapshot.grants.removeIf([&](const AuthorizationGrant &value) { return value.accountId == accountId; });
    snapshot.serviceConnections.removeIf([&](const ServiceConnection &value) { return value.accountId == accountId; });
    snapshot.cleanupRecords.removeIf([&](const CleanupRecord &value) { return value.credential.accountId == accountId; });
    for (auto &binding : snapshot.consumerBindings) if (binding.accountId == accountId) {
        binding.enabled = false;
        binding.serviceConnectionId.clear();
        for (auto &source : binding.sources) source.retained = true;
    }
    snapshot.consumerBindings.removeIf([&](const ConsumerBinding &binding) {
        return binding.accountId == accountId && binding.sources.isEmpty();
    });
}

struct ServiceState {
    QString providerCapability = QStringLiteral("unknown");
    QString implementation = QStringLiteral("not-implemented");
    QString readiness = QStringLiteral("not-applicable");
    QString authorization = QStringLiteral("not-applicable");
    QString validation = QStringLiteral("not-checked");
    QString lastValidated;
    QString connectionErrorCode;
    bool consumerEnabled = false;
    QString consumerState = QStringLiteral("unavailable");
    QString syncHealth = QStringLiteral("not-running");
    QString consumerErrorCode;

    QJsonObject json() const {
        return {{"providerCapability", providerCapability}, {"implementation", implementation},
            {"readiness", readiness}, {"authorization", authorization}, {"validation", validation},
            {"lastValidated", lastValidated}, {"connectionErrorCode", connectionErrorCode},
            {"consumerEnabled", consumerEnabled}, {"consumerState", consumerState},
            {"syncHealth", syncHealth}, {"consumerErrorCode", consumerErrorCode}};
    }
};

QString offeredService(const QString &provider, const QString &kind) {
    if (kind == "calendar") return QStringLiteral("available");
    if (kind == "email") {
        if (provider == "caldav") return QStringLiteral("not-offered");
        if (provider == "nextcloud") return QStringLiteral("conditional");
        return QStringLiteral("available");
    }
    if (provider == "yahoo" || provider == "caldav") return QStringLiteral("not-offered");
    return provider == "icloud" ? QStringLiteral("conditional") : QStringLiteral("available");
}

QJsonObject serviceStates(const ResolvedAccount &account, const QString &calendarState,
                          const QString &sharingState, const QString &sharingError,
                          bool storeReady, bool caldavReady, bool sharingReady) {
    ServiceState calendar;
    calendar.providerCapability = offeredService(account.providerId, QStringLiteral("calendar"));
    const bool calendarImplemented = calendarProvider(account.providerId);
    calendar.implementation = calendarImplemented ? QStringLiteral("implemented") : QStringLiteral("not-implemented");
    calendar.readiness = calendarImplemented ? (storeReady && caldavReady ? QStringLiteral("ready")
                                                                            : QStringLiteral("dependency-unavailable"))
                                               : QStringLiteral("not-applicable");
    if (!storeReady) calendar.authorization = QStringLiteral("unknown");
    else if (account.removalPending) calendar.authorization = QStringLiteral("removal-pending");
    else if (account.calendar) calendar.authorization = calendarState == "reconnect-required"
        ? QStringLiteral("reconnect-required") : QStringLiteral("authorized");
    else calendar.authorization = calendar.providerCapability == "not-offered"
        ? QStringLiteral("not-applicable") : QStringLiteral("not-authorized");
    if (account.calendar) {
        calendar.lastValidated = account.calendar->lastCheckedUtc.toUTC().toString(Qt::ISODateWithMs);
        calendar.validation = !storeReady ? QStringLiteral("failed")
            : calendarState == "connected" ? QStringLiteral("valid")
            : calendarState == "offline" ? QStringLiteral("offline")
            : calendarState == "vault-locked" || calendarState == "reconnect-required" ? QStringLiteral("blocked")
            : calendarState == "storage-error" ? QStringLiteral("failed") : QStringLiteral("not-checked");
        if (!storeReady) calendar.connectionErrorCode = QStringLiteral("storage-error");
        else if (calendarState == "offline" || calendarState == "vault-locked"
            || calendarState == "reconnect-required" || calendarState == "storage-error")
            calendar.connectionErrorCode = calendarState;
        calendar.consumerEnabled = account.calendarSharing;
        calendar.consumerState = storeReady && sharingReady ? sharingState : QStringLiteral("unavailable");
        calendar.consumerErrorCode = storeReady && sharingReady ? sharingError
            : account.calendarSharing ? QStringLiteral("storage-error") : QString();
        calendar.syncHealth = !storeReady || !sharingReady
            ? (account.calendarSharing ? QStringLiteral("blocked") : QStringLiteral("not-running"))
            : sharingState == "active" ? QStringLiteral("unknown")
            : sharingState == "offline" ? QStringLiteral("offline")
            : sharingState == "pause-unconfirmed" ? QStringLiteral("degraded")
            : sharingState == "backend-unavailable" || sharingState == "vault-locked"
                || sharingState == "binding-changed" || sharingState == "reconnect-required"
                ? QStringLiteral("blocked")
            : sharingState == "starting" || sharingState == "pausing" ? QStringLiteral("unknown")
            : QStringLiteral("not-running");
    } else {
        calendar.consumerState = storeReady && sharingReady && calendarImplemented
            ? QStringLiteral("off") : QStringLiteral("unavailable");
    }

    auto unavailable = [&](const QString &kind) {
        ServiceState value;
        value.providerCapability = offeredService(account.providerId, kind);
        value.authorization = !storeReady && value.providerCapability != "not-offered" ? QStringLiteral("unknown")
            : account.removalPending ? QStringLiteral("removal-pending")
            : value.providerCapability == "not-offered" ? QStringLiteral("not-applicable")
            : QStringLiteral("not-authorized");
        return value;
    };
    return {{"calendar", calendar.json()}, {"email", unavailable(QStringLiteral("email")).json()},
        {"files", unavailable(QStringLiteral("files")).json()}};
}
}

struct AccountsService::Operation {
    quint64 generation = 0;
    QString id, owner, kind, accountId, server, providerId;
    ResolvedAccount candidate;
    AccountSnapshot candidateSnapshot;
    Credential calendarCredential;
    CredentialReference stagedReference;
    QString replacedGeneration;
    bool staged = false;
    bool committed = false;
    bool cancelled = false;
    bool timedOut = false;
    bool sharingWait = false;
    ~Operation() { calendarCredential.password.fill('\0'); }
};

AccountsService::AccountsService(QDBusConnection bus, QString registry,
        std::shared_ptr<CredentialVault> vault, NextcloudProvider *provider, QObject *parent, GoogleProvider *google,
        MicrosoftProvider *microsoft, FastmailProvider *fastmail, CalDavProvider *caldav)
    : QObject(parent), bus_(std::move(bus)), store_(std::move(registry)),
      vault_(vault ? std::move(vault) : std::make_shared<SecretServiceVault>()),
      provider_(provider ? provider : new NextcloudProvider(this)),
      google_(google ? google : new GoogleProvider(this)),
      microsoft_(microsoft ? microsoft : new MicrosoftProvider(this)),
      fastmail_(fastmail ? fastmail : new FastmailProvider(this)),
      caldav_(caldav ? caldav : new CalDavProvider(this)) {
    const auto loaded = store_.load();
    storeReady_ = loaded.status == StoreStatus::Ready;
    if (storeReady_) saved_ = loaded.snapshot;
    calendarBridge_ = std::make_unique<CalendarBridge>(vault_, this);
    connect(calendarBridge_.get(), &CalendarBridge::sourceChanged, this, &AccountsService::calendarSourceChanged);
    sharingDeadline_.setSingleShot(true);
    sharingDeadline_.setInterval(50000);
    connect(&sharingDeadline_, &QTimer::timeout, this, [this] {
        if (operation_ && operation_->sharingWait) {
            const auto account = resolveAccount(saved_, operation_->accountId);
            finish(account && account->calendarSharing ? "backend-unavailable" : "pause-unconfirmed");
        }
    });
    if (storeReady_) {
        sharingReady_ = calendarSourceCount(saved_) == 0;
        if (!sharingReady_) {
            auto resumed = saved_;
            for (auto &binding : resumed.consumerBindings) for (auto &source : binding.sources)
                source.syncState = (calendarBindingAuthorized(resumed, source) ? "active:" : "paused:") + uuid();
            if (save(resumed)) {
                sharingReady_ = true;
                calendarBridge_->update(saved_);
            } else {
                // The cross-restart request tokens were not durably rotated.
                // Keep accounts readable after ordinary I/O failures, but never
                // seed the bridge with the stale persisted authorization tuple.
                sharingReady_ = false;
                calendarBridge_->deny();
            }
        }
    }
    workers_.setMaxThreadCount(1);
    vaultDeadline_.setSingleShot(true);
    vaultDeadline_.setInterval(60000);
    connect(&vaultDeadline_, &QTimer::timeout, this, [this] {
        if (operation_) operation_->timedOut = true;
        cancelVaultOperation(cancellation_);
    });
    connect(provider_, &NextcloudProvider::authorizationRequired, this, [this](const QUrl &url) {
        if (operation_ && !operation_->cancelled)
            emit authorizationRequested(operation_->owner, operation_->id, url.toString(QUrl::FullyEncoded));
    });
    connect(provider_, &NextcloudProvider::authenticated, this, &AccountsService::loginAuthenticated);
    connect(provider_, &NextcloudProvider::checked, this, &AccountsService::checked);
    connect(provider_, &NextcloudProvider::failed, this, &AccountsService::providerFailed);
    connect(google_, &GoogleProvider::authorizationRequired, this, [this](const QUrl &url) {
        if (operation_ && operation_->providerId == "google" && !operation_->cancelled)
            emit authorizationRequested(operation_->owner, operation_->id, url.toString(QUrl::FullyEncoded));
    });
    connect(google_, &GoogleProvider::authenticated, this,
        [this](const QString &identity, const QString &name, bool verified, const QStringList &scopes, const Credential &credential) {
            oauthAuthenticated("google", identity, name, verified, scopes, credential);
        });
    connect(google_, &GoogleProvider::failed, this, &AccountsService::providerFailed);
    connect(microsoft_, &MicrosoftProvider::authorizationRequired, this, [this](const QUrl &url) {
        if (operation_ && operation_->providerId == "microsoft" && !operation_->cancelled)
            emit authorizationRequested(operation_->owner, operation_->id, url.toString(QUrl::FullyEncoded));
    });
    connect(microsoft_, &MicrosoftProvider::authenticated, this,
        [this](const QString &identity, const QString &name, bool verified, const QStringList &scopes, const Credential &credential) {
            oauthAuthenticated("microsoft", identity, name, verified, scopes, credential);
        });
    connect(microsoft_, &MicrosoftProvider::failed, this, &AccountsService::providerFailed);
    connect(fastmail_, &FastmailProvider::authorizationRequired, this, [this](const QUrl &url) {
        if (operation_ && operation_->providerId == "fastmail" && !operation_->cancelled)
            emit authorizationRequested(operation_->owner, operation_->id, url.toString(QUrl::FullyEncoded));
    });
    connect(fastmail_, &FastmailProvider::authenticated, this,
        [this](const QString &identity, const QString &name, bool verified, const QStringList &scopes, const Credential &credential) {
            oauthAuthenticated("fastmail", identity, name, verified, scopes, credential);
        });
    connect(fastmail_, &FastmailProvider::failed, this, &AccountsService::providerFailed);
    connect(caldav_, &CalDavProvider::discovered, this, &AccountsService::calendarDiscovered);
    connect(caldav_, &CalDavProvider::failed, this, &AccountsService::providerFailed);
    connect(this, &AccountsService::authorizationRequested, this,
        [this](const QString &owner, const QString &id, const QString &url) {
            if (owner == "local") return;
            auto signal = QDBusMessage::createTargetedSignal(owner, objectPath, interface, "AuthorizationRequired");
            signal.setArguments({id, url});
            bus_.send(signal);
        });
    connect(this, &AccountsService::operationCompleted, this,
        [this](const QString &owner, const QString &id, const QString &code, const QString &accountId) {
            if (owner == "local") return;
            auto signal = QDBusMessage::createTargetedSignal(owner, objectPath, interface, "OperationFinished");
            signal.setArguments({id, code, accountId});
            bus_.send(signal);
        });
    bus_.connect("org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
        "NameOwnerChanged", this, SLOT(ownerChanged(QString,QString,QString)));
}

AccountsService::~AccountsService() {
    calendarBridge_.reset();
    provider_->cancel();
    google_->cancel();
    microsoft_->cancel();
    fastmail_->cancel();
    caldav_->cancel();
    cancelVaultOperation(cancellation_);
    workers_.waitForDone();
}

QString AccountsService::caller() const { return calledFromDBus() ? message().service() : QStringLiteral("local"); }
bool AccountsService::reject(const QString &name, const QString &text) {
    if (calledFromDBus()) sendErrorReply(interface + ".Error." + name, text);
    return false;
}
int AccountsService::indexOf(const QString &id) const {
    for (int i = 0; i < saved_.accounts.size(); ++i) if (saved_.accounts[i].id == id) return i;
    return -1;
}
bool AccountsService::save(const AccountSnapshot &candidate) {
    lastSaveMayHaveCommitted_ = false;
    if (!storeReady_) return false;
    const auto result = store_.save(candidate);
    if (result == StoreStatus::DurabilityUnknown) {
        // Rename succeeded, but directory synchronization did not. Preserve all
        // possibly active credentials and stop mutations until a fresh load.
        saved_ = candidate;
        lastSaveMayHaveCommitted_ = true;
        storeReady_ = false;
        sharingReady_ = false;
        if (calendarBridge_) calendarBridge_->deny();
        return false;
    }
    if (result != StoreStatus::Ready) return false;
    saved_ = candidate;
    // A failed startup rotation remains fail closed for this process. An
    // unrelated later save must not revive the bridge with stale tokens.
    if (calendarBridge_ && sharingReady_) calendarBridge_->update(saved_);
    return true;
}

QString AccountsService::GetSnapshot() const {
    QJsonArray rows;
    for (const auto &storedAccount : saved_.accounts) {
        const auto resolved = resolveAccount(saved_, storedAccount.id);
        if (!resolved) continue; // A valid normalized snapshot always resolves.
        const auto &account = *resolved;
        // A new account is not published as saved before its vault write commits.
        if (operation_ && operation_->kind == "add" && operation_->staged &&
            !operation_->committed && account.id == operation_->accountId) continue;
        QString state = status_.value(account.id, "saved");
        if (account.removalPending) state = "removal-pending";
        else if (account.renewalPending) state = "reconnect-required";
        else for (const auto &cleanup : saved_.cleanupRecords)
            if (cleanup.credential.accountId == account.id) { state = "cleanup-required"; break; }
        if (!storeReady_) state = "storage-error";
        QJsonValue calendar = QJsonValue::Null;
        if (account.calendar) {
            QJsonArray calendars;
            for (const auto &collection : account.calendar->calendars)
                calendars.append(QJsonObject{{"url", collection.url}, {"displayName", collection.displayName}});
            calendar = QJsonObject{{"server", account.calendar->server}, {"principal", account.calendar->principalUrl},
                {"home", account.calendar->calendarHomeUrl}, {"calendars", calendars},
                {"lastChecked", account.calendar->lastCheckedUtc.toUTC().toString(Qt::ISODateWithMs)}};
        }
        rows.append(QJsonObject{{"id", account.id}, {"provider", account.providerId},
            {"server", account.server}, {"identity", account.identity}, {"displayName", account.displayName},
            {"emailVerified", account.emailVerified},
            {"status", state}, {"lastChecked", account.lastCheckedUtc.isValid()
                ? account.lastCheckedUtc.toUTC().toString(Qt::ISODateWithMs) : QString()},
            {"busy", operation_ && operation_->accountId == account.id},
            {"removalPending", account.removalPending}, {"calendar", calendar},
            {"calendarStatus", account.calendar ? calendarStatus_.value(account.id, "saved") : "not-connected"},
            {"calendarOnly", calendarAccount(account)}});
        QString sharingStatus = account.calendarSharing ? "starting" : "off";
        QString sharingError;
        bool anySource = false;
        int sharingPriority = -1;
        for (const auto &source : calendarSources(saved_)) {
            if (source.accountId != account.id) continue;
            anySource = true;
            const auto state = sourceReceipts_.value(source.sourceUid) == source.syncState
                ? sourceStatus_.value(source.sourceUid) : source.syncState.startsWith("active:") ? "starting" : "pausing";
            const auto error = sourceReceipts_.value(source.sourceUid) == source.syncState
                ? sourceErrors_.value(source.sourceUid) : QString();
            const int priority = !error.isEmpty() ? 4 : state == "starting" || state == "pausing" ? 3 : state == "active" ? 2 : 1;
            if (priority > sharingPriority) {
                sharingStatus = state;
                sharingError = error;
                sharingPriority = priority;
            }
        }
        if (!anySource) sharingStatus = "off";
        if (account.calendarSharing && (!storeReady_ || !sharingReady_)) {
            sharingStatus = "unavailable";
            sharingError = "storage-error";
        }
        auto row = rows.takeAt(rows.size() - 1).toObject();
        row.insert("calendarSharing", QJsonObject{{"enabled", account.calendarSharing}, {"status", sharingStatus}, {"errorCode", sharingError}});
        row.insert("services", serviceStates(account,
            calendarStatus_.value(account.id, account.calendar ? "saved" : "not-connected"),
            sharingStatus, sharingError, storeReady_, true, sharingReady_));
        rows.append(row);
    }
    QJsonArray sources;
    for (const auto &source : calendarSources(saved_)) {
        const bool current = sourceReceipts_.value(source.sourceUid) == source.syncState;
        const bool bridgeReady = storeReady_ && sharingReady_;
        sources.append(QJsonObject{{"sourceUid", source.sourceUid}, {"accountId", source.accountId},
            {"accountName", source.accountName}, {"displayName", source.displayName}, {"provider", source.providerId},
            {"url", source.url}, {"loginName", source.loginName}, {"syncState", source.syncState}, {"retained", source.retained},
            {"status", !bridgeReady ? (source.syncState.startsWith("active:") ? "backend-unavailable" : "pause-unconfirmed")
                                     : current ? sourceStatus_.value(source.sourceUid)
                                               : source.syncState.startsWith("active:") ? "starting" : "pausing"},
            {"errorCode", !bridgeReady ? QStringLiteral("storage-error")
                                        : current ? sourceErrors_.value(source.sourceUid) : QString()}});
    }
    return QString::fromUtf8(QJsonDocument(QJsonObject{{"version", 1}, {"serviceModelVersion", 1},
        {"storeState", storeReady_ ? "ready" : "unavailable"},
        {"errorCode", storeReady_ ? "" : "store-unavailable"},
        {"accounts", rows}, {"busy", bool(operation_)}, {"googleAvailable", google_->configured()},
        {"microsoftAvailable", microsoft_->configured()}, {"fastmailAvailable", fastmail_->configured()},
        {"caldavAvailable", true}, {"calendarSharingAvailable", storeReady_ && sharingReady_},
        {"calendarSources", sources}}).toJson(QJsonDocument::Compact));
}
void AccountsService::publish() { emit SnapshotChanged(GetSnapshot()); }

bool AccountsService::admit(const QString &id, const QString &kind, const QString &accountId) {
    if (!validAccountId(id)) return reject("InvalidRequest", "A valid request identifier is required.");
    if (!storeReady_) return reject("Unavailable", "The local account records could not be read safely.");
    if (operation_ || queuedRemoval_) return reject("Busy", "An account operation is already running.");
    operation_ = std::make_unique<Operation>();
    operation_->generation = ++generation_;
    operation_->id = id;
    operation_->owner = caller();
    operation_->kind = kind;
    operation_->accountId = accountId;
    publish();
    return true;
}

QString AccountsService::vaultError(VaultStatus status) {
    switch (status) {
    case VaultStatus::Ready: return {};
    case VaultStatus::Locked: return "vault-locked";
    case VaultStatus::Unavailable: return "vault-unavailable";
    case VaultStatus::Cancelled: return "cancelled";
    case VaultStatus::NotFound: return "credentials-missing";
    default: return "vault-error";
    }
}

void AccountsService::vaultWork(std::function<VaultResult(CredentialVault &, GCancellable *)> work,
                               std::function<void(VaultResult)> completed) {
    Q_ASSERT(!vaultBusy_ && operation_);
    vaultBusy_ = true;
    cancellation_ = makeVaultCancellation();
    const auto cancellation = cancellation_;
    const auto vault = vault_;
    vaultDeadline_.start();
    workers_.start(QRunnable::create([this, vault, cancellation, work = std::move(work), completed = std::move(completed)]() mutable {
        auto value = work(*vault, cancellation.get());
        QMetaObject::invokeMethod(this, [this, completed = std::move(completed), value = std::move(value)]() mutable {
            vaultDeadline_.stop();
            vaultBusy_ = false;
            cancellation_.reset();
            if (operation_) completed(std::move(value));
        }, Qt::QueuedConnection);
    }));
}

bool AccountsService::BeginNextcloud(const QString &id, const QString &server, const QString &reconnect) {
    const auto canonical = NextcloudProvider::canonicalServer(server);
    if (canonical.isEmpty()) return reject("InvalidRequest", "Use the account's HTTPS server address.");
    return beginSignIn(id, "nextcloud", canonical, reconnect);
}

bool AccountsService::BeginGoogle(const QString &id, const QString &reconnect) {
    if (!google_->configured()) return reject("ProviderUnavailable", "Google sign-in is not configured in this build.");
    const int index = indexOf(reconnect);
    const auto account = index >= 0 ? resolveAccount(saved_, reconnect) : std::optional<ResolvedAccount>{};
    if (account && account->providerId == "google" && account->clientId != google_->clientId())
        return reject("ProviderUnavailable", "The saved Google client registration is unavailable in this build.");
    return beginSignIn(id, "google", "https://accounts.google.com", reconnect);
}

bool AccountsService::BeginMicrosoft(const QString &id, const QString &reconnect) {
    if (!microsoft_->configured()) return reject("ProviderUnavailable", "Microsoft sign-in is not configured in this build.");
    const int index = indexOf(reconnect);
    const auto account = index >= 0 ? resolveAccount(saved_, reconnect) : std::optional<ResolvedAccount>{};
    if (account && account->providerId == "microsoft" && account->clientId != microsoft_->clientId())
        return reject("ProviderUnavailable", "The saved Microsoft client registration is unavailable in this build.");
    // A newly verified ID token supplies the tenant issuer. Reconnect retains
    // the original tenant binding; the common authority is not an identity.
    return beginSignIn(id, "microsoft", account ? account->server : QString(), reconnect);
}

bool AccountsService::BeginFastmail(const QString &id, const QString &reconnect) {
    if (!fastmail_->configured()) return reject("ProviderUnavailable", "Fastmail sign-in is not configured in this build.");
    const int index = indexOf(reconnect);
    const auto account = index >= 0 ? resolveAccount(saved_, reconnect) : std::optional<ResolvedAccount>{};
    if (account && account->providerId == "fastmail" && account->clientId != fastmail_->clientId())
        return reject("ProviderUnavailable", "The saved Fastmail client registration is unavailable in this build.");
    return beginSignIn(id, "fastmail", "https://api.fastmail.com", reconnect);
}

bool AccountsService::BeginCalDav(const QString &id, const QString &preset, const QString &server,
        const QString &loginName, const QString &appPassword, const QString &reconnect) {
    if ((!calendarAccount(preset) && preset != "fastmail") || !calendarInput(loginName, appPassword))
        return reject("InvalidRequest", "Choose a calendar provider and enter its dedicated app credentials.");
    const auto canonical = CalDavProvider::canonicalServer(preset, server);
    if (canonical.isEmpty()) return reject("InvalidRequest", "Use the calendar provider's HTTPS address.");
    const int index = indexOf(reconnect);
    const auto account = index >= 0 ? resolveAccount(saved_, reconnect) : std::optional<ResolvedAccount>{};
    if (!reconnect.isEmpty() && (!account || !calendarAccount(*account)
        || account->providerId != preset || account->server != canonical || account->removalPending))
        return reject("InvalidRequest", "Choose the original calendar account to reconnect.");
    if (reconnect.isEmpty() && saved_.accounts.size() >= 32)
        return reject("InvalidRequest", "The account limit has been reached.");
    if (!admit(id, reconnect.isEmpty() ? "add" : "reconnect", reconnect)) return false;
    operation_->providerId = preset;
    operation_->server = canonical;
    operation_->calendarCredential.providerId = "caldav";
    operation_->calendarCredential.loginName = loginName;
    operation_->calendarCredential.password = appPassword.toUtf8();
    operation_->calendarCredential.issuer = canonical;
    const auto generation = operation_->generation;
    QTimer::singleShot(0, this, [this, generation] {
        if (!operation_ || operation_->generation != generation) return;
        vaultWork([](CredentialVault &vault, GCancellable *cancel) { return result(vault.ensureReady(true, cancel)); },
            [this](VaultResult value) {
                if (operation_->cancelled || operation_->timedOut) {
                    finish(operation_->timedOut ? "timed-out" : "cancelled"); return;
                }
                const auto error = vaultError(value.status);
                if (!error.isEmpty()) { finish(error); return; }
                caldav_->start(operation_->providerId, operation_->server, operation_->calendarCredential.loginName,
                    QString::fromUtf8(operation_->calendarCredential.password));
            });
    });
    return true;
}

bool AccountsService::ConnectCalendars(const QString &id, const QString &accountId,
        const QString &loginName, const QString &appPassword) {
    return calendarOperation(id, accountId, loginName, appPassword, false);
}

bool AccountsService::CheckCalendars(const QString &id, const QString &accountId) {
    return calendarOperation(id, accountId, {}, {}, true);
}

bool AccountsService::rebuildCalendarBindings(AccountSnapshot &snapshot, const QString &accountId, const QString &loginName) {
    const auto account = resolveAccount(snapshot, accountId);
    auto *binding = findCalendarBinding(snapshot, accountId);
    if (!binding) return true;

    QList<CalendarSourceBinding> currentSources;
    QList<CalendarSourceBinding> detachedSources;
    for (auto source : std::as_const(binding->sources)) {
        bool discovered = false;
        if (account && account->calendar && !account->removalPending)
            for (const auto &calendar : account->calendar->calendars) if (calendar.url == source.url) {
                discovered = true;
                if (loginName.isEmpty() || source.loginName == loginName)
                    source.displayName = calendar.displayName;
            }
        if (discovered && !loginName.isEmpty() && source.loginName != loginName) {
            // The EDS source UID owns its cache. Never retarget it to a
            // different DAV identity: park the exact old source under an
            // unprivileged orphan owner and create a fresh live source below.
            source.retained = true;
            source.syncState = "paused:" + uuid();
            detachedSources.append(std::move(source));
            continue;
        }
        // Metadata-only account renewal has no independently checked DAV
        // login. It must not reactivate a cache parked by a prior login change.
        source.retained = !discovered || (source.retained && loginName.isEmpty());
        if (discovered) {
            source.accountName = account->displayName;
            source.credentialGeneration = account->calendar->credentialGeneration;
            source.principalUrl = account->calendar->principalUrl;
        }
        source.syncState = (discovered && !source.retained && binding->enabled ? "active:" : "paused:") + uuid();
        currentSources.append(std::move(source));
    }

    qsizetype freshSourceCount = 0;
    if (account && binding->enabled && account->calendar && !loginName.isEmpty()) {
        for (const auto &calendar : account->calendar->calendars) {
            bool exists = false;
            for (const auto &source : std::as_const(currentSources))
                if (source.accountId == accountId && source.url == calendar.url) { exists = true; break; }
            if (!exists) ++freshSourceCount;
        }
    }
    if (calendarSourceCount(snapshot) + freshSourceCount > 256
        || (!detachedSources.isEmpty() && snapshot.consumerBindings.size() >= 288)) return false;

    binding->sources = std::move(currentSources);
    if (account && binding->enabled && account->calendar && !loginName.isEmpty()) {
        for (const auto &calendar : account->calendar->calendars) {
            bool exists = false;
            for (const auto &source : std::as_const(binding->sources))
                if (source.accountId == accountId && source.url == calendar.url) { exists = true; break; }
            if (!exists) binding->sources.append({uuid(), accountId, account->providerId, account->displayName,
                calendar.displayName, calendar.url, loginName, account->calendar->principalUrl,
                account->calendar->credentialGeneration, "active:" + uuid(), false, false});
        }
    }

    if (!detachedSources.isEmpty()) {
        const auto orphanAccountId = uuid();
        for (auto &source : detachedSources) source.accountId = orphanAccountId;
        snapshot.consumerBindings.append({uuid(), orphanAccountId, {}, QStringLiteral("eds-calendar"), false,
                                           std::move(detachedSources)});
    }
    return true;
}

bool AccountsService::SetCalendarSharing(const QString &id, const QString &accountId, bool enabled) {
    if (!storeReady_ || !sharingReady_)
        return reject("Unavailable", "Calendar sharing is unavailable until the account store is safely reloaded.");
    const int index = indexOf(accountId);
    const auto resolved = index >= 0 ? resolveAccount(saved_, accountId) : std::optional<ResolvedAccount>{};
    if (!resolved || resolved->removalPending || !resolved->calendar)
        return reject("InvalidRequest", "Choose a saved calendar connection.");
    if (enabled && resolved->calendar->calendars.isEmpty())
        return reject("InvalidRequest", "No calendars have been discovered for this account yet.");
    if (!admit(id, "calendar-sharing", accountId)) return false;
    const auto account = *resolved;
    const auto generation = operation_->generation;
    QTimer::singleShot(0, this, [this, generation, account, enabled] {
        if (!operation_ || operation_->generation != generation) return;
        auto persist = [this, account, enabled](const QString &login) {
            auto candidate = saved_;
            auto *binding = findCalendarBinding(candidate, account.id);
            if (!binding) { finish("storage-error"); return; }
            binding->enabled = enabled;
            if (!rebuildCalendarBindings(candidate, account.id, login)) { finish("calendar-source-limit"); return; }
            operation_->committed = true;
            operation_->sharingWait = true;
            if (!save(candidate)) { finish("storage-error"); return; }
            sharingDeadline_.start();
            publish();
            finishCalendarSharing();
        };
        if (!enabled) { persist({}); return; }
        vaultWork([reference = CredentialReference{account.id, account.calendar->credentialGeneration}]
                  (CredentialVault &vault, GCancellable *cancel) { return vault.read(reference, true, cancel); },
            [this, account, persist = std::move(persist)](VaultResult value) {
                const auto error = vaultError(value.status);
                if (operation_->cancelled || operation_->timedOut) { finish(operation_->timedOut ? "timed-out" : "cancelled"); return; }
                if (!error.isEmpty()) { finish(error); return; }
                if (value.credential.providerId != "caldav" || value.credential.issuer != account.calendar->server
                    || !calendarInput(value.credential.loginName, QString::fromUtf8(value.credential.password))) {
                    value.credential.password.fill('\0'); finish("invalid-credentials"); return;
                }
                const auto login = value.credential.loginName;
                value.credential.password.fill('\0');
                persist(login);
            });
    });
    return true;
}

bool AccountsService::RequestCalendarAuthentication(const QString &sourceUid) {
    if (!storeReady_ || !sharingReady_ || !validAccountId(sourceUid)) return false;
    for (const auto &source : calendarSources(saved_)) {
        if (source.sourceUid != sourceUid || !calendarBindingAuthorized(saved_, source)) continue;
        calendarBridge_->requestAuthentication(sourceUid);
        return true;
    }
    return false;
}

void AccountsService::calendarSourceChanged(const QString &uid, const QString &token, const QString &status,
                                           const QString &error, bool published) {
    if (!sharingReady_) return;
    bool found = false;
    auto candidate = saved_;
    bool persist = false;
    for (auto &binding : candidate.consumerBindings) for (auto &source : binding.sources) {
        if (source.sourceUid != uid || source.syncState != token) continue;
        found = true;
        if (published && !source.published) { source.published = true; persist = true; }
    }
    if (!found) return;
    sourceStatus_[uid] = status; sourceErrors_[uid] = error; sourceReceipts_[uid] = token;
    if (persist && !save(candidate)) {
        sourceStatus_[uid] = "binding-changed"; sourceErrors_[uid] = "binding-changed";
        calendarBridge_->deny();
    }
    publish();
    finishCalendarSharing();
}

void AccountsService::finishCalendarSharing() {
    if (!operation_ || !operation_->sharingWait) return;
    QString error;
    bool pending = false;
    bool activeSource = false;
    for (const auto &source : calendarSources(saved_)) {
        if (source.accountId != operation_->accountId) continue;
        activeSource = activeSource || source.syncState.startsWith("active:");
        if (sourceReceipts_.value(source.sourceUid) != source.syncState) { pending = true; continue; }
        const auto status = sourceStatus_.value(source.sourceUid);
        if (source.syncState.startsWith("paused:") && status != "paused") error = "pause-unconfirmed";
        else if (source.syncState.startsWith("active:") && status != "active")
            error = sourceErrors_.value(source.sourceUid, "offline");
    }
    if (pending) return;
    const auto account = resolveAccount(saved_, operation_->accountId);
    if (operation_->kind == "calendar-sharing" && account && account->calendarSharing && !activeSource)
        error = "backend-unavailable";
    sharingDeadline_.stop();
    operation_->sharingWait = false;
    if (operation_->kind == "remove" && error.isEmpty()) removeCredentials();
    else finish(error);
}

bool AccountsService::calendarOperation(const QString &id, const QString &accountId,
        const QString &loginName, const QString &appPassword, bool checkOnly) {
    const int index = indexOf(accountId);
    const auto resolved = index >= 0 ? resolveAccount(saved_, accountId) : std::optional<ResolvedAccount>{};
    if (!resolved || resolved->removalPending || !calendarProvider(resolved->providerId))
        return reject("InvalidRequest", "Choose an account with a supported calendar connection.");
    const auto account = *resolved;
    if (checkOnly && !account.calendar)
        return reject("InvalidRequest", "Connect this account's calendars first.");
    if (!checkOnly && calendarAccount(account))
        return reject("InvalidRequest", "Reconnect this calendar account to replace its credentials.");
    const bool needsCredential = !checkOnly && account.providerId == "fastmail";
    if (needsCredential ? !calendarInput(loginName, appPassword) : !loginName.isEmpty() || !appPassword.isEmpty())
        return reject("InvalidRequest", "Use the calendar provider's dedicated app credentials.");
    if (!admit(id, checkOnly ? "check-calendars" : "connect-calendars", accountId)) return false;
    operation_->providerId = account.providerId;
    operation_->server = checkOnly ? account.calendar->server
        : CalDavProvider::canonicalServer(account.providerId, account.providerId == "nextcloud" ? account.server : QString());
    if (needsCredential) {
        operation_->calendarCredential.providerId = "caldav";
        operation_->calendarCredential.loginName = loginName;
        operation_->calendarCredential.password = appPassword.toUtf8();
        operation_->calendarCredential.issuer = operation_->server;
    }
    const auto generation = operation_->generation;
    QTimer::singleShot(0, this, [this, generation, account, checkOnly, needsCredential] {
        if (!operation_ || operation_->generation != generation) return;
        cleanReferences(account.id, true, [this, account, checkOnly, needsCredential](QString error) {
            if (operation_->cancelled || operation_->timedOut) { finish(operation_->timedOut ? "timed-out" : "cancelled"); return; }
            if (!error.isEmpty()) { finish(error); return; }
            const CredentialReference reference{account.id, checkOnly
                ? account.calendar->credentialGeneration : account.credentialGeneration};
            vaultWork([reference, needsCredential](CredentialVault &vault, GCancellable *cancel) {
                return needsCredential ? result(vault.ensureReady(true, cancel)) : vault.read(reference, true, cancel);
            }, [this, account, needsCredential](VaultResult value) {
                if (operation_->cancelled || operation_->timedOut) { finish(operation_->timedOut ? "timed-out" : "cancelled"); return; }
                const auto error = vaultError(value.status);
                if (!error.isEmpty()) {
                    if (value.status != VaultStatus::Cancelled) {
                        const auto state = value.status == VaultStatus::NotFound || value.status == VaultStatus::Invalid
                            ? "reconnect-required" : value.status == VaultStatus::Locked ? "vault-locked" : "storage-error";
                        calendarStatus_[account.id] = state;
                        if (calendarAccount(account)) status_[account.id] = state;
                    }
                    finish(error); return;
                }
                beginCalendarDiscovery(account, needsCredential ? operation_->calendarCredential : value.credential);
                value.credential.password.fill('\0');
            });
        });
    });
    return true;
}

void AccountsService::beginCalendarDiscovery(const ResolvedAccount &account, const Credential &credential) {
    if (!operation_) return;
    const bool nextcloudCredential = operation_->kind == "connect-calendars" && account.providerId == "nextcloud"
        && credential.providerId == "nextcloud";
    if ((!nextcloudCredential && (credential.providerId != "caldav" || credential.issuer != operation_->server))
        || !calendarInput(credential.loginName, QString::fromUtf8(credential.password))) {
        providerFailed("invalid-credentials"); return;
    }
    operation_->calendarCredential = credential;
    operation_->calendarCredential.providerId = "caldav";
    operation_->calendarCredential.issuer = operation_->server;
    caldav_->start(account.providerId, operation_->server, credential.loginName, QString::fromUtf8(credential.password));
}

void AccountsService::calendarDiscovered(const CalDavDiscovery &discovery) {
    if (!operation_ || operation_->cancelled || operation_->calendarCredential.providerId != "caldav") return;
    const int index = indexOf(operation_->accountId);
    const bool calendarOnly = operation_->kind == "connect-calendars" || operation_->kind == "check-calendars";
    if (discovery.server != operation_->server || !validCalDavDiscovery(operation_->providerId, discovery)
        || (operation_->kind != "add" && index < 0)) {
        providerFailed("invalid-response"); return;
    }
    const auto existing = index >= 0 ? resolveAccount(saved_, operation_->accountId) : std::optional<ResolvedAccount>{};
    if (existing && ((calendarAccount(*existing) && existing->identity != discovery.principalUrl)
        || (existing->calendar && existing->calendar->principalUrl != discovery.principalUrl))) {
        providerFailed("identity-mismatch"); return;
    }
    if (!calendarOnly) for (const auto &stored : saved_.accounts) {
        const auto account = resolveAccount(saved_, stored.id);
        if (account && account->providerId == operation_->providerId && account->server == discovery.server
            && account->identity == discovery.principalUrl && account->id != operation_->accountId) {
            operation_->accountId = account->id;
            finish("duplicate-account"); return;
        }
    }
    for (const auto &stored : saved_.accounts) {
        const auto account = resolveAccount(saved_, stored.id);
        if (account && account->id != operation_->accountId && account->calendar
            && account->calendar->server == discovery.server && account->calendar->principalUrl == discovery.principalUrl) {
            operation_->accountId = account->id;
            finish("duplicate-account"); return;
        }
    }
    ResolvedAccount candidate = existing.value_or(ResolvedAccount{});
    if (!calendarOnly) {
        candidate.id = index >= 0 ? operation_->accountId : uuid();
        candidate.providerId = operation_->providerId;
        candidate.server = discovery.server;
        candidate.identity = discovery.principalUrl;
        candidate.displayName = operation_->calendarCredential.loginName.left(256);
        if (!candidate.displayName.isEmpty() && candidate.displayName.back().isHighSurrogate()) candidate.displayName.chop(1);
    }
    CalendarConnection connection;
    connection.server = discovery.server;
    connection.principalUrl = discovery.principalUrl;
    connection.calendarHomeUrl = discovery.calendarHomeUrl;
    connection.calendars = discovery.calendars;
    connection.lastCheckedUtc = QDateTime::currentDateTimeUtc();
    connection.credentialGeneration = candidate.calendar ? candidate.calendar->credentialGeneration : QString();
    candidate.calendar = connection;
    if (operation_->kind == "check-calendars") {
        auto checked = saved_;
        auto *storedConnection = findCalendarConnection(checked, candidate.id);
        auto *storedAccount = findAccount(checked, candidate.id);
        if (!storedConnection || !storedAccount) { finish("storage-error"); return; }
        storedConnection->server = connection.server;
        storedConnection->principalUrl = connection.principalUrl;
        storedConnection->calendarHomeUrl = connection.calendarHomeUrl;
        storedConnection->calendars = connection.calendars;
        storedConnection->lastCheckedUtc = connection.lastCheckedUtc;
        if (calendarAccount(candidate)) storedAccount->lastCheckedUtc = connection.lastCheckedUtc;
        if (!rebuildCalendarBindings(checked, candidate.id, operation_->calendarCredential.loginName)) {
            finish("calendar-source-limit");
            return;
        }
        const bool stored = save(checked);
        calendarStatus_[candidate.id] = stored ? "connected" : "storage-error";
        if (calendarAccount(candidate)) status_[candidate.id] = stored ? "connected" : "storage-error";
        finish(stored ? QString() : QString("storage-error"));
        return;
    }
    retainCredential(candidate, operation_->calendarCredential);
}

bool AccountsService::beginSignIn(const QString &id, const QString &providerId, const QString &canonical,
                                const QString &reconnect) {
    const int index = indexOf(reconnect);
    const auto account = index >= 0 ? resolveAccount(saved_, reconnect) : std::optional<ResolvedAccount>{};
    if (!reconnect.isEmpty() && (!account || account->providerId != providerId ||
        account->server != canonical || account->removalPending ||
        (providerId == "google" && account->clientId != google_->clientId()) ||
        (providerId == "microsoft" && account->clientId != microsoft_->clientId()) ||
        (providerId == "fastmail" && account->clientId != fastmail_->clientId())))
        return reject("InvalidRequest", "Use the account's HTTPS server address.");
    if (reconnect.isEmpty() && saved_.accounts.size() >= 32)
        return reject("InvalidRequest", "The account limit has been reached.");
    if (!admit(id, reconnect.isEmpty() ? "add" : "reconnect", reconnect)) return false;
    operation_->server = canonical;
    operation_->providerId = providerId;
    const auto generation = operation_->generation;
    QTimer::singleShot(0, this, [this, generation] {
        if (!operation_ || operation_->generation != generation) return;
        vaultWork([](CredentialVault &vault, GCancellable *cancel) { return result(vault.ensureReady(true, cancel)); },
            [this](VaultResult value) {
                if (operation_->cancelled) { finish("cancelled"); return; }
                if (operation_->timedOut) { finish("timed-out"); return; }
                const auto error = vaultError(value.status);
                if (!error.isEmpty()) { finish(error); return; }
                if (operation_->providerId == "google") google_->begin();
                else if (operation_->providerId == "microsoft") microsoft_->begin();
                else if (operation_->providerId == "fastmail") fastmail_->begin();
                else provider_->begin(operation_->server);
            });
    });
    return true;
}

void AccountsService::finish(const QString &code) {
    if (!operation_) return;
    sharingDeadline_.stop();
    const auto finished = std::move(operation_);
    publish();
    emit operationCompleted(finished->owner, finished->id, code, finished->accountId);
    if (queuedRemoval_) {
        operation_ = std::move(queuedRemoval_);
        publish();
        startRemoval();
    }
}

void AccountsService::loginAuthenticated(const QString &server, const QString &loginName,
        const QString &password, const QString &identity, const QString &displayName) {
    if (!operation_ || operation_->providerId != "nextcloud" || operation_->cancelled
        || (operation_->kind != "add" && operation_->kind != "reconnect")) return;
    if (server != operation_->server || identity.isEmpty()) { finish("identity-mismatch"); return; }
    int index = indexOf(operation_->accountId);
    const auto existing = index >= 0 ? resolveAccount(saved_, operation_->accountId) : std::optional<ResolvedAccount>{};
    if (operation_->kind == "reconnect" && (!existing || existing->identity != identity)) {
        finish("identity-mismatch"); return;
    }
    for (const auto &stored : saved_.accounts) {
        const auto account = resolveAccount(saved_, stored.id);
        if (account && account->providerId == "nextcloud" && account->server == server
            && account->identity == identity && account->id != operation_->accountId) {
            operation_->accountId = account->id;
            finish("duplicate-account"); return;
        }
    }
    ResolvedAccount candidate = existing.value_or(ResolvedAccount{});
    candidate.id = index >= 0 ? operation_->accountId : uuid();
    candidate.providerId = QStringLiteral("nextcloud");
    candidate.server = server;
    candidate.identity = identity;
    candidate.displayName = displayName;
    retainCredential(candidate, Credential{loginName, password.toUtf8()});
}

void AccountsService::oauthAuthenticated(const QString &providerId, const QString &identity, const QString &displayName,
        bool emailVerified, const QStringList &scopes, const Credential &credential) {
    if (!operation_ || operation_->cancelled || operation_->providerId != providerId
        || (operation_->kind != "add" && operation_->kind != "reconnect" && operation_->kind != "check")) return;
    const int index = indexOf(operation_->accountId);
    const bool google = providerId == "google";
    const bool fastmail = providerId == "fastmail";
    const auto clientId = google ? google_->clientId() : fastmail ? fastmail_->clientId() : microsoft_->clientId();
    const auto issuer = google ? QStringLiteral("https://accounts.google.com") : credential.issuer;
    const auto existing = index >= 0 ? resolveAccount(saved_, operation_->accountId) : std::optional<ResolvedAccount>{};
    if (credential.providerId != providerId || serializeCredential(credential).isEmpty()
        || !(google ? validGoogleScopes(scopes) : fastmail ? validFastmailScopes(scopes) : validMicrosoftScopes(scopes))
        || (fastmail && !validFastmailIdentity(identity))
        || (!google && emailVerified)) {
        providerFailed("invalid-response"); return;
    }
    if (operation_->kind != "add" && (!existing || existing->identity != identity
        || existing->clientId != clientId || existing->server != issuer)) {
        providerFailed("identity-mismatch"); return;
    }
    for (const auto &stored : saved_.accounts) {
        const auto account = resolveAccount(saved_, stored.id);
        if (account && account->providerId == providerId && account->clientId == clientId && account->server == issuer
            && account->identity == identity && account->id != operation_->accountId) {
            operation_->accountId = account->id;
            finish("duplicate-account"); return;
        }
    }
    ResolvedAccount candidate = existing.value_or(ResolvedAccount{});
    candidate.id = index >= 0 ? operation_->accountId : uuid();
    candidate.providerId = providerId;
    candidate.server = issuer;
    candidate.identity = identity;
    candidate.displayName = displayName;
    candidate.clientId = clientId;
    candidate.grantedScopes = scopes;
    candidate.emailVerified = emailVerified;
    candidate.renewalPending = false;
    retainCredential(candidate, credential);
}

void AccountsService::retainCredential(ResolvedAccount candidate, const Credential &credential) {
    const int index = indexOf(operation_->accountId);
    const bool attachingCalendar = operation_->kind == "connect-calendars";
    const bool calendarOnly = calendarAccount(candidate);
    const bool calendarCredentialFlow = attachingCalendar || calendarOnly;
    const auto generation = uuid();
    auto committed = saved_;
    AccountRecord *storedAccount = index >= 0 ? findAccount(committed, operation_->accountId) : nullptr;
    if (!storedAccount) {
        candidate.id = candidate.id.isEmpty() ? uuid() : candidate.id;
        AccountRecord account;
        account.id = candidate.id;
        account.providerId = candidate.providerId;
        account.server = candidate.server;
        account.identity = candidate.identity;
        account.displayName = candidate.displayName;
        account.primaryGrantId = uuid();
        account.lastCheckedUtc = QDateTime::currentDateTimeUtc();
        account.emailVerified = candidate.emailVerified;
        committed.accounts.append(account);
        storedAccount = &committed.accounts.last();
        committed.grants.append({account.primaryGrantId, account.id,
            authTypeFor(account.providerId, calendarOnly), {account.id, generation},
            candidate.clientId, candidate.grantedScopes, candidate.renewalPending});
    } else if (!attachingCalendar) {
        storedAccount->providerId = candidate.providerId;
        storedAccount->server = candidate.server;
        storedAccount->identity = candidate.identity;
        storedAccount->displayName = candidate.displayName;
        storedAccount->lastCheckedUtc = QDateTime::currentDateTimeUtc();
        storedAccount->removalPending = false;
        storedAccount->emailVerified = candidate.emailVerified;
    }

    QString targetGrantId = storedAccount->primaryGrantId;
    ServiceConnection *calendarConnection = findCalendarConnection(committed, storedAccount->id);
    if (attachingCalendar) {
        if (calendarConnection && calendarConnection->grantIds.size() == 1
            && calendarConnection->grantIds.constFirst() != storedAccount->primaryGrantId)
            targetGrantId = calendarConnection->grantIds.constFirst();
        else targetGrantId = uuid();
    }
    auto *targetGrant = findGrant(committed, targetGrantId);
    if (!targetGrant) {
        committed.grants.append({targetGrantId, storedAccount->id, QStringLiteral("caldav-password"),
            {storedAccount->id, generation}, {}, {}, false});
        targetGrant = &committed.grants.last();
    }
    operation_->replacedGeneration = targetGrant->credential.generation;
    targetGrant->accountId = storedAccount->id;
    targetGrant->authType = authTypeFor(candidate.providerId, calendarCredentialFlow);
    targetGrant->credential = {storedAccount->id, generation};
    targetGrant->clientId = calendarCredentialFlow ? QString{} : candidate.clientId;
    targetGrant->grantedScopes = calendarCredentialFlow ? QStringList{} : candidate.grantedScopes;
    targetGrant->renewalPending = calendarCredentialFlow ? false : candidate.renewalPending;

    if (calendarCredentialFlow && candidate.calendar) {
        if (!calendarConnection) {
            committed.serviceConnections.append({uuid(), storedAccount->id, QStringLiteral("calendar"),
                QStringLiteral("caldav"), {targetGrantId}});
            calendarConnection = &committed.serviceConnections.last();
        }
        calendarConnection->grantIds = {targetGrantId};
        calendarConnection->server = candidate.calendar->server;
        calendarConnection->principalUrl = candidate.calendar->principalUrl;
        calendarConnection->calendarHomeUrl = candidate.calendar->calendarHomeUrl;
        calendarConnection->calendars = candidate.calendar->calendars;
        calendarConnection->lastCheckedUtc = candidate.calendar->lastCheckedUtc;
        auto *binding = findCalendarBinding(committed, storedAccount->id);
        if (!binding) {
            committed.consumerBindings.append({uuid(), storedAccount->id, calendarConnection->id,
                QStringLiteral("eds-calendar"), candidate.calendarSharing, {}});
        } else {
            binding->serviceConnectionId = calendarConnection->id;
        }
    }

    operation_->accountId = storedAccount->id;
    const auto resolvedCandidate = resolveAccount(committed, storedAccount->id);
    if (!resolvedCandidate) { finish("storage-error"); return; }
    operation_->candidate = *resolvedCandidate;
    operation_->candidateSnapshot = committed;
    const CredentialReference reference{storedAccount->id, generation};
    operation_->stagedReference = reference;
    auto staged = saved_;
    if (index < 0) {
        staged = committed;
        auto *incomplete = findAccount(staged, storedAccount->id);
        if (!incomplete) { finish("storage-error"); return; }
        incomplete->removalPending = true;
    } else staged.cleanupRecords.append({QStringLiteral("vault-credential"), reference});
    if (!save(staged)) { finish("storage-error"); return; }
    operation_->staged = true;
    publish();
    vaultWork([reference, credential](CredentialVault &vault, GCancellable *cancel) {
        return result(vault.write(reference, credential, true, cancel));
    }, [this, reference](VaultResult value) {
        const QString failure = operation_->cancelled ? "cancelled" : operation_->timedOut ? "timed-out" : vaultError(value.status);
        if (!failure.isEmpty()) { abandonCandidate(failure); return; }
        auto committed = operation_->candidateSnapshot;
        if (!operation_->replacedGeneration.isEmpty() && operation_->replacedGeneration != reference.generation) {
            const CredentialReference old{reference.accountId, operation_->replacedGeneration};
            bool stillLive = false;
            for (const auto &grant : committed.grants) if (grant.credential == old) { stillLive = true; break; }
            if (!stillLive) committed.cleanupRecords.append({QStringLiteral("vault-credential"), old});
        }
        committed.cleanupRecords.removeIf([&](const CleanupRecord &cleanup) { return cleanup.credential == reference; });
        if (operation_->candidate.calendar
            && !rebuildCalendarBindings(committed, operation_->candidate.id,
                operation_->calendarCredential.providerId == "caldav" ? operation_->calendarCredential.loginName : QString())) {
            abandonCandidate("calendar-source-limit");
            return;
        }
        if (!save(committed)) {
            if (lastSaveMayHaveCommitted_) {
                operation_->committed = true;
                finish("storage-error");
            } else abandonCandidate("storage-error");
            return;
        }
        operation_->committed = true;
        if (operation_->kind != "connect-calendars") status_[operation_->accountId] = "connected";
        if (operation_->calendarCredential.providerId == "caldav") calendarStatus_[operation_->accountId] = "connected";
        publish();
        cleanReferences(operation_->accountId, false, [this](QString code) { finish(code.isEmpty() ? QString() : QString("cleanup-required")); });
    });
}

void AccountsService::abandonCandidate(const QString &code) {
    const auto reference = operation_->stagedReference;
    vaultWork([reference](CredentialVault &vault, GCancellable *cancel) {
        return result(vault.remove(reference, false, cancel));
    }, [this, reference, code](VaultResult value) {
        if (value.status != VaultStatus::Ready && value.status != VaultStatus::NotFound) { finish("cleanup-required"); return; }
        auto candidate = saved_;
        candidate.cleanupRecords.removeIf([&](const CleanupRecord &cleanup) { return cleanup.credential == reference; });
        if (operation_->kind == "add" && !queuedRemoval_) {
            eraseAccountGraph(candidate, operation_->accountId);
        }
        finish(save(candidate) ? code : QString("storage-error"));
    });
}

void AccountsService::cleanReferences(const QString &id, bool allowPrompt, std::function<void(QString)> completed) {
    QList<CredentialReference> references;
    for (const auto &cleanup : saved_.cleanupRecords)
        if (cleanup.credential.accountId == id) references.append(cleanup.credential);
    if (references.isEmpty()) { completed({}); return; }
    vaultWork([references, allowPrompt](CredentialVault &vault, GCancellable *cancel) {
        for (const auto &reference : references) {
            const auto status = vault.remove(reference, allowPrompt, cancel);
            if (status != VaultStatus::Ready && status != VaultStatus::NotFound) return result(status);
        }
        return result(VaultStatus::Ready);
    }, [this, references, completed = std::move(completed)](VaultResult value) {
        if (value.status != VaultStatus::Ready) { completed(vaultError(value.status)); return; }
        auto candidate = saved_;
        for (const auto &reference : references)
            candidate.cleanupRecords.removeIf([&](const CleanupRecord &cleanup) { return cleanup.credential == reference; });
        completed(save(candidate) ? QString() : QString("storage-error"));
    });
}

bool AccountsService::CheckAccount(const QString &id, const QString &accountId) {
    const int index = indexOf(accountId);
    const auto resolved = index >= 0 ? resolveAccount(saved_, accountId) : std::optional<ResolvedAccount>{};
    if (!resolved || resolved->removalPending)
        return reject("InvalidRequest", "Choose a saved account that is not being removed.");
    if (calendarAccount(*resolved)) return CheckCalendars(id, accountId);
    if (resolved->providerId == "google" && (!google_->configured() || resolved->clientId != google_->clientId()))
        return reject("ProviderUnavailable", "The saved Google client registration is unavailable in this build.");
    if (resolved->providerId == "microsoft" && (!microsoft_->configured() || resolved->clientId != microsoft_->clientId()))
        return reject("ProviderUnavailable", "The saved Microsoft client registration is unavailable in this build.");
    if (resolved->providerId == "fastmail" && (!fastmail_->configured() || resolved->clientId != fastmail_->clientId()))
        return reject("ProviderUnavailable", "The saved Fastmail client registration is unavailable in this build.");
    if (resolved->renewalPending)
        return reject("ReconnectRequired", "Fastmail renewal was interrupted. Reconnect before checking this account.");
    if (!admit(id, "check", accountId)) return false;
    operation_->providerId = resolved->providerId;
    operation_->server = resolved->server;
    const auto generation = operation_->generation;
    QTimer::singleShot(0, this, [this, generation] {
        if (!operation_ || operation_->generation != generation) return;
        cleanReferences(operation_->accountId, true, [this](QString error) {
            if (operation_->cancelled || operation_->timedOut) { finish(operation_->timedOut ? "timed-out" : "cancelled"); return; }
            if (!error.isEmpty()) { finish(error); return; }
            const auto account = resolveAccount(saved_, operation_->accountId);
            if (!account) { finish("storage-error"); return; }
            const CredentialReference reference{account->id, account->credentialGeneration};
            vaultWork([reference](CredentialVault &vault, GCancellable *cancel) { return vault.read(reference, true, cancel); },
                [this, account = *account](VaultResult value) {
                    if (operation_->cancelled || operation_->timedOut) { finish(operation_->timedOut ? "timed-out" : "cancelled"); return; }
                    const auto error = vaultError(value.status);
                    if (!error.isEmpty()) {
                        if (value.status == VaultStatus::NotFound || value.status == VaultStatus::Invalid)
                            status_[account.id] = "reconnect-required";
                        else if (value.status == VaultStatus::Locked) status_[account.id] = "vault-locked";
                        else if (value.status != VaultStatus::Cancelled) status_[account.id] = "storage-error";
                        finish(error); return;
                    }
                    if (value.credential.providerId != account.providerId) { providerFailed("credentials-rejected"); return; }
                    if (account.providerId == "google") google_->check(account, value.credential);
                    else if (account.providerId == "microsoft") microsoft_->check(account, value.credential);
                    else if (account.providerId == "fastmail") {
                        // Refresh is destructive at this provider: replay of a
                        // consumed token revokes the grant. Persist uncertainty
                        // before transport can send, including across restart.
                        auto pending = saved_;
                        const auto *storedAccount = findAccount(pending, account.id);
                        auto *grant = storedAccount ? findGrant(pending, storedAccount->primaryGrantId) : nullptr;
                        if (!grant) { finish("storage-error"); return; }
                        grant->renewalPending = true;
                        if (!save(pending)) { finish("storage-error"); return; }
                        publish();
                        const auto pendingAccount = resolveAccount(pending, account.id);
                        if (!pendingAccount) { finish("storage-error"); return; }
                        fastmail_->check(*pendingAccount, value.credential);
                    }
                    else provider_->check(account.server, value.credential.loginName, QString::fromUtf8(value.credential.password));
                    value.credential.password.fill('\0');
                });
        });
    });
    return true;
}

void AccountsService::checked(const QString &identity, const QString &displayName) {
    if (!operation_ || operation_->providerId != "nextcloud" || operation_->kind != "check" || operation_->cancelled) return;
    const int index = indexOf(operation_->accountId);
    if (index < 0 || saved_.accounts[index].identity != identity) {
        status_[operation_->accountId] = "reconnect-required";
        finish("identity-mismatch"); return;
    }
    auto candidate = saved_;
    candidate.accounts[index].displayName = displayName;
    candidate.accounts[index].lastCheckedUtc = QDateTime::currentDateTimeUtc();
    const bool stored = save(candidate);
    status_[operation_->accountId] = stored ? "connected" : "storage-error";
    finish(stored ? QString() : QString("storage-error"));
}
void AccountsService::providerFailed(const QString &code) {
    if (!operation_) return;
    if (operation_->kind == "check-calendars" || operation_->kind == "connect-calendars"
        || (operation_->kind == "reconnect" && operation_->calendarCredential.providerId == "caldav")) {
        const bool reconnect = code == "credentials-rejected" || code == "identity-mismatch" || code == "invalid-credentials";
        if (!operation_->accountId.isEmpty()) {
            calendarStatus_[operation_->accountId] = reconnect ? "reconnect-required" : "offline";
            const int index = indexOf(operation_->accountId);
            const auto account = index >= 0 ? resolveAccount(saved_, operation_->accountId) : std::optional<ResolvedAccount>{};
            if (account && calendarAccount(*account))
                status_[operation_->accountId] = reconnect ? "reconnect-required" : "offline";
        }
        finish(code);
        return;
    }
    const int index = indexOf(operation_->accountId);
    const auto account = index >= 0 ? resolveAccount(saved_, operation_->accountId) : std::optional<ResolvedAccount>{};
    if (operation_->kind == "check" && account && account->renewalPending) {
        status_[operation_->accountId] = "reconnect-required";
        finish("fastmail-renewal-uncertain");
        return;
    }
    if (!operation_->accountId.isEmpty() && operation_->kind == "check")
        status_[operation_->accountId] = code == "credentials-rejected" || code == "identity-mismatch"
            || code == "invalid-credentials"
            || code == "microsoft-interaction-required" || code == "microsoft-policy-blocked"
            ? "reconnect-required" : "offline";
    finish(code);
}

bool AccountsService::RemoveAccount(const QString &id, const QString &accountId) {
    if (!validAccountId(id) || !validAccountId(accountId) || indexOf(accountId) < 0)
        return reject("InvalidRequest", "Choose a saved account.");
    if (!storeReady_) return reject("Unavailable", "The local account records are unavailable.");
    if (queuedRemoval_ || (operation_ && (operation_->accountId != accountId || operation_->kind == "remove")))
        return reject("Busy", "An account operation is already running.");
    auto candidate = saved_;
    candidate.accounts[indexOf(accountId)].removalPending = true;
    if (auto *binding = findCalendarBinding(candidate, accountId)) binding->enabled = false;
    rebuildCalendarBindings(candidate, accountId);
    if (!save(candidate)) {
        publish();
        return reject("Unavailable", "The local removal request could not be saved.");
    }
    auto removal = std::make_unique<Operation>();
    removal->generation = ++generation_;
    removal->id = id; removal->owner = caller(); removal->kind = "remove";
    removal->accountId = accountId; removal->committed = true;
    if (operation_) {
        queuedRemoval_ = std::move(removal);
        operation_->cancelled = true;
        provider_->cancel();
        google_->cancel();
        microsoft_->cancel();
        fastmail_->cancel();
        caldav_->cancel();
        publish();
        if (vaultBusy_) cancelVaultOperation(cancellation_);
        else finish("cancelled");
    } else {
        operation_ = std::move(removal);
        publish();
        startRemoval();
    }
    return true;
}

void AccountsService::startRemoval() {
    operation_->sharingWait = true;
    sharingDeadline_.start();
    finishCalendarSharing();
}

void AccountsService::removeCredentials() {
    const auto generation = operation_->generation;
    const auto accountId = operation_->accountId;
    publish();
    QTimer::singleShot(0, this, [this, generation, accountId] {
        if (!operation_ || operation_->generation != generation) return;
        vaultWork([accountId](CredentialVault &vault, GCancellable *cancel) { return result(vault.removeAccount(accountId, true, cancel)); },
            [this, accountId](VaultResult value) {
                if (value.status != VaultStatus::Ready && value.status != VaultStatus::NotFound) { finish(vaultError(value.status)); return; }
                auto candidate = saved_;
                detachAccountGraph(candidate, accountId);
                const bool removed = save(candidate);
                if (removed) { status_.remove(accountId); calendarStatus_.remove(accountId); }
                finish(removed ? QString() : QString("storage-error"));
            });
    });
}

void AccountsService::cancelOperation() {
    if (!operation_ || operation_->committed) return;
    operation_->cancelled = true;
    provider_->cancel();
    google_->cancel();
    microsoft_->cancel();
    fastmail_->cancel();
    caldav_->cancel();
    if (vaultBusy_) cancelVaultOperation(cancellation_);
    else finish("cancelled");
}
bool AccountsService::Cancel(const QString &id) {
    if (!operation_ || operation_->id != id || operation_->owner != caller() || operation_->committed) return false;
    cancelOperation();
    return true;
}
void AccountsService::ownerChanged(const QString &name, const QString &, const QString &newOwner) {
    if (operation_ && name == operation_->owner && newOwner.isEmpty()) cancelOperation();
}
} // namespace HyprShelld
