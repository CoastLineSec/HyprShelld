// Opt-in actual-backend qualification. The launcher must supply a private bus,
// temporary XDG directories and the loopback-only synthetic CalDAV peer.
#include <libecal/libecal.h>
#include <libedataserver/libedataserver.h>
#include "accountsd/accounts_service.h"
#include "accountsd/caldav_provider.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QDBusMessage>
#include <QDBusVirtualObject>
#include <QFile>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QUuid>
#include <QUrl>
#include <QtTest>
#include <atomic>

using namespace HyprShelld;
using namespace HyprShelld::Accounts;
namespace {
QString uuid() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
template<typename T> using Object = std::unique_ptr<T, decltype(&g_object_unref)>;
template<typename T> Object<T> owned(T *value) { return {value, g_object_unref}; }
class HeldReply final : public QNetworkReply {
public:
    HeldReply(const QNetworkRequest &request, QObject *parent) : QNetworkReply(parent) {
        setRequest(request); setUrl(request.url()); open(QIODevice::ReadOnly);
    }
    void abort() override { setError(OperationCanceledError, "cancelled"); setFinished(true); emit finished(); }
    qint64 readData(char *, qint64) override { return -1; }
};
class NoDiscoveryNetwork final : public QNetworkAccessManager {
    QNetworkReply *createRequest(Operation, const QNetworkRequest &request, QIODevice *) override {
        return new HeldReply(request, this);
    }
};
class AuthenticationEndpoint final : public QDBusVirtualObject {
public:
    std::function<bool(const QString &)> request;
    int calls = 0;
    QString introspect(const QString &) const override {
        return "<interface name=\"org.hyprshelld.Accounts1\"><method name=\"RequestCalendarAuthentication\">"
               "<arg type=\"s\" direction=\"in\"/><arg type=\"b\" direction=\"out\"/></method></interface>";
    }
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &bus) override {
        if (message.interface() != "org.hyprshelld.Accounts1" || message.member() != "RequestCalendarAuthentication"
            || message.signature() != "s") return false;
        ++calls;
        bus.send(message.createReply(QVariant(request(message.arguments()[0].toString()))));
        return true;
    }
};
class FakeVault final : public CredentialVault {
public:
    Credential credential;
    CredentialReference reference;
    std::atomic<bool> locked{true}, removed{false}, rejectPassword{false};
    std::atomic<int> backgroundReads{0};
    VaultStatus ensureReady(bool, GCancellable *) override { return VaultStatus::Ready; }
    VaultResult read(const CredentialReference &ref, bool prompt, GCancellable *) override {
        if (!prompt) ++backgroundReads;
        if (!prompt && locked) return {VaultStatus::Locked, {}};
        if (removed || ref != reference) return {VaultStatus::NotFound, {}};
        auto value = credential;
        if (rejectPassword) value.password = "deliberately-rejected-synthetic-password";
        return {VaultStatus::Ready, value};
    }
    VaultStatus write(const CredentialReference &, const Credential &, bool, GCancellable *) override { return VaultStatus::Failed; }
    VaultStatus remove(const CredentialReference &, bool, GCancellable *) override { removed = true; return VaultStatus::Ready; }
    VaultStatus removeAccount(const QString &, bool, GCancellable *) override { removed = true; return VaultStatus::Ready; }
};
}

