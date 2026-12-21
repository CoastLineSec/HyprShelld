#include "accountsd/accounts_service.h"
#include "accountsd/note_accounts.h"
#include "application/first_party_application_gate.h"
#include "application/session_bus_peer.h"

#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSemaphore>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>
#include <QUuid>
#include <atomic>

using namespace HyprShelld;
using namespace HyprShelld::Accounts;

namespace {
QString settingsPeer, editorPeer;
constexpr auto serviceName = "org.hyprshelld.Accounts1";
constexpr auto servicePath = "/org/hyprshelld/Accounts1/Notes";
constexpr auto interfaceName = "org.hyprshelld.Accounts.Notes1";

QString uuid() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }

AccountSnapshot fixture()
{
    AccountSnapshot snapshot;
    const auto account = uuid(), grant = uuid();
    snapshot.accounts.append({account, "nextcloud", "https://cloud.example.test/nextcloud",
        "private-id", "Work", grant, QDateTime::currentDateTimeUtc()});
    snapshot.grants.append({grant, account, "nextcloud-login", {account, uuid()}});
    return snapshot;
}

AccountSnapshot fastmailFixture(bool attached, bool shared)
{
    AccountSnapshot snapshot;
    const auto account = uuid(), incoming = uuid();
    const auto now = QDateTime::currentDateTimeUtc();
    const QString login = "mail@example.test";
    if (attached) {
        const auto primary = uuid();
        snapshot.accounts.append({account, "fastmail", "https://api.fastmail.com",
            "u-primary", "Primary", primary, now});
        snapshot.grants.append({primary, account, "fastmail-oauth", {account, uuid()},
            "client-id", {"urn:ietf:params:jmap:core"}});
    } else {
        snapshot.accounts.append({account, "fastmail", {}, login, "Home", incoming, now});
    }
    ServiceConnection mail{uuid(), account, "email", "imap-smtp", {incoming}, now};
    mail.email = EmailServiceDetails{{"imap", "imap.fastmail.com", 993, "tls", "PLAIN", login},
                                    {"smtp", "smtp.fastmail.com", 465, "tls", "LOGIN", login}};
    snapshot.grants.append({incoming, account, "mail-password", {account, uuid()}, {}, {}, false,
        {canonicalMailAuthority(mail.email->incoming)}, {"incoming"}});
    const auto smtp = canonicalMailAuthority(mail.email->outgoing);
    if (shared) {
        snapshot.grants.last().roles.append("outgoing");
        snapshot.grants.last().audiences.append(smtp);
    } else {
        const auto outgoing = uuid();
        mail.grantIds.append(outgoing);
        snapshot.grants.append({outgoing, account, "mail-password", {account, uuid()}, {}, {}, false,
            {smtp}, {"outgoing"}});
    }
    snapshot.serviceConnections.append(mail);
    return snapshot;
}

QString revision(const QByteArray &status, const QString &id)
{
    return QJsonDocument::fromJson(status).object().value(id).toObject().value("revision").toString();
}

QString generation(const QByteArray &list)
{
    const auto rows = QJsonDocument::fromJson(list).array();
    return rows.isEmpty() ? QString{} : rows.first().toObject().value("generation").toString();
}

class Vault final : public CredentialVault {
public:
    QSemaphore release;
    std::atomic<int> reads = 0;
    std::atomic<bool> block = true;
    std::atomic<bool> badRead = false;
    CredentialReference expected;
    VaultResult result{VaultStatus::Locked, {}};

    VaultResult read(const CredentialReference &reference, bool prompt, GCancellable *cancel) override
    {
        if (reference != expected || prompt || !cancel || QThread::isMainThread())
            badRead = true;
        ++reads;
        if (block.exchange(false)) {
            release.tryAcquire(1, 8000);
            return {VaultStatus::Ready, {"user", uuid().toUtf8()}};
        }
        return result;
    }