class AccountsCalendarTest final : public QObject {
    Q_OBJECT
    QTemporaryDir directory_;
    std::shared_ptr<FakeVault> vault_ = std::make_shared<FakeVault>();
    NoDiscoveryNetwork discoveryNetwork_;
    CalDavProvider discovery_{&discoveryNetwork_, CalDavProvider::Options{}};
    std::unique_ptr<AccountsService> service_;
    Object<ESourceRegistry> registry_ = owned<ESourceRegistry>(nullptr);
    Object<ECalClient> client_ = owned<ECalClient>(nullptr);
    QString uid_, accountId_, grantId_, connectionId_, bindingId_, path_, calendarUrl_;
    AccountSnapshot originalSnapshot_;
    AuthenticationEndpoint endpoint_;
    bool isolated_ = false;
    QJsonObject snapshot() const { return QJsonDocument::fromJson(service_->GetSnapshot().toUtf8()).object(); }
    QJsonObject source() const {
        const auto sources = snapshot()["calendarSources"].toArray();
        return sources.isEmpty() ? QJsonObject() : sources[0].toObject();
    }
    QString status() const { return source()["status"].toString(); }
    ESource *refSource() {
        while (g_main_context_pending(nullptr)) g_main_context_iteration(nullptr, false);
        return e_source_registry_ref_source(registry_.get(), uid_.toUtf8().constData());
    }
    bool hasSource() { auto value = owned(refSource()); return bool(value); }
    bool hasCachedEvent() {
        ICalComponent *component = nullptr;
        GError *error = nullptr;
        const bool found = e_cal_client_get_object_sync(client_.get(), "fixture-event", nullptr, &component, nullptr, &error);
        g_clear_error(&error); if (component) g_object_unref(component);
        return found;
    }
    void restart() {
        service_.reset();
        service_ = std::make_unique<AccountsService>(QDBusConnection("no-session"), path_, vault_,
            nullptr, nullptr, nullptr, nullptr, nullptr, &discovery_);
    }
private slots:
    void initTestCase() {
        if (qEnvironmentVariable("HSD_ACCOUNTS_CALENDAR_TEST") != "1")
            QSKIP("Requires the isolated Accounts/EDS synthetic test launcher.");
        isolated_ = true;
        calendarUrl_ = qEnvironmentVariable("HSD_CALDAV_TEST_URL");
        const QUrl url(calendarUrl_);
        QVERIFY(url.scheme() == "https" && url.host() == "127.0.0.1" && url.port() > 0);
        QVERIFY(!qEnvironmentVariableIsEmpty("DBUS_SESSION_BUS_ADDRESS"));
        QVERIFY(qEnvironmentVariable("XDG_DATA_HOME").startsWith("/tmp/"));
        QVERIFY(directory_.isValid());
        path_ = directory_.filePath("accounts.json");
        AccountRecord account;
        account.id = accountId_ = uuid(); account.providerId = "caldav";
        auto origin = url; origin.setPath({});
        account.server = origin.toString(); account.identity = account.server + "/principals/test/";
        account.displayName = "Synthetic calendar"; account.primaryGrantId = grantId_ = uuid();
        account.lastCheckedUtc = QDateTime::currentDateTimeUtc();
        AuthorizationGrant grant{grantId_, account.id, "caldav-password", {account.id, uuid()}, {}, {}, false};
        ServiceConnection connection;
        connection.id = connectionId_ = uuid();
        connection.accountId = account.id;
        connection.kind = "calendar";
        connection.adapter = "caldav";
        connection.grantIds = {grant.id};
        connection.lastCheckedUtc = account.lastCheckedUtc;
        connection.calendar = CalendarServiceDetails{account.server, account.identity,
            account.server + "/calendars/test/", {{calendarUrl_, "Personal"}}};
        ConsumerBinding binding{bindingId_ = uuid(), account.id, connection.id, "eds-calendar", false, {}};
        originalSnapshot_ = {{account}, {grant}, {connection}, {binding}, {}};
        QCOMPARE(AccountStore(path_).save(originalSnapshot_), StoreStatus::Ready);
        vault_->reference = grant.credential;
        vault_->credential.providerId = "caldav"; vault_->credential.issuer = account.server;
        vault_->credential.loginName = "calendar-test"; vault_->credential.password = "synthetic-calendar-password";
        GError *error = nullptr;
        registry_ = owned(e_source_registry_new_sync(nullptr, &error));
        QVERIFY2(registry_, error ? error->message : "registry unavailable"); g_clear_error(&error);
        restart();
        endpoint_.request = [this](const QString &uid) { return service_ && service_->RequestCalendarAuthentication(uid); };
        QVERIFY(QDBusConnection::sessionBus().registerVirtualObject("/org/hyprshelld/Accounts1", &endpoint_));
        QVERIFY(QDBusConnection::sessionBus().registerService("org.hyprshelld.Accounts1"));
    }
    void actualPublicationAuthenticationPauseRestartAndRemoval() {
        if (qEnvironmentVariable("HSD_ACCOUNTS_CALENDAR_STOCK_TEST") == "1") QSKIP("Stock-backend negative mode.");
        QCOMPARE(snapshot()["accounts"].toArray()[0].toObject()["calendarSharing"].toObject()["enabled"].toBool(), false);
        QVERIFY(snapshot()["calendarSources"].toArray().isEmpty());
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->SetCalendarSharing(uuid(), accountId_, true));
        QTRY_COMPARE_WITH_TIMEOUT(snapshot()["calendarSources"].toArray().size(), 1, 5000);
        uid_ = source()["sourceUid"].toString(); QVERIFY(validAccountId(uid_));
        QTRY_COMPARE_WITH_TIMEOUT(status(), QString("vault-locked"), 15000);
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed[0][2].toString(), QString("vault-locked"));
        QVERIFY(vault_->backgroundReads > 0);
        QTRY_VERIFY(hasSource());
        {
            const auto stored = AccountStore(path_).load().snapshot;
            const auto *binding = findCalendarBinding(stored, accountId_);
            const auto *connection = findCalendarConnection(stored, accountId_);
            QVERIFY(binding); QVERIFY(connection);
            QCOMPARE(binding->id, bindingId_);
            QCOMPARE(binding->serviceConnectionId, connectionId_);
            QCOMPARE(connection->id, connectionId_);
            QCOMPARE(connection->grantIds, QStringList{grantId_});
            QCOMPARE(binding->sources.size(), 1);
            QVERIFY(binding->sources[0].published);
        }
        // Trust only this synthetic test source. Product code never changes TLS trust.
        auto native = owned(refSource());
        auto *dav = E_SOURCE_WEBDAV(e_source_get_extension(native.get(), E_SOURCE_EXTENSION_WEBDAV_BACKEND));
        GError *error = nullptr;
        auto certificate = owned(g_tls_certificate_new_from_file(qEnvironmentVariable("HSD_CALDAV_TEST_CERT").toUtf8().constData(), &error));
        QVERIFY2(certificate, error ? error->message : "missing fixture certificate"); g_clear_error(&error);
        e_source_webdav_update_ssl_trust(dav, "127.0.0.1", certificate.get(), E_TRUST_PROMPT_RESPONSE_ACCEPT);
        QVERIFY(e_source_write_sync(native.get(), nullptr, &error)); g_clear_error(&error);
        vault_->locked = false;
        QVERIFY(service_->RequestCalendarAuthentication(uid_));
        QTRY_COMPARE_WITH_TIMEOUT(status(), QString("active"), 15000);
        client_ = owned(E_CAL_CLIENT(e_cal_client_connect_sync(native.get(), E_CAL_CLIENT_SOURCE_TYPE_EVENTS,
            static_cast<guint32>(-1), nullptr, &error)));
        QVERIFY2(client_, error ? error->message : "client unavailable"); g_clear_error(&error);
        QTRY_VERIFY_WITH_TIMEOUT(hasCachedEvent(), 15000);
        // EDS cancels pending provider lookups on each new challenge. Exercise
        // delegation separately once initial authentication has completed.
        const int lookupCalls = endpoint_.calls;
        const int readsBeforeLookup = vault_->backgroundReads;
        QVERIFY(e_source_invoke_credentials_required_sync(native.get(), E_SOURCE_CREDENTIALS_REASON_REQUIRED,
            nullptr, static_cast<GTlsCertificateFlags>(0), nullptr, nullptr, &error));
        g_clear_error(&error);
        QTRY_VERIFY_WITH_TIMEOUT(endpoint_.calls > lookupCalls, 15000);
        QTRY_VERIFY_WITH_TIMEOUT(vault_->backgroundReads > readsBeforeLookup, 15000);
        QTRY_COMPARE_WITH_TIMEOUT(status(), QString("active"), 15000);
        // Rechecking account/discovery metadata keeps the exact source/cache
        // mapping and explicit sharing grant rather than replacing either.
        for (bool accountCheck : {false, true}) {
            completed.clear();
            QVERIFY(accountCheck ? service_->CheckAccount(uuid(), accountId_) : service_->CheckCalendars(uuid(), accountId_));
            QTRY_VERIFY(discovery_.busy()); discovery_.cancel();
            const auto stored = AccountStore(path_).load().snapshot;
            const auto account = resolveAccount(stored, accountId_);
            QVERIFY(account); QVERIFY(account->calendar);
            const auto calendar = account->calendar.value();
            emit discovery_.discovered({calendar.server, calendar.principalUrl, calendar.calendarHomeUrl, calendar.calendars});
            QTRY_COMPARE(completed.size(), 1); QCOMPARE(completed[0][2].toString(), QString());
            QTRY_COMPARE_WITH_TIMEOUT(status(), QString("active"), 15000);
            QCOMPARE(source()["sourceUid"].toString(), uid_);
            const auto checked = AccountStore(path_).load().snapshot;
            const auto *binding = findCalendarBinding(checked, accountId_);
            const auto *connection = findCalendarConnection(checked, accountId_);
            QVERIFY(binding); QVERIFY(binding->enabled); QVERIFY(connection);
            QCOMPARE(binding->id, bindingId_);
            QCOMPARE(binding->serviceConnectionId, connectionId_);
            QCOMPARE(connection->grantIds, QStringList{grantId_});
        }
        const auto factoryControl = qEnvironmentVariable("HSD_CALENDAR_FACTORY_RESTART_DIR");
        QVERIFY(factoryControl.startsWith("/tmp/"));
        const auto beforeFactoryRestart = source()["syncState"].toString();
        {
            QFile stop(factoryControl + "/stop"); QVERIFY(stop.open(QIODevice::WriteOnly | QIODevice::NewOnly));
        }
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(factoryControl + "/stopped"), 15000);
        QTRY_COMPARE_WITH_TIMEOUT(status(), QString("backend-unavailable"), 15000);
        const int readsWhileFactoryDown = vault_->backgroundReads;
        QVERIFY(service_->RequestCalendarAuthentication(uid_));
        QTest::qWait(150);
        QCOMPARE(vault_->backgroundReads.load(), readsWhileFactoryDown);
        QCOMPARE(status(), QString("backend-unavailable"));
        {
            QFile start(factoryControl + "/start"); QVERIFY(start.open(QIODevice::WriteOnly | QIODevice::NewOnly));
        }
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(factoryControl + "/started"), 15000);
        QVERIFY(service_->RequestCalendarAuthentication(uid_));
        QTRY_COMPARE_WITH_TIMEOUT(status(), QString("active"), 15000);
        QCOMPARE(source()["sourceUid"].toString(), uid_);
        QCOMPARE(source()["syncState"].toString(), beforeFactoryRestart);
        native = owned(refSource());
        client_ = owned(E_CAL_CLIENT(e_cal_client_connect_sync(native.get(), E_CAL_CLIENT_SOURCE_TYPE_EVENTS,
            static_cast<guint32>(-1), nullptr, &error)));
        QVERIFY2(client_, error ? error->message : "restarted client unavailable"); g_clear_error(&error);
        // "active" is first reported when EDS accepts the handoff. Let the
        // restarted backend finish connecting and drain queued challenges.
        QTRY_COMPARE_WITH_TIMEOUT(e_source_get_connection_status(native.get()), E_SOURCE_CONNECTION_STATUS_CONNECTED, 15000);
        QTest::qWait(220);
        QCOMPARE(status(), QString("active"));
        QVERIFY(hasCachedEvent());
        QVERIFY(!service_->GetSnapshot().contains("synthetic-calendar-password"));
        QVERIFY(!service_->GetSnapshot().contains(vault_->reference.generation));
        const auto firstActive = source()["syncState"].toString();
        completed.clear(); const auto pauseRequest = uuid();
        QVERIFY(service_->SetCalendarSharing(pauseRequest, accountId_, false));
        QTRY_VERIFY(!snapshot()["accounts"].toArray()[0].toObject()["calendarSharing"].toObject()["enabled"].toBool());
        QVERIFY(!service_->Cancel(pauseRequest));
        QTRY_COMPARE_WITH_TIMEOUT(status(), QString("paused"), 15000);
        QTRY_COMPARE(completed.size(), 1); QCOMPARE(completed[0][2].toString(), QString());
        QVERIFY(!service_->RequestCalendarAuthentication(uid_));
        QVERIFY(source()["syncState"].toString() != firstActive);
        QCOMPARE(source()["sourceUid"].toString(), uid_); QVERIFY(hasCachedEvent());
        const int reads = vault_->backgroundReads;
        const auto paused = source()["syncState"].toString();
        restart();
        QTRY_COMPARE_WITH_TIMEOUT(status(), QString("paused"), 15000);
        QVERIFY(source()["syncState"].toString() != paused);
        QCOMPARE(vault_->backgroundReads.load(), reads); QVERIFY(hasCachedEvent());
        QSignalSpy resumed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->SetCalendarSharing(uuid(), accountId_, true));
        QTRY_COMPARE_WITH_TIMEOUT(status(), QString("active"), 15000);
        QTRY_COMPARE(resumed.size(), 1); QCOMPARE(resumed[0][2].toString(), QString());
        QCOMPARE(source()["sourceUid"].toString(), uid_);
        vault_->rejectPassword = true;
        resumed.clear();
        QVERIFY(service_->SetCalendarSharing(uuid(), accountId_, true));
        QTRY_COMPARE(resumed.size(), 1);
        // CalDAV's already-connected fast path accepts a new credential before
        // its next network operation. A refresh exercises the actual rejection.
        QVERIFY(e_client_refresh_sync(E_CLIENT(client_.get()), nullptr, &error)); g_clear_error(&error);
        QTRY_COMPARE_WITH_TIMEOUT(status(), QString("reconnect-required"), 15000);
        const int rejectedReads = vault_->backgroundReads;
        QVERIFY(service_->RequestCalendarAuthentication(uid_));
        QTest::qWait(150);
        QCOMPARE(vault_->backgroundReads.load(), rejectedReads);
        vault_->rejectPassword = false;
        resumed.clear();
        QVERIFY(service_->SetCalendarSharing(uuid(), accountId_, true));
        QTRY_COMPARE_WITH_TIMEOUT(status(), QString("active"), 15000);
        QTRY_COMPARE(resumed.size(), 1); QCOMPARE(resumed[0][2].toString(), QString());
        // A second failed network refresh must also leave the serial queue
        // available for an explicit pause, without granting another credential.
        vault_->rejectPassword = true;
        resumed.clear();
        QVERIFY(service_->SetCalendarSharing(uuid(), accountId_, true));
        QTRY_COMPARE(resumed.size(), 1);
        QVERIFY(e_client_refresh_sync(E_CLIENT(client_.get()), nullptr, &error)); g_clear_error(&error);
        QTRY_COMPARE_WITH_TIMEOUT(status(), QString("reconnect-required"), 15000);
        const int readsBeforeFailurePause = vault_->backgroundReads;
        resumed.clear();
        QVERIFY(service_->SetCalendarSharing(uuid(), accountId_, false));
        QTRY_COMPARE_WITH_TIMEOUT(status(), QString("paused"), 15000);
        QTRY_COMPARE(resumed.size(), 1); QCOMPARE(resumed[0][2].toString(), QString());
        QCOMPARE(vault_->backgroundReads.load(), readsBeforeFailurePause);
        QVERIFY(hasCachedEvent());
        vault_->rejectPassword = false;
        resumed.clear();
        QVERIFY(service_->SetCalendarSharing(uuid(), accountId_, true));
        QTRY_COMPARE_WITH_TIMEOUT(status(), QString("active"), 15000);
        QTRY_COMPARE(resumed.size(), 1); QCOMPARE(resumed[0][2].toString(), QString());
        const auto beforeRestart = source()["syncState"].toString();
        restart();
        QTRY_COMPARE_WITH_TIMEOUT(status(), QString("active"), 15000);
        QVERIFY(source()["syncState"].toString() != beforeRestart);
        // An independently altered native source is not silently retargeted or
        // granted another credential. Restore it only as a test fixture action.
        native = owned(refSource());
        dav = E_SOURCE_WEBDAV(e_source_get_extension(native.get(), E_SOURCE_EXTENSION_WEBDAV_BACKEND));
        auto *changedUri = g_uri_parse((calendarUrl_ + "different/").toUtf8().constData(), G_URI_FLAGS_ENCODED, &error);
        QVERIFY(changedUri); e_source_webdav_set_uri(dav, changedUri); g_uri_unref(changedUri);
        QVERIFY(e_source_write_sync(native.get(), nullptr, &error)); g_clear_error(&error);
        const int readsBeforeDrift = vault_->backgroundReads;
        QVERIFY(service_->RequestCalendarAuthentication(uid_));
        QTRY_COMPARE_WITH_TIMEOUT(status(), QString("binding-changed"), 15000);
        QCOMPARE(vault_->backgroundReads.load(), readsBeforeDrift);
        auto *originalUri = g_uri_parse(calendarUrl_.toUtf8().constData(), G_URI_FLAGS_ENCODED, &error);
        QVERIFY(originalUri); e_source_webdav_set_uri(dav, originalUri); g_uri_unref(originalUri);
        QVERIFY(e_source_write_sync(native.get(), nullptr, &error)); g_clear_error(&error);
        QSignalSpy recovered(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->SetCalendarSharing(uuid(), accountId_, true));
        QTRY_COMPARE_WITH_TIMEOUT(status(), QString("active"), 15000);
        QTRY_COMPARE(recovered.size(), 1); QCOMPARE(recovered[0][2].toString(), QString());
        QSignalSpy removed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->RemoveAccount(uuid(), accountId_));
        QTRY_COMPARE_WITH_TIMEOUT(removed.size(), 1, 15000);
        QCOMPARE(removed[0][2].toString(), QString());
        QVERIFY(snapshot()["accounts"].toArray().isEmpty()); QVERIFY(vault_->removed);
        QCOMPARE(source()["sourceUid"].toString(), uid_);
        QVERIFY(source()["retained"].toBool()); QCOMPARE(status(), QString("paused"));
        QVERIFY(hasSource()); QVERIFY(hasCachedEvent());
        QVERIFY(!service_->RequestCalendarAuthentication(uid_));
        {
            const auto stored = AccountStore(path_).load().snapshot;
            QCOMPARE(stored.accounts.size(), 0);
            QCOMPARE(stored.grants.size(), 0);
            QCOMPARE(stored.serviceConnections.size(), 0);
            const auto *binding = findCalendarBinding(stored, accountId_);
            QVERIFY(binding);
            QCOMPARE(binding->id, bindingId_);
            QVERIFY(binding->serviceConnectionId.isEmpty());
            QVERIFY(!binding->enabled);
            QCOMPARE(binding->sources.size(), 1);
            QCOMPARE(binding->sources[0].sourceUid, uid_);
            QCOMPARE(binding->sources[0].accountId, accountId_);
            QCOMPARE(binding->sources[0].providerId, QString("caldav"));
            QCOMPARE(binding->sources[0].url, calendarUrl_);
            QVERIFY(originalSnapshot_.serviceConnections[0].calendar);
            QCOMPARE(binding->sources[0].principalUrl,
                     originalSnapshot_.serviceConnections[0].calendar->principalUrl);
            QCOMPARE(binding->sources[0].credentialGeneration, vault_->reference.generation);
            QVERIFY(binding->sources[0].retained);
            QVERIFY(binding->sources[0].syncState.startsWith("paused:"));
        }
        restart(); QTRY_COMPARE_WITH_TIMEOUT(status(), QString("paused"), 15000);
        QVERIFY(source()["retained"].toBool()); QVERIFY(hasCachedEvent());
        const auto restarted = AccountStore(path_).load().snapshot;
        const auto *retained = findCalendarBinding(restarted, accountId_);
        QVERIFY(retained); QCOMPARE(retained->id, bindingId_);
        QCOMPARE(retained->sources[0].sourceUid, uid_);
        QCOMPARE(retained->sources[0].url, calendarUrl_);
        QCOMPARE(retained->sources[0].credentialGeneration, vault_->reference.generation);
        QVERIFY(retained->sources[0].retained);
        QVERIFY(retained->sources[0].syncState.startsWith("paused:"));
    }
    void missingPublishedSourceIsNotRecreatedAndForeignSourceIsUntouched() {
        if (qEnvironmentVariable("HSD_ACCOUNTS_CALENDAR_STOCK_TEST") == "1") QSKIP("Stock-backend negative mode.");
        service_.reset();
        auto saved = AccountStore(path_).load().snapshot;
        auto *binding = findCalendarBinding(saved, accountId_);
        QVERIFY(binding); QCOMPARE(binding->sources.size(), 1);
        const auto originalUid = uid_;
        uid_ = uuid(); binding->sources[0].sourceUid = uid_;
        QCOMPARE(AccountStore(path_).save(saved), StoreStatus::Ready);
        const int reads = vault_->backgroundReads;
        restart();
        QTRY_COMPARE_WITH_TIMEOUT(status(), QString("binding-changed"), 15000);
        QVERIFY(!hasSource()); QCOMPARE(vault_->backgroundReads.load(), reads);
        service_.reset();
        uid_ = originalUid;
        binding = findCalendarBinding(saved, accountId_);
        QVERIFY(binding); binding->sources[0].sourceUid = uid_;
        QCOMPARE(AccountStore(path_).save(saved), StoreStatus::Ready);
        auto native = owned(refSource()); QVERIFY(native);
        auto *auth = E_SOURCE_AUTHENTICATION(e_source_get_extension(native.get(), E_SOURCE_EXTENSION_AUTHENTICATION));
        e_source_authentication_set_method(auth, "None");
        GError *error = nullptr;
        QVERIFY(e_source_write_sync(native.get(), nullptr, &error)); g_clear_error(&error);
        gchar *before = e_source_to_string(native.get(), nullptr);
        const QByteArray serialized(before); g_free(before);
        restart();
        QTRY_COMPARE_WITH_TIMEOUT(status(), QString("binding-changed"), 15000);
        native = owned(refSource());
        gchar *after = e_source_to_string(native.get(), nullptr);
        QCOMPARE(QByteArray(after), serialized); g_free(after);
        QCOMPARE(vault_->backgroundReads.load(), reads);
    }
    void pauseFailureDoesNotRemoveTheAccountOrCredential() {
        if (qEnvironmentVariable("HSD_ACCOUNTS_CALENDAR_STOCK_TEST") == "1") QSKIP("Stock-backend negative mode.");
        service_.reset();
        auto saved = AccountStore(path_).load().snapshot;
        auto *binding = findCalendarBinding(saved, accountId_);
        QVERIFY(binding); QCOMPARE(binding->sources.size(), 1);
        saved.accounts = originalSnapshot_.accounts;
        saved.grants = originalSnapshot_.grants;
        saved.serviceConnections = originalSnapshot_.serviceConnections;
        binding = findCalendarBinding(saved, accountId_);
        QVERIFY(binding);
        binding->serviceConnectionId = connectionId_;
        binding->enabled = true;
        binding->sources[0].retained = false;
        binding->sources[0].credentialGeneration = vault_->reference.generation;
        binding->sources[0].syncState = "active:" + uuid();
        QCOMPARE(AccountStore(path_).save(saved), StoreStatus::Ready);
        vault_->removed = false;
        restart();
        QTRY_COMPARE_WITH_TIMEOUT(status(), QString("binding-changed"), 15000);
        QSignalSpy removal(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->RemoveAccount(uuid(), accountId_));
        QTRY_COMPARE_WITH_TIMEOUT(removal.size(), 1, 15000);
        QCOMPARE(removal[0][2].toString(), QString("pause-unconfirmed"));
        const auto pending = AccountStore(path_).load().snapshot;
        QCOMPARE(pending.accounts.size(), 1);
        QVERIFY(pending.accounts[0].removalPending);
        const auto *pendingBinding = findCalendarBinding(pending, accountId_);
        QVERIFY(pendingBinding); QVERIFY(!pendingBinding->enabled);
        QCOMPARE(pendingBinding->id, bindingId_);
        QVERIFY(pendingBinding->sources[0].retained); QVERIFY(!vault_->removed);
        QVERIFY(!service_->RequestCalendarAuthentication(uid_)); QVERIFY(hasSource());
    }
    void stockBackendCannotReceiveCredentials() {
        if (qEnvironmentVariable("HSD_ACCOUNTS_CALENDAR_STOCK_TEST") != "1") QSKIP("Requires an explicitly unqualified backend.");
        vault_->locked = false;
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->SetCalendarSharing(uuid(), accountId_, true));
        QTRY_COMPARE_WITH_TIMEOUT(status(), QString("backend-unavailable"), 15000);
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed[0][2].toString(), QString("backend-unavailable"));
        QCOMPARE(vault_->backgroundReads.load(), 0);
        uid_ = source()["sourceUid"].toString();
        QTRY_VERIFY(hasSource());
        auto native = owned(refSource());
        GError *error = nullptr;
        // Inspect the instantiated stock backend independently of Open/auth.
        // GInitable is the same public construction interface used by libecal.
        auto stock = owned(E_CLIENT(g_initable_new(E_TYPE_CAL_CLIENT, nullptr, &error,
            "source", native.get(), "source-type", E_CAL_CLIENT_SOURCE_TYPE_EVENTS, nullptr)));
        QVERIFY2(stock, error ? error->message : "stock backend unavailable"); g_clear_error(&error);
        gchar *capabilities = nullptr;
        QVERIFY(e_client_get_backend_property_sync(stock.get(), CLIENT_BACKEND_PROPERTY_CAPABILITIES,
            &capabilities, nullptr, &error)); g_clear_error(&error);
        const QByteArray caps(capabilities); g_free(capabilities);
        QVERIFY(!caps.isEmpty());
        QVERIFY(!caps.contains("hsd-calendar-policy-v1"));
        QVERIFY(!caps.contains("hsd-active-"));
        QVERIFY(service_->RequestCalendarAuthentication(uid_));
        QTest::qWait(150);
        QCOMPARE(vault_->backgroundReads.load(), 0);
        QCOMPARE(status(), QString("backend-unavailable"));
    }
    void cleanupTestCase() {
        if (isolated_) {
            QDBusConnection::sessionBus().unregisterService("org.hyprshelld.Accounts1");
            QDBusConnection::sessionBus().unregisterObject("/org/hyprshelld/Accounts1");
        }
        service_.reset(); client_.reset(); registry_.reset();
    }
};
QTEST_GUILESS_MAIN(AccountsCalendarTest)
#include "accounts_calendar_test.moc"