    VaultStatus ensureReady(bool, GCancellable *) override { return VaultStatus::Failed; }
    VaultStatus write(const CredentialReference &, const Credential &, bool, GCancellable *) override
    { return VaultStatus::Failed; }
    VaultStatus remove(const CredentialReference &, bool, GCancellable *) override { return VaultStatus::Failed; }
    VaultStatus removeAccount(const QString &, bool, GCancellable *) override { return VaultStatus::Failed; }
};

QDBusPendingCall call(const QDBusConnection &peer, const QString &method, const QVariantList &args = {})
{
    auto message = QDBusMessage::createMethodCall(serviceName, servicePath, interfaceName, method);
    message.setArguments(args);
    return peer.asyncCall(message, 3000);
}

template<typename T = QByteArray>
T reply(QDBusPendingCall call)
{
    QDBusPendingCallWatcher watcher(call);
    QSignalSpy finished(&watcher, &QDBusPendingCallWatcher::finished);
    if (!watcher.isFinished())
        finished.wait(3500);
    const QDBusPendingReply<T> result(watcher);
    if (!result.isFinished() || !result.isValid()) {
        QTest::qFail("Notes D-Bus call failed", __FILE__, __LINE__);
        return {};
    }
    return result.value();
}
}

// Only the installed process evidence is substituted on the disposable bus.
bool HyprShelld::isSessionBusPeer(const QDBusConnection &, const QString &sender,
                                 const char *unit, const char *executable)
{
    return (!unit && sender == settingsPeer && QByteArray(executable).endsWith("/hyprshelld-settings"))
        || (sender == editorPeer && qstrcmp(unit, "hyprshelld-notepadd.service") == 0
            && QByteArray(executable).endsWith("/hyprshelld-notepadd"));
}

class NoteAccountsTest final : public QObject {
    Q_OBJECT

private slots:
    void independentConsent()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto path = directory.filePath("accounts.json");
        AccountStore store(path);
        const auto original = fixture();
        const auto id = original.accounts.first().id;
        QCOMPARE(store.save(original), StoreStatus::Ready);
        NoteGrants grants(path);
        QCOMPARE(grants.list(original), "[]");
        const auto initial = revision(grants.status(original), id);
        QCOMPARE(initial.size(), 64);
        QVERIFY(!grants.setEnabled(original, id, "stale", true));
        QVERIFY(grants.setEnabled(original, id, initial, true));
        NoteGrants restored(path);
        const auto list = restored.list(original);
        const auto token = generation(list);
        QVERIFY(validAccountId(token));
        QVERIFY(restored.permits(original, id, token));
        const auto row = QJsonDocument::fromJson(list).array().first().toObject();
        QCOMPARE(row.size(), 3);
        QCOMPARE(row.value("label").toString(), "Work");
        QCOMPARE(row.value("id").toString(), id);
        auto renamed = original;
        renamed.accounts[0].displayName = "Renamed";
        renamed.accounts[0].lastCheckedUtc = QDateTime::currentDateTimeUtc().addDays(1);
        restored.reconcile(renamed);
        QCOMPARE(generation(restored.list(renamed)), token);
        const auto status = restored.status(original);
        QCOMPARE(status, restored.status(renamed));
        QVERIFY(!restored.setEnabled(original, id, revision(status, id), true));
        QVERIFY(!restored.setEnabled(original, id, initial, false));
        const auto saved = store.loadNoteGrants().second;
        QVERIFY(!saved.contains("Work"));
        QVERIFY(!(list + status + saved).contains("private-id"));
        QVERIFY(!(list + status + saved).contains("example.test"));
        QVERIFY(!(list + status + saved).contains(original.grants.first().credential.generation.toUtf8()));
        QVERIFY(!status.contains(token.toUtf8()));
        QVERIFY(restored.setEnabled(original, id, revision(status, id), false));
        QCOMPARE(NoteGrants(path).list(original), "[]");
        QVERIFY(!restored.permits(original, id, token));
        QVERIFY(!restored.setEnabled(original, id, initial, true));
        QVERIFY(restored.setEnabled(original, id, revision(restored.status(original), id), true));
        QVERIFY(token != generation(restored.list(original)));
        QVERIFY(!restored.permits(original, id, token));
        QCOMPARE(store.load().snapshot, original);
        QVERIFY(store.loadDriveGrants().second.isEmpty());
    }

    void identityBinding()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto path = directory.filePath("accounts.json");
        NoteGrants grants(path);
        auto original = fixture();
        const auto other = fixture();
        original.accounts.append(other.accounts);
        original.accounts[1].identity = "other-id";
        original.grants.append(other.grants);
        QVERIFY(validAccountSnapshot(original));
        const auto id = original.accounts.first().id;
        const auto otherId = original.accounts.last().id;
        QVERIFY(grants.setEnabled(original, id, revision(grants.status(original), id), true));
        QVERIFY(grants.setEnabled(original, otherId, revision(grants.status(original), otherId), true));
        const auto token = generation(grants.list(original));
        QVERIFY(grants.permits(original, id, token));
        QVERIFY(!grants.permits(original, otherId, token));
        auto labels = QJsonDocument::fromJson(grants.list(original)).array();
        QCOMPARE(labels[0].toObject()["label"].toString(), "private-id · cloud.example.test");
        QCOMPARE(labels[1].toObject()["label"].toString(), "other-id · cloud.example.test");
        auto separate = original;
        separate.accounts[1].identity = original.accounts[0].identity;
        separate.accounts[1].server = "https://other.example.test:8443/nextcloud";
        grants.reconcile(separate);
        QVERIFY(grants.setEnabled(separate, otherId, revision(grants.status(separate), otherId), true));
        labels = QJsonDocument::fromJson(grants.list(separate)).array();
        QCOMPARE(labels[1].toObject()["label"].toString(), "private-id · other.example.test:8443");
        QVERIFY(!grants.list(separate).contains("/nextcloud"));
        QVERIFY(grants.permits(separate, id, token));

        auto rejects = [&](auto mutate) {
            auto snapshot = original;
            mutate(snapshot.accounts[0], snapshot.grants[0]);
            return !grants.permits(snapshot, id, token)
                && !grants.list(snapshot).contains(token.toUtf8())
                && !grants.setEnabled(snapshot, id, revision(grants.status(original), id), false);
        };
        QVERIFY(rejects([](auto &a, auto &) { a.server = "https://other.example.test"; }));
        QVERIFY(rejects([](auto &a, auto &) { a.identity = "other"; }));
        QVERIFY(rejects([](auto &a, auto &) { a.removalPending = true; }));
        QVERIFY(rejects([](auto &a, auto &) { a.primaryGrantId = uuid(); }));
        QVERIFY(rejects([](auto &, auto &g) { g.credential.generation = uuid(); }));
        QVERIFY(rejects([](auto &, auto &g) { g.credential.accountId = uuid(); }));
        QVERIFY(rejects([](auto &, auto &g) { g.renewalPending = true; }));
        QVERIFY(rejects([](auto &, auto &g) { g.authType = "caldav-password"; }));
        auto replaced = original;
        replaced.grants[0].credential.generation = uuid();
        grants.reconcile(replaced);
        QVERIFY(!NoteGrants(path).permits(original, id, token));
        grants.reconcile({});
        QCOMPARE(NoteGrants(path).list(original), "[]");
    }

    void fastmailConsent_data()
    {
        QTest::addColumn<bool>("attached");
        QTest::addColumn<bool>("shared");
        QTest::newRow("standalone") << false << true;
        QTest::newRow("split-passwords") << false << false;
        QTest::newRow("attached-to-browser") << true << true;
        QTest::newRow("attached-split-passwords") << true << false;
    }

    void fastmailConsent()
    {
        QFETCH(bool, attached);
        QFETCH(bool, shared);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto path = directory.filePath("accounts.json");
        const auto snapshot = fastmailFixture(attached, shared);
        const auto id = snapshot.accounts.first().id;
        QVERIFY(validAccountSnapshot(snapshot));
        QVERIFY(snapshot.emailConsumerBindings.isEmpty());
        QCOMPARE(AccountStore(path).save(snapshot), StoreStatus::Ready);
        NoteGrants grants(path);
        QCOMPARE(grants.list(snapshot), "[]");
        const auto initial = revision(grants.status(snapshot), id);
        QVERIFY(grants.setEnabled(snapshot, id, initial, true));
        NoteGrants restored(path);
        const auto list = restored.list(snapshot);
        const auto row = QJsonDocument::fromJson(list).array().first().toObject();
        QCOMPARE(row.size(), 4);
        QCOMPARE(row.value("provider").toString(), "fastmail");
        QCOMPARE(row.value("label").toString(), "mail@example.test");
        const auto token = generation(list);
        QVERIFY(restored.permits(snapshot, id, token));
        QVERIFY(!list.contains("u-primary"));
        QVERIFY(!list.contains("imap.fastmail.com"));
        for (const auto &grant : snapshot.grants)
            QVERIFY(!list.contains(grant.credential.generation.toUtf8()));
        auto refreshed = snapshot;
        refreshed.serviceConnections.first().lastCheckedUtc = QDateTime::currentDateTimeUtc().addDays(1);
        if (attached) refreshed.grants.first().credential.generation = uuid();
        if (!shared) refreshed.grants.last().credential.generation = uuid();
        restored.reconcile(refreshed);
        QVERIFY(restored.permits(refreshed, id, token));
        auto changed = snapshot;
        changed.grants[attached ? 1 : 0].credential.generation = uuid();
        QVERIFY(!restored.permits(changed, id, token));
        QCOMPARE(restored.list(changed), "[]");
        QVERIFY(!restored.setEnabled(changed, id, initial, true));
        restored.reconcile(changed);
        QVERIFY(!NoteGrants(path).permits(snapshot, id, token));
        QCOMPARE(AccountStore(path).load().snapshot, snapshot);
    }

    void fastmailRejectsWrongServiceOrGrant()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        NoteGrants grants(directory.filePath("accounts.json"));
        const auto original = fastmailFixture(true, false);
        const auto id = original.accounts.first().id;
        const auto initial = revision(grants.status(original), id);
        QVERIFY(grants.setEnabled(original, id, initial, true));
        const auto token = generation(grants.list(original));
        auto rejects = [&](auto mutate) {
            auto snapshot = original;
            mutate(snapshot.serviceConnections.first(), snapshot.grants[1]);
            return grants.status(snapshot) == "{}" && !grants.permits(snapshot, id, token)
                && !grants.setEnabled(snapshot, id, initial, true);
        };
        QVERIFY(rejects([](auto &m, auto &) { m.adapter = "fastmail-jmap-mail"; }));
        QVERIFY(rejects([](auto &m, auto &) { m.lastCheckedUtc = QDateTime{}; }));
        QVERIFY(rejects([](auto &m, auto &) { m.email->incoming.host = "imap.example.test"; }));
        QVERIFY(rejects([](auto &m, auto &) { m.email->incoming.transport = "starttls"; }));
        QVERIFY(rejects([](auto &m, auto &) { m.email->incoming.port = 143; }));
        QVERIFY(rejects([](auto &m, auto &) { m.grantIds.swapItemsAt(0, 1); }));
        QVERIFY(rejects([](auto &, auto &g) { g.authType = "fastmail-oauth"; }));
        QVERIFY(rejects([](auto &, auto &g) { g.roles = {"outgoing"}; }));
        QVERIFY(rejects([](auto &, auto &g) { g.audiences = {"imaps://imap.example.test:993"}; }));
        QVERIFY(rejects([](auto &, auto &g) { g.credential.accountId = uuid(); }));
        auto disconnected = original;
        disconnected.serviceConnections.clear();
        disconnected.grants.resize(1);
        QVERIFY(validAccountSnapshot(disconnected));
        QCOMPARE(grants.status(disconnected), "{}");
        grants.reconcile(disconnected);
        QVERIFY(!grants.permits(original, id, token));
    }

    void ineligibleAccounts()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        NoteGrants grants(directory.filePath("accounts.json"));
        auto snapshot = fixture();
        snapshot.grants[0].authType = "caldav-password";
        QCOMPARE(grants.status(snapshot), "{}");
        snapshot = fixture();
        snapshot.accounts[0].providerId = "google";
        QCOMPARE(grants.status(snapshot), "{}");
        snapshot = fixture();
        snapshot.accounts[0].server = "https://cloud.example.test/a%2fb";
        QCOMPARE(grants.status(snapshot), "{}");
        snapshot = fixture();
        snapshot.grants.clear();
        QCOMPARE(grants.status(snapshot), "{}");
    }

    void invalidRegistryFailsClosed()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto path = directory.filePath("accounts.json");
        const auto snapshot = fixture();
        const auto id = snapshot.accounts.first().id;
        AccountStore store(path);
        NoteGrants grants(path);
        QVERIFY(grants.setEnabled(snapshot, id, revision(grants.status(snapshot), id), true));
        auto registry = QJsonDocument::fromJson(store.loadNoteGrants().second).object();
        auto notes = registry.value("notes").toObject();
        notes.insert(uuid(), notes.value(id));
        registry.insert("notes", notes);
        QCOMPARE(store.saveNoteGrants(QJsonDocument(registry).toJson()), StoreStatus::Ready);
        QVERIFY(NoteGrants(path).list(snapshot).isEmpty());
        QCOMPARE(store.saveNoteGrants(R"({"version":1,"notes":{},"notes":{}})"), StoreStatus::Ready);
        QVERIFY(NoteGrants(path).status(snapshot).isEmpty());
        QCOMPARE(store.saveNoteGrants(R"({"version":1,"notes":{}})"), StoreStatus::Ready);
        QVERIFY(QFile::setPermissions(directory.filePath("notes.json"), QFile::ReadOwner | QFile::ReadGroup));
        QVERIFY(NoteGrants(path).list(snapshot).isEmpty());
        QVERIFY(!grants.setEnabled(snapshot, id, revision(grants.status(snapshot), id), false));
        QVERIFY(grants.list(snapshot).isEmpty());
    }

    void privateBusRevocation_data()
    {
        QTest::addColumn<bool>("fastmail");
        QTest::newRow("nextcloud") << false;
        QTest::newRow("fastmail-incoming-only") << true;
    }

    void privateBusRevocation()
    {
        if (qEnvironmentVariableIntValue("HYPRSHELLD_NOTES_PRIVATE_BUS") != 1)
            QSKIP("Requires the isolated test bus");
        QFETCH(bool, fastmail);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto path = directory.filePath("accounts.json");
        const auto snapshot = fastmail ? fastmailFixture(true, false) : fixture();
        const auto id = snapshot.accounts.first().id;
        QCOMPARE(AccountStore(path).save(snapshot), StoreStatus::Ready);
        auto server = QDBusConnection::sessionBus();
        auto settings = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "settings");
        auto editor = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "editor");
        QVERIFY(server.isConnected() && settings.isConnected() && editor.isConnected());
        settingsPeer = settings.baseService();
        editorPeer = editor.baseService();
        QVERIFY(server.registerService(serviceName));
        auto vault = std::make_shared<Vault>();
        vault->expected = snapshot.grants[fastmail ? 1 : 0].credential;
        AccountsService accounts(server, path, vault);
        NoteAccountsService notes(server, path, accounts, vault);
        QVERIFY(server.registerObject(servicePath, &notes,
            QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals));
        QSignalSpy invalidations(&notes, &NoteAccountsService::Changed);
        auto toggle = [&](bool enabled) {
            const auto version = revision(reply(call(settings, "Status")), id);
            return reply<bool>(call(settings, "SetEnabled", {id, version, enabled}));
        };
        QVERIFY(toggle(true));
        QCOMPARE(invalidations.size(), 1);
        QVERIFY(invalidations.first().isEmpty());
        QVERIFY(reply(call(settings, "List")).isEmpty());
        QVERIFY(reply(call(editor, "List")).isEmpty());
        QVERIFY(editor.registerService(notepaddBus));
        const auto token = generation(reply(call(editor, "List")));
        QVERIFY(validAccountId(token));
        QVERIFY(reply(call(editor, "Status")).isEmpty());
        const auto version = revision(reply(call(settings, "Status")), id);
        QVERIFY(!reply<bool>(call(editor, "SetEnabled", {id, version, false})));
        const auto request = QByteArray(R"({"op":"list"})");
        QCOMPARE(reply(call(settings, "Request", {id, token, request})), R"({"error":"denied"})");
        QCOMPARE(reply(call(editor, "Request", {id, uuid(), request})), R"({"error":"denied"})");
        QCOMPARE(vault->reads.load(), 0);
        auto pending = call(editor, "Request", {id, token, request});
        QTRY_COMPARE(vault->reads.load(), 1);
        QVERIFY(toggle(false));
        QCOMPARE(reply(pending), R"({"error":"denied"})");
        QCOMPARE(reply(call(editor, "List")), "[]");
        QVERIFY(toggle(true));
        const auto fresh = generation(reply(call(editor, "List")));
        QVERIFY(validAccountId(fresh) && token != fresh);
        QCOMPARE(reply(call(editor, "Request", {id, token, request})), R"({"error":"denied"})");
        QCOMPARE(reply(call(editor, "Request", {id, fresh, request})), R"({"error":"busy"})");
        vault->release.release();
        QTRY_COMPARE(reply(call(editor, "Request", {id, fresh, request})), R"({"error":"unavailable"})");
        if (fastmail) {
            // An unsupported operation is rejected locally by the provider
            // before a socket is created. Wrong secrets must never reach it.
            const auto invalid = QByteArray(R"({"op":"unsupported"})");
            auto probe = [&] { return reply(call(editor, "Request", {id, fresh, invalid})); };
            const auto &mail = *snapshot.serviceConnections.first().email;
            vault->result = {VaultStatus::Ready, {mail.incoming.loginName, "synthetic", "mail-password"}};
            auto &credential = vault->result.credential;
            credential.authorities = {canonicalMailAuthority(mail.outgoing)};
            QCOMPARE(probe(), R"({"error":"unavailable"})");
            credential.authorities = {canonicalMailAuthority(mail.incoming)};
            credential.loginName = "other@example.test";
            QCOMPARE(probe(), R"({"error":"unavailable"})");
            credential.loginName = mail.incoming.loginName;
            credential.providerId = "fastmail-oauth";
            QCOMPARE(probe(), R"({"error":"unavailable"})");
            credential.providerId = "mail-password";
            QCOMPARE(probe(), R"({"error":"invalid"})");
        }
        const auto count = vault->reads.load();
        vault->block = true;
        auto abandoned = call(editor, "Request", {id, fresh, request});
        QTRY_COMPARE(vault->reads.load(), count + 1);
        QVERIFY(editor.unregisterService(notepaddBus));
        QCOMPARE(reply(abandoned), R"({"error":"denied"})");
        vault->release.release();
        QVERIFY(editor.registerService(notepaddBus));
        QCOMPARE(generation(reply(call(editor, "List"))), fresh);
        QVERIFY(!vault->badRead);
        QCOMPARE(invalidations.size(), 3);
        QVERIFY(accounts.RemoveAccount(uuid(), id));
        QCOMPARE(reply(call(editor, "List")), "[]");
        QCOMPARE(invalidations.size(), 4);
        QCOMPARE(NoteGrants(path).list(snapshot), "[]");
        server.unregisterObject(servicePath);
        QVERIFY(editor.unregisterService(notepaddBus));
        QVERIFY(server.unregisterService(serviceName));
    }
};

QTEST_GUILESS_MAIN(NoteAccountsTest)

#include "note_accounts_test.moc"
