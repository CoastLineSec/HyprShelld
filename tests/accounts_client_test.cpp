#include "accounts_client.h"
#include "shared_calendar_fixture.h"

#include <QDBusConnectionInterface>
#include <QDBusVirtualObject>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUuid>
#include <QtTest>

using namespace HyprShelld;
using namespace SharedCalendarFixture;
namespace {
const QString name = QStringLiteral("org.hyprshelld.Accounts1");
const QString path = QStringLiteral("/org/hyprshelld/Accounts1");
QJsonObject googleAccount() {
    auto row = account();
    row.insert("provider", "google"); row.insert("server", "https://accounts.google.com");
    row.insert("identity", "google-subject-123"); row.insert("displayName", "sample@example.invalid");
    row.insert("emailVerified", true);
    return row;
}
QString googleSnapshot(QJsonArray accounts = {googleAccount()}, bool available = true) {
    auto object = QJsonDocument::fromJson(snapshot(accounts).toUtf8()).object();
    object.insert("googleAvailable", available);
    return QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact));
}
QJsonObject microsoftAccount() {
    auto row = account();
    row.insert("provider", "microsoft");
    row.insert("server", "https://login.microsoftonline.com/9188040d-6c67-4c5b-b112-36a304b66dad/v2.0");
    row.insert("identity", "microsoft-pairwise-subject");
    row.insert("displayName", "sample@example.invalid");
    return row;
}
QString microsoftSnapshot(QJsonArray accounts = {microsoftAccount()}, bool available = true) {
    auto object = QJsonDocument::fromJson(googleSnapshot(accounts).toUtf8()).object();
    object.insert("microsoftAvailable", available);
    return QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact));
}
QJsonObject fastmailAccount() {
    auto row = account();
    row.insert("provider", "fastmail"); row.insert("server", "https://api.fastmail.com");
    row.insert("identity", "u123_456-abc"); row.insert("displayName", "sample@example.invalid");
    return row;
}
QString fastmailSnapshot(QJsonArray accounts = {fastmailAccount()}, bool available = true) {
    auto object = QJsonDocument::fromJson(microsoftSnapshot(accounts).toUtf8()).object();
    object.insert("fastmailAvailable", available);
    return QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact));
}
QJsonObject serviceState(const QString &capability = "unknown", const QString &implementation = "not-implemented",
                         const QString &readiness = "not-applicable") {
    return {{"providerCapability", capability}, {"implementation", implementation}, {"readiness", readiness},
        {"authorization", implementation == "not-implemented" ? "not-applicable" : "not-authorized"},
        {"validation", "not-checked"}, {"lastValidated", ""}, {"connectionErrorCode", ""},
        {"consumerEnabled", false}, {"consumerState", implementation == "not-implemented" ? "unavailable" : "off"},
        {"syncHealth", "not-running"}, {"consumerErrorCode", ""}};
}
QJsonObject accountWithServices() {
    auto row = account();
    auto calendar = serviceState("conditional", "implemented", "ready");
    auto email = serviceState("available");
    auto files = serviceState("conditional");
    row.insert("services", QJsonObject{{"calendar", calendar}, {"email", email}, {"files", files}});
    return row;
}
QString serviceSnapshot(QJsonArray accounts = {accountWithServices()}) {
    auto object = QJsonDocument::fromJson(snapshot(accounts).toUtf8()).object();
    object.insert("serviceModelVersion", 1);
    return QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact));
}
QJsonObject emailConnection(const QString &provider = "mailbox") {
    QString incomingHost = "imap.mailbox.org";
    QString outgoingHost = "smtp.mailbox.org";
    int outgoingPort = 465;
    QString outgoingSecurity = "implicit-tls";
    if (provider == "icloud") {
        incomingHost = "imap.mail.me.com";
        outgoingHost = "smtp.mail.me.com";
        outgoingPort = 587;
        outgoingSecurity = "starttls-required";
    } else if (provider == "fastmail") {
        incomingHost = "imap.fastmail.com";
        outgoingHost = "smtp.fastmail.com";
    } else if (provider == "nextcloud") {
        incomingHost = "imap.example.test";
        outgoingHost = "smtp.example.test";
        outgoingPort = 587;
        outgoingSecurity = "starttls-required";
    }
    return {{"incoming", QJsonObject{{"protocol", "imap"}, {"host", incomingHost}, {"port", 993},
                 {"security", "implicit-tls"}, {"loginName", "person@example.test"},
                 {"authentication", "password"}, {"password", "PRIVATE_SENTINEL"}}},
        {"outgoing", QJsonObject{{"protocol", "smtp"}, {"host", outgoingHost}, {"port", outgoingPort},
                 {"security", outgoingSecurity}, {"loginName", "person@example.test"},
                 {"authentication", "password"}, {"token", "PRIVATE_SENTINEL"}}},
        {"lastChecked", "2026-09-27T12:00:00.000Z"}, {"grantId", "PRIVATE_SENTINEL"}};
}
QJsonObject filesConnection(const QString &provider = "mailbox") {
    const auto root = provider == "nextcloud"
        ? QStringLiteral("https://cloud.example.test/remote.php/dav/files/person/")
        : QStringLiteral("https://dav.mailbox.org/servlet/webdav.infostore/Userstore/");
    return {{"root", root}, {"loginName", "person@example.test"}, {"displayName", "Files"},
        {"davCompliance", QJsonArray{"1", "2"}},
        {"methods", QJsonArray{"GET", "OPTIONS", "PROPFIND"}},
        {"quotaAvailableBytes", QJsonValue(QJsonValue::Null)},
        {"quotaUsedBytes", "18446744073709551615"},
        {"lastChecked", "2026-09-27T12:00:00.000Z"}, {"appPassword", "PRIVATE_SENTINEL"}};
}
QJsonObject v2Account(const QString &provider = "mailbox", bool connected = true) {
    auto row = account();
    if (provider != "nextcloud") {
        row.insert("provider", provider);
        row.insert("server", "");
        row.insert("identity", "person@example.test");
        row.insert("displayName", "Service account");
    }
    auto emailService = provider == "webdav" ? serviceState("available")
                                                : serviceState("available", "implemented", "ready");
    auto filesService = serviceState("available", "implemented", "ready");
    emailService.insert("consumerState", "off");
    filesService.insert("consumerState", "off");
    if (connected) {
        for (auto *service : {&emailService, &filesService}) {
            service->insert("authorization", "authorized");
            service->insert("validation", "valid");
            service->insert("lastValidated", "2026-09-27T12:00:00.000Z");
        }
    }
    row.insert("services", QJsonObject{{"calendar", serviceState()},
        {"email", emailService}, {"files", filesService}});
    row.insert("email", connected ? QJsonValue(emailConnection(provider)) : QJsonValue(QJsonValue::Null));
    row.insert("files", connected ? QJsonValue(filesConnection(provider)) : QJsonValue(QJsonValue::Null));
    row.insert("privateGrant", "PRIVATE_SENTINEL");
    return row;
}
QString v2Snapshot(QJsonArray accounts = {v2Account()}) {
    auto object = QJsonDocument::fromJson(snapshot(accounts).toUtf8()).object();
    object.insert("serviceModelVersion", 2);
    return QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact));
}
QJsonObject registeredConnection(const QString &adapter, const QString &serviceKind) {
    return {{"connectionMethod", "provider-api"}, {"adapter", adapter}, {"resourceId", "resource-123"},
        {"displayName", "Primary"}, {"authorizedOperations", serviceKind == "email"
            ? QJsonArray{"read", "send", "write"} : QJsonArray{"read", "write"}},
        {"quotaAvailableBytes", serviceKind == "files" ? QJsonValue("18446744073709551615") : QJsonValue(QJsonValue::Null)},
        {"quotaUsedBytes", QJsonValue(QJsonValue::Null)},
        {"lastChecked", "2026-09-27T12:00:00.000Z"}, {"accessToken", "PRIVATE_SENTINEL"}};
}
QJsonObject v3Account(const QString &provider = "google") {
    auto row = provider == "google" ? googleAccount() : provider == "microsoft" ? microsoftAccount()
        : provider == "fastmail" ? fastmailAccount() : account();
    if (provider == "dropbox") {
        row.insert("provider", "dropbox"); row.insert("server", "https://api.dropboxapi.com");
        row.insert("identity", "dbid:AAC123"); row.insert("displayName", "Dropbox User");
    }
    const QString calendarAdapter = provider == "google" ? "google-calendar-api" : "microsoft-graph-calendar";
    const QString emailAdapter = provider == "google" ? "gmail-api"
        : provider == "microsoft" ? "microsoft-graph-mail" : "fastmail-jmap-mail";
    const QString filesAdapter = provider == "google" ? "google-drive-api"
        : provider == "microsoft" ? "microsoft-graph-files" : "dropbox-files-api";
    row.insert("calendar", provider == "google" || provider == "microsoft"
        ? QJsonValue(registeredConnection(calendarAdapter, "calendar")) : QJsonValue(QJsonValue::Null));
    row.insert("email", provider != "dropbox"
        ? QJsonValue(registeredConnection(emailAdapter, "email")) : QJsonValue(QJsonValue::Null));
    row.insert("files", provider != "fastmail"
        ? QJsonValue(registeredConnection(filesAdapter, "files")) : QJsonValue(QJsonValue::Null));
    auto calendarState = serviceState("available", "implemented", "ready");
    auto emailState = serviceState("available", "implemented", "ready");
    auto filesState = serviceState("available", "implemented", "ready");
    row.insert("services", QJsonObject{{"calendar", calendarState}, {"email", emailState}, {"files", filesState}});
    row.insert("refreshToken", "PRIVATE_SENTINEL");
    return row;
}
QString v3Snapshot(QJsonArray accounts = {v3Account()}) {
    auto object = QJsonDocument::fromJson(snapshot(accounts).toUtf8()).object();
    object.insert("serviceModelVersion", 3);
    object.insert("googleAvailable", true); object.insert("microsoftAvailable", true);
    object.insert("fastmailAvailable", true); object.insert("dropboxAvailable", true);
    return QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact));
}
QJsonObject companionConnection(const QString &kind) {
    QJsonObject connection{{"connectionMethod", "official-companion"},
        {"adapter", kind == "email" ? "proton-mail-bridge" : "proton-drive-cli"},
        {"companionId", kind == "email" ? "proton-mail-bridge" : "proton-drive-cli"},
        {"version", kind == "email" ? "3.27.0" : "0.8.0"},
        {"sessionOwnerUid", "1000"},
        {"sessionSlot", kind == "email" ? "default" : "auth-session"},
        {"credentialOwner", "external-companion"},
        {"resourceId", kind == "email" ? "sample@example.invalid"
                                          : "ABCDEFGHIJKLMNOPQRSTUV~abcdefghijklmnopqrstuv"},
        {"displayName", kind == "email" ? "Proton Mail Bridge" : "Proton Drive"},
        {"accountBinding", kind == "email" ? "verified-mailbox" : "identity-unavailable"},
        {"lastChecked", "2026-09-27T12:00:00.000Z"},
        {"cloudToken", "PRIVATE_SENTINEL"}};
    if (kind == "email") {
        connection.insert("incoming", QJsonObject{{"protocol", "imap"}, {"host", "127.0.0.1"},
            {"port", 1143}, {"security", "starttls-required"},
            {"loginName", "sample@example.invalid"}, {"authentication", "password"},
            {"password", "PRIVATE_SENTINEL"}});
        connection.insert("outgoing", QJsonObject{{"protocol", "smtp"}, {"host", "127.0.0.1"},
            {"port", 1025}, {"security", "starttls-required"},
            {"loginName", "sample@example.invalid"}, {"authentication", "password"},
            {"password", "PRIVATE_SENTINEL"}});
    }
    return connection;
}
QJsonObject v4Account(const QString &kind = "email", const QString &id = accountId) {
    auto row = account();
    row.insert("id", id); row.insert("provider", "proton"); row.insert("server", "");
    row.insert("identity", kind == "email" ? "sample@example.invalid"
                                             : "ABCDEFGHIJKLMNOPQRSTUV~abcdefghijklmnopqrstuv");
    row.insert("displayName", kind == "email" ? "Proton Mail" : "Proton Drive");
    row.insert("calendar", QJsonValue(QJsonValue::Null));
    row.insert("email", kind == "email" ? QJsonValue(companionConnection("email"))
                                          : QJsonValue(QJsonValue::Null));
    row.insert("files", kind == "files" ? QJsonValue(companionConnection("files"))
                                          : QJsonValue(QJsonValue::Null));
    auto linked = serviceState("available", "implemented", "ready");
    linked.insert("authorization", "authorized"); linked.insert("validation", "valid");
    linked.insert("lastValidated", "2026-09-27T12:00:00.000Z"); linked.insert("consumerState", "off");
    auto idle = serviceState("available"); idle.insert("consumerState", "off");
    row.insert("services", QJsonObject{{"calendar", serviceState("not-offered")},
        {"email", kind == "email" ? linked : idle},
        {"files", kind == "files" ? linked : idle}});
    row.insert("privateSession", "PRIVATE_SENTINEL");
    return row;
}
QString v4Snapshot(QJsonArray accounts = {v4Account()}, bool mailAvailable = true,
                   bool driveAvailable = true) {
    auto object = QJsonDocument::fromJson(snapshot(accounts).toUtf8()).object();
    object.insert("serviceModelVersion", 4);
    object.insert("protonMailAvailable", mailAvailable);
    object.insert("protonDriveAvailable", driveAvailable);
    return QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact));
}
QJsonObject experimentalICloudDriveConnection(
        const QString &retentionMode = QStringLiteral("session-only")) {
    return {{"connectionMethod", "experimental-adapter"},
        {"adapter", "rclone-icloud-drive"}, {"version", "1.75.1"},
        {"credentialOwner", "hyprshelld-secret-service"},
        {"resourceId", QString(64, u'a')}, {"displayName", "iCloud Drive"},
        {"accountBinding", "apple-account-verified"},
        {"retentionMode", retentionMode},
        {"authorizedOperations", QJsonArray{"drive-service-validation"}},
        {"lastChecked", "2026-09-27T12:00:00.000Z"},
        {"protectedConfigState", "PRIVATE_SENTINEL"}};
}
QJsonObject v5ICloudAccount(
        const QString &retentionMode = QStringLiteral("session-only")) {
    auto row = calendarAccount("icloud");
    row.insert("email", QJsonValue(QJsonValue::Null));
    row.insert("files", experimentalICloudDriveConnection(retentionMode));
    auto calendarState = serviceState("available", "implemented", "ready");
    calendarState.insert("authorization", "authorized");
    calendarState.insert("validation", "valid");
    calendarState.insert("lastValidated", "2026-09-20T12:00:00.000Z");
    auto filesState = serviceState("conditional", "experimental", "ready");
    filesState.insert("authorization", "authorized");
    filesState.insert("validation", "valid");
    filesState.insert("lastValidated", "2026-09-27T12:00:00.000Z");
    auto emailState = serviceState("available", "implemented", "ready");
    emailState.insert("consumerState", "off");
    row.insert("services", QJsonObject{{"calendar", calendarState},
        {"email", emailState}, {"files", filesState}});
    return row;
}
QString v5Snapshot(QJsonArray accounts = {v5ICloudAccount()}, bool available = true) {
    auto object = QJsonDocument::fromJson(snapshot(accounts).toUtf8()).object();
    object.insert("serviceModelVersion", 5);
    object.insert("icloudDriveAvailable", available);
    return QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact));
}
QJsonObject v6EmailAccount(const QString &activationState = QStringLiteral("off"),
                           bool backgroundEnabled = false) {
    auto row = v2Account(QStringLiteral("mailbox"), true);
    auto services = row.value(QStringLiteral("services")).toObject();
    auto email = services.value(QStringLiteral("email")).toObject();
    const bool retained = activationState == QStringLiteral("off-retained");
    const bool hasBinding = activationState != QStringLiteral("off");
    const bool enabled = hasBinding && !retained;
    email.insert(QStringLiteral("consumerEnabled"), enabled);
    email.insert(QStringLiteral("consumerState"), activationState == QStringLiteral("active")
        ? QStringLiteral("starting") : enabled ? activationState : QStringLiteral("off"));
    email.insert(QStringLiteral("syncHealth"), activationState == QStringLiteral("active")
        ? QStringLiteral("unknown") : QStringLiteral("not-running"));
    email.insert(QStringLiteral("consumerProfileId"), hasBinding
        ? QStringLiteral("17456540-b371-42ee-904c-247b123e96ee") : QString());
    email.insert(QStringLiteral("consumerAdapter"), hasBinding
        ? QStringLiteral("imap-smtp") : QString());
    email.insert(QStringLiteral("consumerBindingReceipt"), hasBinding
        ? QStringLiteral("65ccf062-d5c2-4f4b-b53e-3bd10ce7c903") : QString());
    email.insert(QStringLiteral("consumerGeneration"), hasBinding
        ? QStringLiteral("7") : QStringLiteral("0"));
    email.insert(QStringLiteral("activationState"), activationState);
    email.insert(QStringLiteral("backgroundEnabled"), backgroundEnabled);
    email.insert(QStringLiteral("retainedProfile"), retained);
    email.insert(QStringLiteral("mailboxMetadataState"), QStringLiteral("not-requested"));
    services.insert(QStringLiteral("email"), email);
    row.insert(QStringLiteral("services"), services);
    return row;
}
QString v6Snapshot(QJsonArray accounts = {v6EmailAccount()}) {
    auto object = QJsonDocument::fromJson(v2Snapshot(accounts).toUtf8()).object();
    object.insert(QStringLiteral("serviceModelVersion"), 6);
    return QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact));
}
QString encoded(const QJsonObject &value) {
    return QString::fromUtf8(QJsonDocument(value).toJson(QJsonDocument::Compact));
}
class FakeAccounts final : public QDBusVirtualObject {
public:
    QString current = snapshot();
    int snapshotCalls = 0;
    QByteArray driveStatus;
    QVariantList driveMutation;
    QByteArray notesStatus;
    int notesReads = 0;
    QVariantList notesMutation;
    bool acceptNotes = false;
    QStringList methods;
    QString requestId;
    QString owner;
    QVariantList args;
    bool earlyAuthorization = false;
    bool challengeBeforeSubmitReply = false;
    bool cancellationAccepted = true;
    bool cancellationCompletes = true;
    QString admissionError;
    QString introspect(const QString &) const override { return {}; }
    bool publish(const QDBusConnection &bus) {
        auto signal = QDBusMessage::createSignal(path, name, "SnapshotChanged");
        signal.setArguments({current}); return bus.send(signal);
    }
    bool authorize(const QDBusConnection &bus, const QString &id, const QString &url = "https://cloud.example.test/login/v2/flow/SENTINEL") {
        auto signal = QDBusMessage::createTargetedSignal(owner, path, name, "AuthorizationRequired");
        signal.setArguments({id, url}); return bus.send(signal);
    }
    bool icloudChallenge(const QDBusConnection &bus, const QString &id,
                         const QString &challenge, const QString &hint = {}) {
        auto signal = QDBusMessage::createTargetedSignal(owner, path, name, "ICloudDriveChallenge");
        signal.setArguments({id, challenge, hint}); return bus.send(signal);
    }
    bool complete(const QDBusConnection &bus, const QString &code = {}) {
        auto signal = QDBusMessage::createTargetedSignal(owner, path, name, "OperationFinished");
        signal.setArguments({requestId, code, accountId}); return bus.send(signal);
    }
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &bus) override {
        if (message.interface() == "org.hyprshelld.Accounts.Notes1") {
            if (message.member() == "Status") {
                ++notesReads;
                bus.send(message.createReply(QVariantList{notesStatus}));
                return true;
            }
            if (message.member() == "SetEnabled") {
                notesMutation = message.arguments();
                bus.send(message.createReply(QVariantList{acceptNotes}));
                return true;
            }
        }
        if (message.interface() == "org.hyprshelld.Accounts.Files1") {
            if (message.member() == "Status") {
                bus.send(message.createReply(QVariantList{driveStatus}));
                return true;
            }
            if (message.member() == "SetVisible") {
                driveMutation = message.arguments();
                bus.send(message.createReply(QVariantList{false}));
                return true;
            }
        }
        if (message.interface() != name) return false;
        if (message.member() == "GetSnapshot") {
            ++snapshotCalls; bus.send(message.createReply(QVariantList{current})); return true;
        }
        methods.append(message.member());
        if (message.member() == "SubmitICloudDriveChallenge") {
            args = message.arguments();
            if (challengeBeforeSubmitReply)
                icloudChallenge(bus, requestId, QStringLiteral("sms"));
            bus.send(message.createReply(QVariantList{true}));
            return true;
        }
        if (message.member() == "Cancel") {
            if (cancellationAccepted && cancellationCompletes) complete(bus, "cancelled");
            bus.send(message.createReply(QVariantList{cancellationAccepted})); return true;
        }
        if (QStringList{"BeginNextcloud", "BeginGoogle", "BeginMicrosoft", "BeginFastmail", "BeginDropboxFiles", "BeginProtonBridgeEmail", "BeginProtonDriveFiles", "BeginICloudDriveFiles", "BeginServiceAuthorization", "BeginCalDav",
                "ConnectCalendars", "CheckCalendars", "DisconnectCalendars", "SetCalendarSharing", "BeginMailPassword", "CheckEmail",
                "DisconnectEmail", "SetEmailConsumerState", "ConnectFiles", "CheckFiles", "DisconnectFiles", "CheckAccount", "RemoveAccount"}
                .contains(message.member())) {
            args = message.arguments(); requestId = args.value(0).toString(); owner = message.service();
            if (!admissionError.isEmpty()) {
                bus.send(message.createErrorReply(name + "." + admissionError, "PRIVATE_ERROR_SENTINEL"));
                return true;
            }
            if (earlyAuthorization) authorize(bus, requestId);
            bus.send(message.createReply(QVariantList{true})); return true;
        }
        return false;
    }
};
}

class AccountsClientTest final : public QObject {
    Q_OBJECT
    QDBusConnection bus_ = QDBusConnection::sessionBus();
    QDBusConnection server_{QStringLiteral("accounts-client-disconnected")};
    QString connectionName_;
    FakeAccounts service_;
    int serial_ = 0;
    QList<QUrl> opened_;
    bool open(const QUrl &url) { opened_.append(url); return true; }
private slots:
    void legacySnapshotSynthesizesConservativeServices() {
        auto object = sharedSnapshot();
        auto rows = object.value("accounts").toArray();
        auto row = rows.first().toObject();
        row.insert("services", QJsonObject{{"email", QJsonObject{{"token", "PRIVATE_SENTINEL"}}}});
        rows.replace(0, row); object.insert("accounts", rows);
        service_.current = encoded(object);
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available());
        QCOMPARE(client.serviceModelVersion(), 0);
        QCOMPARE(client.metaObject()->indexOfProperty("serviceModelVersion") >= 0, true);
        const auto services = client.accounts().first().toMap().value("services").toMap();
        QCOMPARE(services.keys(), QStringList({"calendar", "email", "files"}));
        const auto calendar = services.value("calendar").toMap();
        QCOMPARE(calendar.value("implementation").toString(), QString("implemented"));
        QCOMPARE(calendar.value("authorization").toString(), QString("authorized"));
        QVERIFY(calendar.value("consumerEnabled").toBool());
        QCOMPARE(calendar.value("consumerState").toString(), QString("active"));
        QCOMPARE(calendar.value("syncHealth").toString(), QString("unknown"));
        const auto email = services.value("email").toMap();
        QCOMPARE(email.value("implementation").toString(), QString("not-implemented"));
        QCOMPARE(email.value("consumerState").toString(), QString("unavailable"));
        QVERIFY(!QJsonDocument::fromVariant(client.accounts()).toJson().contains("PRIVATE_SENTINEL"));
    }
    void legacySnapshotMapsSavedAndTransientStatesConservatively_data() {
        QTest::addColumn<QString>("sharingState");
        QTest::newRow("starting") << QStringLiteral("starting");
        QTest::newRow("pausing") << QStringLiteral("pausing");
    }
    void legacySnapshotMapsSavedAndTransientStatesConservatively() {
        QFETCH(QString, sharingState);
        auto row = calendarAccount();
        row.insert("calendarSharing", QJsonObject{{"enabled", true}, {"status", sharingState},
            {"errorCode", ""}});
        auto object = QJsonDocument::fromJson(calendarSnapshot({row}).toUtf8()).object();
        object.insert("caldavAvailable", false);
        object.insert("calendarSharingAvailable", true);
        service_.current = encoded(object);

        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available());
        QCOMPARE(client.serviceModelVersion(), 0);
        const auto calendar = client.accounts().first().toMap().value("services").toMap()
            .value("calendar").toMap();
        QCOMPARE(calendar.value("readiness").toString(), QString("dependency-unavailable"));
        QCOMPARE(calendar.value("validation").toString(), QString("not-checked"));
        QCOMPARE(calendar.value("consumerState").toString(), sharingState);
        QCOMPARE(calendar.value("syncHealth").toString(), QString("unknown"));
    }
    void typedServiceModelIsStrictlyProjectedAndSecretFree() {
        auto row = accountWithServices();
        auto services = row.value("services").toObject();
        auto calendar = services.value("calendar").toObject();
        calendar.insert("authorization", "authorized");
        calendar.insert("validation", "valid");
        calendar.insert("lastValidated", "2026-09-20T12:00:00.000Z");
        calendar.insert("consumerEnabled", true);
        calendar.insert("consumerState", "active");
        calendar.insert("syncHealth", "unknown");
        calendar.insert("credentialGeneration", "PRIVATE_SENTINEL");
        services.insert("calendar", calendar);
        auto email = services.value("email").toObject();
        email.insert("grantId", "PRIVATE_SENTINEL"); services.insert("email", email);
        services.insert("contacts", QJsonObject{{"token", "PRIVATE_SENTINEL"}});
        row.insert("services", services);
        service_.current = serviceSnapshot({row});
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available());
        QCOMPARE(client.serviceModelVersion(), 1);
        const auto projected = client.accounts().first().toMap().value("services").toMap();
        QCOMPARE(projected.keys(), QStringList({"calendar", "email", "files"}));
        QCOMPARE(projected.value("calendar").toMap().size(), 11);
        QCOMPARE(projected.value("calendar").toMap().value("authorization").toString(), QString("authorized"));
        QCOMPARE(projected.value("calendar").toMap().value("syncHealth").toString(), QString("unknown"));
        QVERIFY(!QJsonDocument::fromVariant(client.accounts()).toJson().contains("PRIVATE_SENTINEL"));
        QVERIFY(service_.methods.isEmpty()); QVERIFY(opened_.isEmpty());
    }
    void filesAuthorizationRemainsSeparateFromVersionSix()
    {
        const auto id = v6EmailAccount().value("id").toString();
        QVERIFY(!id.isEmpty());
        const auto revision = QString(64, 'a');
        service_.current = v6Snapshot();
        service_.driveStatus = encoded({{id, QJsonObject{{"visible", false}, {"revision", revision}}}}).toUtf8();
        QVERIFY(server_.registerVirtualObject(path + "/Files", &service_));
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true);
        QTRY_VERIFY(client.driveAccess().contains(id));
        QCOMPARE(client.serviceModelVersion(), 6);
        QVERIFY(client.available());
        client.setDriveVisible(id, "stale", true);
        QVERIFY(!client.savingDriveAccess());
        client.setDriveVisible(id, revision, true);
        QVERIFY(client.savingDriveAccess());
        QTRY_VERIFY(!client.savingDriveAccess());
        QCOMPARE(service_.driveMutation, (QVariantList{id, revision, true}));
        QVERIFY(!client.driveAccessError().isEmpty());
        QVERIFY(!client.driveAccess().value(id).toMap().value("visible").toBool());
        service_.driveStatus = R"({"untrusted":{"visible":true}})";
        client.refresh();
        QTRY_VERIFY(client.driveAccess().isEmpty());
        QVERIFY(client.available());
        QCOMPARE(client.serviceModelVersion(), 6);
        server_.unregisterObject(path + "/Files");
    }
    void notesAccessRequiresAnExplicitNextcloudSelection()
    {
        const QString revision(64, 'a');
        const QString updated(64, 'b');
        const auto status = [](bool enabled, const QString &version) {
            return encoded({{accountId, QJsonObject{{"enabled", enabled}, {"revision", version}}}}).toUtf8();
        };
        service_.current = v2Snapshot({v2Account("nextcloud", false)});
        service_.notesStatus = status(false, revision);
        QVERIFY(server_.registerVirtualObject(path + "/Notes", &service_));
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true);
        QTRY_VERIFY(client.available());
        QCOMPARE(service_.notesReads, 0);
        client.setNotesAccountId(accountId);
        QTRY_COMPARE(client.notesAccess().value("revision").toString(), revision);
        QVERIFY(!client.notesAccess().value("enabled").toBool());
        QVERIFY(client.accounts().first().toMap().value("files").isNull());
        client.setNotesEnabled(accountId, "stale", true);
        client.setNotesEnabled(accountId, revision, false);
        client.setNotesEnabled("other", revision, true);
        QVERIFY(!client.savingNotesAccess());
        QVERIFY(service_.notesMutation.isEmpty());

        client.setNotesEnabled(accountId, revision, true);
        QVERIFY(client.savingNotesAccess());
        QTRY_VERIFY(!client.notesAccessError().isEmpty());
        QTRY_COMPARE(client.notesAccess().value("revision").toString(), revision);
        QCOMPARE(service_.notesMutation, (QVariantList{accountId, revision, true}));
        QVERIFY(!client.notesAccess().value("enabled").toBool());
        service_.acceptNotes = true;
        service_.notesStatus = status(true, updated);
        client.setNotesEnabled(accountId, revision, true);
        QTRY_COMPARE(client.notesAccess().value("revision").toString(), updated);
        QVERIFY(client.notesAccess().value("enabled").toBool());
        QVERIFY(client.notesAccessError().isEmpty());
        QVERIFY(service_.methods.isEmpty());
        QVERIFY(opened_.isEmpty());

        auto signal = QDBusMessage::createSignal(path + "/Notes", "org.hyprshelld.Accounts.Notes1", "Changed");
        service_.notesStatus = status(false, revision);
        QVERIFY(server_.send(signal));
        QTRY_COMPARE(client.notesAccess().value("revision").toString(), revision);
        service_.current = googleSnapshot();
        QVERIFY(service_.publish(server_));
        QTRY_VERIFY(client.notesAccess().isEmpty());
        client.setNotesEnabled(accountId, revision, true);
        QVERIFY(!client.savingNotesAccess());
        service_.current = calendarSnapshot({calendarAccount("nextcloud")});
        QVERIFY(service_.publish(server_));
        QTRY_VERIFY(client.accounts().first().toMap().value("calendarOnly").toBool());
        QVERIFY(client.available());
        QVERIFY(client.notesAccess().isEmpty());
        service_.current = snapshot();
        QVERIFY(service_.publish(server_));
        QTRY_VERIFY(!client.notesAccess().isEmpty());
        client.setActive(false);
        QVERIFY(client.notesAccess().isEmpty());
        server_.unregisterObject(path + "/Notes");
    }

    void fastmailNotesRequiresImapAndIndependentConsent()
    {
        const QString revision(64, 'd');
        const QString enabledRevision(64, 'e');
        const auto status = [](bool enabled, const QString &version) {
            return encoded({{accountId, QJsonObject{{"enabled", enabled}, {"revision", version}}}}).toUtf8();
        };
        service_.current = v3Snapshot({v3Account("fastmail")});
        service_.notesStatus = status(false, revision);
        QVERIFY(server_.registerVirtualObject(path + "/Notes", &service_));
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setNotesAccountId(accountId);
        client.setActive(true);
        QTRY_VERIFY(client.available());
        QCOMPARE(service_.notesReads, 0);
        QVERIFY(client.notesAccess().isEmpty());
        auto imap = v6EmailAccount("off");
        imap.insert("provider", "fastmail");
        imap.insert("email", emailConnection("fastmail"));
        imap.insert("files", QJsonValue::Null);
        service_.current = v6Snapshot({imap});
        QVERIFY(service_.publish(server_));
        QTRY_COMPARE(client.notesAccess().value("revision").toString(), revision);
        QVERIFY(service_.notesMutation.isEmpty());
        service_.acceptNotes = true;
        service_.notesStatus = status(true, enabledRevision);
        client.setNotesEnabled(accountId, revision, true);
        QTRY_VERIFY(client.notesAccess().value("enabled").toBool());
        QCOMPARE(service_.notesMutation, (QVariantList{accountId, revision, true}));
        auto services = imap.value("services").toObject();
        auto email = services.value("email").toObject();
        email.insert("authorization", "reconnect-required");
        services.insert("email", email);
        imap.insert("services", services);
        service_.current = v6Snapshot({imap});
        QVERIFY(service_.publish(server_));
        QTRY_COMPARE(client.accounts().first().toMap().value("services").toMap().value("email")
            .toMap().value("authorization").toString(), "reconnect-required");
        QTRY_COMPARE(client.notesAccess().value("revision").toString(), enabledRevision);
        service_.notesStatus = status(false, revision);
        client.setNotesEnabled(accountId, enabledRevision, false);
        QTRY_COMPARE(client.notesAccess().value("revision").toString(), revision);
        QCOMPARE(service_.notesMutation, (QVariantList{accountId, enabledRevision, false}));
        client.setNotesEnabled(accountId, revision, true);
        QVERIFY(!client.savingNotesAccess());
        service_.current = fastmailSnapshot();
        QVERIFY(service_.publish(server_));
        QTRY_VERIFY(client.notesAccess().isEmpty());
        QVERIFY(!service_.methods.contains("SetEmailConsumerState"));
        server_.unregisterObject(path + "/Notes");
    }

    void malformedNotesPermissionNeverEnablesAccessOrInvalidatesAccounts()
    {
        const QString revision(64, 'a');
        service_.notesStatus = encoded({{accountId, QJsonObject{{"enabled", true}, {"revision", revision}}}}).toUtf8();
        QVERIFY(server_.registerVirtualObject(path + "/Notes", &service_));
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setNotesAccountId(accountId);
        client.setActive(true);
        QTRY_VERIFY(client.notesAccess().value("enabled").toBool());
        service_.notesStatus = encoded({{accountId, QJsonObject{{"enabled", true}, {"revision", revision},
                                                                {"password", "PRIVATE_SENTINEL"}}}}).toUtf8();
        client.refresh();
        QTRY_VERIFY(client.notesAccess().isEmpty());
        client.setNotesEnabled(accountId, revision, false);
        QVERIFY(!client.savingNotesAccess());
        QVERIFY(client.available());
        QVERIFY(client.errorMessage().isEmpty());
        QVERIFY(service_.notesMutation.isEmpty());
        server_.unregisterObject(path + "/Notes");
    }
    void emailConsumerV6IsStrictProjectedAndDispatchesOnlyPolicy() {
        service_.current = v6Snapshot();
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available());
        QCOMPARE(client.serviceModelVersion(), 6);
        auto email = client.accounts().first().toMap().value(QStringLiteral("services"))
            .toMap().value(QStringLiteral("email")).toMap();
        QCOMPARE(email.value(QStringLiteral("activationState")).toString(), QStringLiteral("off"));
        QVERIFY(!email.value(QStringLiteral("backgroundEnabled")).toBool());
        for (const auto *key : {"consumerProfileId", "consumerAdapter",
                 "consumerBindingReceipt", "consumerGeneration"})
            QVERIFY(!email.contains(QString::fromLatin1(key)));
        QVERIFY(!QJsonDocument::fromVariant(client.accounts()).toJson().contains("PRIVATE_SENTINEL"));

        client.setEmailConsumerState(accountId, QStringLiteral("active"), true);
        QTRY_COMPARE(service_.methods, QStringList{QStringLiteral("SetEmailConsumerState")});
        QCOMPARE(service_.args.size(), 4);
        QCOMPARE(service_.args.at(1).toString(), accountId);
        QCOMPARE(service_.args.at(2).toString(), QStringLiteral("active"));
        QVERIFY(service_.args.at(3).toBool());
        QVERIFY(!QJsonDocument::fromVariant(service_.args).toJson().contains("PRIVATE_SENTINEL"));
        QVERIFY(service_.complete(server_)); QTRY_VERIFY(!client.busy());
        QVERIFY(client.notice().contains(QStringLiteral("No mailbox metadata is claimed")));

        service_.methods.clear();
        service_.current = v6Snapshot({v6EmailAccount(QStringLiteral("active"), true)});
        QVERIFY(service_.publish(server_));
        QTRY_COMPARE(client.accounts().first().toMap().value(QStringLiteral("services"))
            .toMap().value(QStringLiteral("email")).toMap()
            .value(QStringLiteral("activationState")).toString(), QStringLiteral("active"));
        client.setEmailConsumerState(accountId, QStringLiteral("paused"), false);
        QTRY_COMPARE(service_.methods, QStringList{QStringLiteral("SetEmailConsumerState")});
        QCOMPARE(service_.args.at(2).toString(), QStringLiteral("paused"));
        QVERIFY(!service_.args.at(3).toBool());
        QVERIFY(service_.complete(server_)); QTRY_VERIFY(!client.busy());

        service_.methods.clear();
        service_.current = v6Snapshot({v6EmailAccount(QStringLiteral("pause-unconfirmed"))});
        QVERIFY(service_.publish(server_));
        QTRY_COMPARE(client.accounts().first().toMap().value(QStringLiteral("services"))
            .toMap().value(QStringLiteral("email")).toMap()
            .value(QStringLiteral("activationState")).toString(),
            QStringLiteral("pause-unconfirmed"));
        client.setEmailConsumerState(accountId, QStringLiteral("paused"), false);
        QTRY_COMPARE(service_.methods, QStringList{QStringLiteral("SetEmailConsumerState")});
        QCOMPARE(service_.args.at(2).toString(), QStringLiteral("paused"));
        QVERIFY(service_.complete(server_, QStringLiteral("pause-unconfirmed")));
        QTRY_VERIFY(!client.busy());
        QVERIFY(client.errorMessage().contains(QStringLiteral("fail-closed")));
        QVERIFY(client.errorMessage().contains(QStringLiteral("Retry")));

        service_.current = v6Snapshot({v6EmailAccount(QStringLiteral("off-retained"))});
        QVERIFY(service_.publish(server_));
        QTRY_COMPARE(client.accounts().first().toMap().value(QStringLiteral("services"))
            .toMap().value(QStringLiteral("email")).toMap()
            .value(QStringLiteral("activationState")).toString(),
            QStringLiteral("off-retained"));
        email = client.accounts().first().toMap().value(QStringLiteral("services"))
            .toMap().value(QStringLiteral("email")).toMap();
        QVERIFY(email.value(QStringLiteral("retainedProfile")).toBool());
        QVERIFY(!email.value(QStringLiteral("consumerEnabled")).toBool());
        QCOMPARE(email.value(QStringLiteral("consumerState")).toString(),
                 QStringLiteral("off"));
        const auto qmlProjection = QJsonDocument::fromVariant(client.accounts()).toJson();
        QVERIFY(!qmlProjection.contains("17456540-b371-42ee-904c-247b123e96ee"));
        QVERIFY(!qmlProjection.contains("65ccf062-d5c2-4f4b-b53e-3bd10ce7c903"));

        service_.methods.clear();
        client.setEmailConsumerState(accountId, QStringLiteral("off"), false);
        QTRY_COMPARE(service_.methods,
                     QStringList{QStringLiteral("SetEmailConsumerState")});
        QVERIFY(service_.complete(server_, QStringLiteral("emaild-work-retained")));
        QTRY_VERIFY(!client.busy());
        QVERIFY(client.errorMessage().isEmpty());
        QVERIFY(client.notice().contains(QStringLiteral("protected local")));
        QVERIFY(client.notice().contains(QStringLiteral("cannot be disconnected")));

        const auto retained = client.accounts();
        auto malformed = v6EmailAccount(QStringLiteral("active"), true);
        auto services = malformed.value(QStringLiteral("services")).toObject();
        auto malformedEmail = services.value(QStringLiteral("email")).toObject();
        malformedEmail.insert(QStringLiteral("consumerBindingReceipt"),
                              QStringLiteral("PRIVATE_SENTINEL"));
        services.insert(QStringLiteral("email"), malformedEmail);
        malformed.insert(QStringLiteral("services"), services);
        service_.current = v6Snapshot({malformed});
        QVERIFY(service_.publish(server_));
        QTRY_VERIFY(!client.available());
        QCOMPARE(client.accounts(), retained);
        QVERIFY(!client.errorMessage().contains(QStringLiteral("PRIVATE_SENTINEL")));
    }
    void typedServiceErrorCodesUseClosedVocabulary_data() {
        QTest::addColumn<QString>("field");
        QTest::addColumn<QString>("code");
        for (const auto &code : QStringList{"", "offline", "vault-locked", "reconnect-required", "storage-error"})
            QTest::newRow(qPrintable(QStringLiteral("connection-%1").arg(code.isEmpty() ? "empty" : code)))
                << QStringLiteral("connectionErrorCode") << code;
        for (const auto &code : QStringList{"", "offline", "backend-unavailable", "vault-locked",
                 "binding-changed", "reconnect-required", "pause-unconfirmed", "storage-error"})
            QTest::newRow(qPrintable(QStringLiteral("consumer-%1").arg(code.isEmpty() ? "empty" : code)))
                << QStringLiteral("consumerErrorCode") << code;
    }
    void typedServiceErrorCodesUseClosedVocabulary() {
        QFETCH(QString, field);
        QFETCH(QString, code);
        auto row = accountWithServices();
        auto services = row.value("services").toObject();
        auto calendar = services.value("calendar").toObject();
        calendar.insert(field, code);
        services.insert("calendar", calendar);
        row.insert("services", services);
        service_.current = serviceSnapshot({row});

        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available());
        const auto projected = client.accounts().first().toMap().value("services").toMap()
            .value("calendar").toMap();
        QCOMPARE(projected.value(field).toString(), code);
    }
    void maximumNormalizedRegistryProjectionFitsTheBoundedEnvelope() {
        QJsonArray rows;
        for (int accountIndex = 0; accountIndex < 32; ++accountIndex) {
            const auto id = QUuid::createUuid().toString(QUuid::WithoutBraces);
            const auto server = QStringLiteral("https://dav%1.example.test").arg(accountIndex);
            const auto principal = server + QStringLiteral("/principals/person/");
            const auto home = server + QStringLiteral("/calendars/person/");
            QJsonArray calendars;
            for (int calendarIndex = 0; calendarIndex < 8; ++calendarIndex) {
                calendars.append(QJsonObject{
                    {"url", home + QString::number(calendarIndex) + u'/' + QString(1710, u'a')},
                    {"displayName", QString(80, u'x')}});
            }
            auto calendarService = serviceState("available", "implemented", "ready");
            calendarService.insert("authorization", "authorized");
            calendarService.insert("lastValidated", "2026-09-20T12:00:00.000Z");
            auto row = QJsonObject{{"id", id}, {"provider", "caldav"}, {"server", server},
                {"identity", principal}, {"displayName", "Example User"}, {"status", "saved"},
                {"lastChecked", "2026-09-20T12:00:00.000Z"}, {"busy", false},
                {"removalPending", false}, {"calendarOnly", true}, {"calendarStatus", "saved"},
                {"calendar", QJsonObject{{"server", server}, {"principal", principal}, {"home", home},
                    {"lastChecked", "2026-09-20T12:00:00.000Z"}, {"calendars", calendars}}},
                {"services", QJsonObject{{"calendar", calendarService},
                    {"email", serviceState("not-offered")}, {"files", serviceState("not-offered")}}}};
            rows.append(row);
        }
        service_.current = serviceSnapshot(rows);
        QVERIFY(service_.current.toUtf8().size() > 512 * 1024);
        QVERIFY(service_.current.toUtf8().size() < 1024 * 1024);

        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true);
        QTRY_VERIFY(client.available());
        QCOMPARE(client.serviceModelVersion(), 1);
        QCOMPARE(client.accounts().size(), 32);
        const auto retained = client.accounts();

        auto oversized = QJsonDocument::fromJson(service_.current.toUtf8()).object();
        oversized.insert("ignoredPadding", QString(3 * 1024 * 1024, u'x'));
        service_.current = encoded(oversized);
        QVERIFY(service_.current.toUtf8().size() > 3 * 1024 * 1024);
        QVERIFY(service_.publish(server_));
        QTRY_VERIFY(!client.available());
        QCOMPARE(client.accounts(), retained);
    }
    void malformedTypedServiceFieldRetainsLastGoodSnapshot_data() {
        QTest::addColumn<QString>("field"); QTest::addColumn<QJsonValue>("value");
        QTest::newRow("capability-enum") << QString("providerCapability") << QJsonValue("maybe");
        QTest::newRow("capability-type") << QString("providerCapability") << QJsonValue(true);
        QTest::newRow("implementation-enum") << QString("implementation") << QJsonValue("planned");
        QTest::newRow("readiness-enum") << QString("readiness") << QJsonValue("almost-ready");
        QTest::newRow("authorization-enum") << QString("authorization") << QJsonValue("has-token");
        QTest::newRow("validation-enum") << QString("validation") << QJsonValue("healthy");
        QTest::newRow("last-validated-type") << QString("lastValidated") << QJsonValue(42);
        QTest::newRow("last-validated-value") << QString("lastValidated") << QJsonValue("yesterday");
        QTest::newRow("connection-error-type") << QString("connectionErrorCode") << QJsonValue(false);
        QTest::newRow("connection-error-value") << QString("connectionErrorCode") << QJsonValue("PRIVATE_SENTINEL");
        QTest::newRow("consumer-enabled-type") << QString("consumerEnabled") << QJsonValue("false");
        QTest::newRow("consumer-state-enum") << QString("consumerState") << QJsonValue("synchronizing");
        QTest::newRow("sync-health-enum") << QString("syncHealth") << QJsonValue("perfect");
        QTest::newRow("consumer-error-type") << QString("consumerErrorCode") << QJsonValue(QJsonObject{});
        QTest::newRow("consumer-error-value") << QString("consumerErrorCode") << QJsonValue("PRIVATE_SENTINEL");
        QTest::newRow("missing-known-field") << QString("authorization") << QJsonValue(QJsonValue::Undefined);
    }
    void malformedTypedServiceFieldRetainsLastGoodSnapshot() {
        QFETCH(QString, field); QFETCH(QJsonValue, value);
        service_.current = serviceSnapshot();
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available());
        QCOMPARE(client.serviceModelVersion(), 1);
        const auto retained = client.accounts();
        auto object = QJsonDocument::fromJson(service_.current.toUtf8()).object();
        auto rows = object.value("accounts").toArray(); auto row = rows.first().toObject();
        auto services = row.value("services").toObject(); auto calendar = services.value("calendar").toObject();
        if (value.isUndefined()) calendar.remove(field); else calendar.insert(field, value);
        services.insert("calendar", calendar); row.insert("services", services); rows.replace(0, row); object.insert("accounts", rows);
        service_.current = encoded(object); QVERIFY(service_.publish(server_));
        QTRY_VERIFY(!client.available());
        QCOMPARE(client.serviceModelVersion(), 1);
        QCOMPARE(client.accounts(), retained);
        QVERIFY(service_.methods.isEmpty()); QVERIFY(opened_.isEmpty());
    }
    void malformedServiceModelEnvelopeRetainsLastGoodSnapshot_data() {
        QTest::addColumn<QString>("kind");
        for (const auto *kind : {"version-type", "version-value", "services-type", "missing-calendar", "missing-email", "missing-files"})
            QTest::newRow(kind) << QString::fromLatin1(kind);
    }
    void malformedServiceModelEnvelopeRetainsLastGoodSnapshot() {
        QFETCH(QString, kind);
        service_.current = serviceSnapshot();
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available());
        const auto retained = client.accounts();
        auto object = QJsonDocument::fromJson(service_.current.toUtf8()).object();
        if (kind == "version-type") object.insert("serviceModelVersion", "1");
        else if (kind == "version-value") object.insert("serviceModelVersion", 3);
        else {
            auto rows = object.value("accounts").toArray(); auto row = rows.first().toObject();
            if (kind == "services-type") row.insert("services", QJsonArray{});
            else {
                auto services = row.value("services").toObject();
                services.remove(kind.mid(QString("missing-").size())); row.insert("services", services);
            }
            rows.replace(0, row); object.insert("accounts", rows);
        }
        service_.current = encoded(object); QVERIFY(service_.publish(server_));
        QTRY_VERIFY(!client.available());
        QCOMPARE(client.serviceModelVersion(), 1);
        QCOMPARE(client.accounts(), retained);
    }
    void serviceModelV2ProjectsMailAndFilesWithoutSecrets() {
        service_.current = v2Snapshot();
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available());
        QCOMPARE(client.serviceModelVersion(), 2);
        const auto projected = client.accounts().first().toMap();
        const auto email = projected.value("email").toMap();
        QCOMPARE(email.size(), 3);
        QCOMPARE(email.value("incoming").toMap().value("protocol").toString(), QString("imap"));
        QCOMPARE(email.value("incoming").toMap().value("port").toInt(), 993);
        QCOMPARE(email.value("outgoing").toMap().value("host").toString(), QString("smtp.mailbox.org"));
        QVERIFY(!email.value("incoming").toMap().contains("password"));
        QVERIFY(!email.value("outgoing").toMap().contains("token"));
        const auto files = projected.value("files").toMap();
        QCOMPARE(files.size(), 8);
        QCOMPARE(files.value("root").toString(),
            QString("https://dav.mailbox.org/servlet/webdav.infostore/Userstore/"));
        QCOMPARE(files.value("quotaAvailableBytes").toString(), QString{});
        QCOMPARE(files.value("quotaUsedBytes").toString(), QString("18446744073709551615"));
        QVERIFY(!files.contains("appPassword"));
        const auto services = projected.value("services").toMap();
        for (const auto &serviceName : {QStringLiteral("email"), QStringLiteral("files")}) {
            const auto service = services.value(serviceName).toMap();
            QVERIFY(!service.value("consumerEnabled").toBool());
            QCOMPARE(service.value("consumerState").toString(), QString("off"));
            QCOMPARE(service.value("syncHealth").toString(), QString("not-running"));
        }
        const auto serialized = QJsonDocument::fromVariant(client.accounts()).toJson();
        QVERIFY(!serialized.contains("PRIVATE_SENTINEL"));
        QVERIFY(service_.methods.isEmpty()); QVERIFY(opened_.isEmpty());
    }
    void serviceModelV2AcceptsTheClosedConnectionErrorVocabulary() {
        service_.current = v2Snapshot();
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available());
        for (const auto &code : QStringList{"dependency-unavailable", "tls-error", "starttls-unavailable",
                 "authentication-rejected", "authentication-method-unavailable", "protocol-error", "timed-out",
                 "credentials-rejected", "access-denied", "discovery-unavailable", "network", "tls",
                 "invalid-response", "unsafe-endpoint", "server-unavailable", "invalid-credentials",
                 "invalid-server", "credentials-missing", "cleanup-required", "vault-unavailable",
                 "vault-cancelled", "vault-error", "invalid-request", "cancelled"}) {
            auto object = QJsonDocument::fromJson(v2Snapshot().toUtf8()).object();
            auto rows = object.value("accounts").toArray();
            auto row = rows.first().toObject();
            auto services = row.value("services").toObject();
            auto email = services.value("email").toObject();
            email.insert("connectionErrorCode", code);
            services.insert("email", email); row.insert("services", services);
            rows.replace(0, row); object.insert("accounts", rows);
            service_.current = encoded(object); QVERIFY(service_.publish(server_));
            QTRY_COMPARE(client.accounts().first().toMap().value("services").toMap()
                .value("email").toMap().value("connectionErrorCode").toString(), code);
            QVERIFY(client.available());
        }
    }
    void serviceModelV2AddsOnlyTheApprovedProviderIdentities() {
        service_.current = v2Snapshot({v2Account("synology")});
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available());
        for (const auto &provider : QStringList{"synology", "custom", "webdav"}) {
            auto row = v2Account(provider);
            if (provider == "webdav") row.insert("email", QJsonValue(QJsonValue::Null));
            service_.current = v2Snapshot({row});
            QVERIFY(service_.publish(server_));
            QTRY_COMPARE(client.accounts().first().toMap().value("provider").toString(), provider);
            QVERIFY(!client.accounts().first().toMap().value("files").toMap().isEmpty());
        }
        const auto retained = client.accounts();
        auto row = v2Account("synology", false);
        row.insert("calendarOnly", true);
        service_.current = v2Snapshot({row}); QVERIFY(service_.publish(server_));
        QTRY_VERIFY(!client.available());
        QCOMPARE(client.accounts(), retained);
    }
    void malformedServiceModelV2ConnectionRetainsLastGoodSnapshot() {
        service_.current = v2Snapshot();
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available());
        const auto retained = client.accounts();
        for (const auto &kind : QStringList{"missing-email", "missing-files", "email-protocol", "email-host",
                 "email-port-zero", "email-port-fraction", "email-security", "email-authentication",
                 "email-login-control", "email-time", "files-http", "files-credentials", "files-oversized",
                 "files-quota-number", "files-quota-overflow", "files-quota-leading-zero",
                 "files-quota-missing", "files-method-order", "files-method-unknown", "files-compliance-control", "files-time",
                 "email-consumer-enabled", "files-consumer-state", "empty-service-primary",
                 "nextcloud-files-login-mismatch", "calendar-probe-error", "legacy-email-probe-error"}) {
            if (!client.available()) {
                service_.current = v2Snapshot(); QVERIFY(service_.publish(server_));
                QTRY_VERIFY(client.available());
            }
            auto object = QJsonDocument::fromJson(v2Snapshot().toUtf8()).object();
            auto rows = object.value("accounts").toArray();
            auto row = rows.first().toObject();
            if (kind == "legacy-email-probe-error") {
                object = QJsonDocument::fromJson(serviceSnapshot().toUtf8()).object();
                rows = object.value("accounts").toArray();
                row = rows.first().toObject();
                auto services = row.value("services").toObject();
                auto email = services.value("email").toObject();
                email.insert("connectionErrorCode", "unsafe-endpoint");
                services.insert("email", email);
                row.insert("services", services);
            } else if (kind == "calendar-probe-error") {
                auto services = row.value("services").toObject();
                auto calendar = services.value("calendar").toObject();
                calendar.insert("connectionErrorCode", "protocol-error");
                services.insert("calendar", calendar);
                row.insert("services", services);
            } else if (kind == "empty-service-primary") {
                row.insert("email", QJsonValue(QJsonValue::Null));
                row.insert("files", QJsonValue(QJsonValue::Null));
            } else if (kind == "nextcloud-files-login-mismatch") {
                row = v2Account("nextcloud");
                auto files = row.value("files").toObject();
                files.insert("loginName", "another-person");
                row.insert("files", files);
            } else if (kind == "missing-email" || kind == "missing-files") {
                row.remove(kind.mid(QStringLiteral("missing-").size()));
            } else if (kind.startsWith("email-consumer") || kind.startsWith("files-consumer")) {
                auto services = row.value("services").toObject();
                const auto serviceName = kind.startsWith("email") ? QStringLiteral("email") : QStringLiteral("files");
                auto service = services.value(serviceName).toObject();
                if (kind == "email-consumer-enabled") service.insert("consumerEnabled", true);
                else service.insert("consumerState", "active");
                services.insert(serviceName, service);
                row.insert("services", services);
            } else if (kind.startsWith("email-")) {
                auto email = row.value("email").toObject();
                auto incoming = email.value("incoming").toObject();
                if (kind == "email-protocol") incoming.insert("protocol", "pop3");
                else if (kind == "email-host") incoming.insert("host", QString(254, u'a'));
                else if (kind == "email-port-zero") incoming.insert("port", 0);
                else if (kind == "email-port-fraction") incoming.insert("port", 993.5);
                else if (kind == "email-security") incoming.insert("security", "none");
                else if (kind == "email-authentication") incoming.insert("authentication", "oauth2");
                else if (kind == "email-login-control") incoming.insert("loginName", "person\nsecret");
                else if (kind == "email-time") email.insert("lastChecked", "yesterday");
                email.insert("incoming", incoming);
                row.insert("email", email);
            } else {
                auto files = row.value("files").toObject();
                if (kind == "files-http") files.insert("root", "http://dav.mailbox.org/");
                else if (kind == "files-credentials") files.insert("root", "https://user:secret@dav.mailbox.org/");
                else if (kind == "files-oversized") files.insert("root", "https://dav.example.test/" + QString(4096, u'a'));
                else if (kind == "files-quota-number") files.insert("quotaAvailableBytes", 42);
                else if (kind == "files-quota-overflow") files.insert("quotaAvailableBytes", "18446744073709551616");
                else if (kind == "files-quota-leading-zero") files.insert("quotaAvailableBytes", "01");
                else if (kind == "files-quota-missing") files.remove("quotaAvailableBytes");
                else if (kind == "files-method-order") files.insert("methods", QJsonArray{"PROPFIND", "GET"});
                else if (kind == "files-method-unknown") files.insert("methods", QJsonArray{"CONNECT"});
                else if (kind == "files-compliance-control") files.insert("davCompliance", QJsonArray{"1\nsecret"});
                else if (kind == "files-time") files.insert("lastChecked", "tomorrow");
                row.insert("files", files);
            }
            rows.replace(0, row); object.insert("accounts", rows);
            service_.current = encoded(object); QVERIFY(service_.publish(server_));
            QTRY_VERIFY(!client.available());
            QCOMPARE(client.serviceModelVersion(), 2);
            QCOMPARE(client.accounts(), retained);
            QVERIFY2(!client.errorMessage().contains("secret", Qt::CaseInsensitive), qPrintable(kind));
        }
        QVERIFY(service_.methods.isEmpty()); QVERIFY(opened_.isEmpty());
    }
    void mailPasswordDispatchIsTypedSecretSafeAndOwnerBound() {
        service_.current = v2Snapshot({});
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available());
        client.beginMailPassword({}, "icloud", "imap.mail.me.com", 993, "implicit-tls",
            "person@example.test", "INCOMING_PRIVATE_SENTINEL", "smtp.mail.me.com", 587,
            "starttls-required", "person@example.test", "OUTGOING_PRIVATE_SENTINEL");
        QTRY_COMPARE(service_.methods, QStringList{"BeginMailPassword"});
        QCOMPARE(service_.args.mid(1), QVariantList({QString{}, QString("icloud"), QString("imap.mail.me.com"),
            993, QString("implicit-tls"), QString("person@example.test"), QString("INCOMING_PRIVATE_SENTINEL"),
            QString("smtp.mail.me.com"), 587, QString("starttls-required"),
            QString("person@example.test"), QString("OUTGOING_PRIVATE_SENTINEL")}));
        QVERIFY(service_.complete(bus_)); QTest::qWait(20);
        QVERIFY(client.busy()); QVERIFY(client.notice().isEmpty());
        QVERIFY(service_.complete(server_)); QTRY_VERIFY(!client.busy());
        QVERIFY(client.notice().contains("no mailbox metadata or messages were downloaded"));
        QVERIFY(!client.notice().contains("SENTINEL"));
        QVERIFY(!client.errorMessage().contains("SENTINEL"));
    }
    void mailPasswordValidationRejectsUnsafeOrMismatchedRequests() {
        service_.current = v2Snapshot({});
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available());
        client.beginMailPassword({}, "nextcloud", "imap.example.test", 993, "implicit-tls", "user", "secret",
            "smtp.example.test", 587, "starttls-required", "user", "secret");
        client.beginMailPassword({}, "icloud", "imap.mail.me.com", 0, "implicit-tls", "user", "secret",
            "smtp.mail.me.com", 587, "starttls-required", "user", "secret");
        client.beginMailPassword({}, "icloud", "user@imap.mail.me.com", 993, "implicit-tls", "user", "secret",
            "smtp.mail.me.com", 587, "starttls-required", "user", "secret");
        client.beginMailPassword({}, "icloud", "imap.mail.me.com", 993, "none", "user", "secret",
            "smtp.mail.me.com", 587, "starttls-required", "user", "secret");
        client.beginMailPassword({}, "icloud", "imap.mail.me.com", 993, "implicit-tls", "user:secret", "secret",
            "smtp.mail.me.com", 587, "starttls-required", "user", "secret");
        client.beginMailPassword({}, "icloud", "imap.mail.me.com", 993, "implicit-tls", "user", "secret",
            "smtp.mail.me.com", 465, "implicit-tls", "user", "secret");
        QTest::qWait(20); QVERIFY(service_.methods.isEmpty());

        service_.current = v2Snapshot({v2Account("nextcloud", false)}); QVERIFY(service_.publish(server_));
        QTRY_COMPARE(client.accounts().size(), 1);
        QTRY_COMPARE(client.accounts().first().toMap().value("provider").toString(), QString("nextcloud"));
        client.beginMailPassword(accountId, "nextcloud", "imap.example.test", 993, "implicit-tls",
            "person@example.test", "INCOMING_PRIVATE_SENTINEL", "smtp.example.test", 587,
            "starttls-required", "person@example.test", "OUTGOING_PRIVATE_SENTINEL");
        QTRY_COMPARE(service_.methods, QStringList{"BeginMailPassword"});
        QCOMPARE(service_.args.at(1).toString(), accountId);
        QCOMPARE(service_.args.at(2).toString(), QString("nextcloud"));
        QVERIFY(service_.complete(server_)); QTRY_VERIFY(!client.busy());
    }
    void filesConnectionDispatchNormalizesEndpointsAndRejectsUnsafeInput() {
        service_.current = v2Snapshot({});
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available());
        for (const auto &endpoint : {QString("http://dav.example.test/root"),
                 QString("https://user:secret@dav.example.test/root"),
                 QString("https://dav.example.test/root?token=secret"),
                 QString("https://dav.example.test/root%2fsecret"),
                 QString("https://dav.example.test/") + QString(4096, u'a')})
            client.connectFiles({}, "custom", endpoint, "person@example.test", "PRIVATE_SENTINEL");
        client.connectFiles({}, "custom", "https://dav.example.test/root", "person:secret", "PRIVATE_SENTINEL");
        client.connectFiles({}, "nextcloud", {}, {}, {});
        QTest::qWait(20); QVERIFY(service_.methods.isEmpty());

        client.connectFiles({}, "custom", "https://DAV.example.test/root", "person@example.test", "PRIVATE_SENTINEL");
        QTRY_COMPARE(service_.methods, QStringList{"ConnectFiles"});
        QCOMPARE(service_.args.mid(1), QVariantList({QString{}, QString("webdav"),
            QString("https://dav.example.test/root/"), QString("person@example.test"), QString("PRIVATE_SENTINEL")}));
        QVERIFY(service_.complete(server_)); QTRY_VERIFY(!client.busy());
        QVERIFY(client.notice().contains("No files were listed"));
        QVERIFY(!client.notice().contains("PRIVATE_SENTINEL"));

        client.connectFiles({}, "mailbox", {}, "person@example.test", "PRIVATE_SENTINEL");
        QTRY_COMPARE(service_.methods.size(), 2);
        QCOMPARE(service_.args.mid(1), QVariantList({QString{}, QString("mailbox"), QString{},
            QString("person@example.test"), QString("PRIVATE_SENTINEL")}));
        QVERIFY(service_.complete(server_)); QTRY_VERIFY(!client.busy());

        service_.current = v2Snapshot({v2Account("nextcloud", false)}); QVERIFY(service_.publish(server_));
        QTRY_COMPARE(client.accounts().size(), 1);
        QTRY_COMPARE(client.accounts().first().toMap().value("provider").toString(), QString("nextcloud"));
        client.connectFiles(accountId, "nextcloud", {}, {}, {});
        QTRY_COMPARE(service_.methods.size(), 3);
        QCOMPARE(service_.args.mid(1), QVariantList({accountId, QString("nextcloud"), QString{}, QString{}, QString{}}));
        QVERIFY(service_.complete(server_)); QTRY_VERIFY(!client.busy());
    }
    void serviceConnectionChecksAndDisconnectsUseSavedState() {
        service_.current = v2Snapshot();
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available());
        client.checkEmail(accountId); QTRY_COMPARE(service_.methods, QStringList{"CheckEmail"});
        QCOMPARE(service_.args.mid(1), QVariantList({accountId}));
        QVERIFY(service_.complete(server_)); QTRY_VERIFY(!client.busy());
        QVERIFY(client.notice().contains("No messages were downloaded"));

        client.checkFiles(accountId); QTRY_COMPARE(service_.methods.size(), 2);
        QCOMPARE(service_.args.mid(1), QVariantList({accountId}));
        QVERIFY(service_.complete(server_)); QTRY_VERIFY(!client.busy());
        QVERIFY(client.notice().contains("No files were listed"));

        client.disconnectEmail(accountId); QTRY_COMPARE(service_.methods.size(), 3);
        QCOMPARE(service_.methods.last(), QString("DisconnectEmail"));
        client.cancel(); client.setActive(false); QTest::qWait(20);
        QVERIFY(!service_.methods.contains("Cancel")); QVERIFY(client.busy());
        QVERIFY(service_.complete(server_)); QTRY_VERIFY(!client.busy());
        QVERIFY(client.notice().contains("No messages or provider data were deleted"));

        client.setActive(true); QTRY_VERIFY(client.available());
        client.disconnectFiles(accountId); QTRY_COMPARE(service_.methods.last(), QString("DisconnectFiles"));
        const auto calls = service_.snapshotCalls;
        auto *deadline = client.findChild<QTimer *>("accountOperationDeadline");
        QVERIFY(deadline); QVERIFY(QMetaObject::invokeMethod(deadline, "timeout", Qt::DirectConnection));
        QTRY_VERIFY(service_.snapshotCalls > calls); QTRY_VERIFY(!client.busy());
        QVERIFY(client.errorMessage().contains("not cancelled"));
        QVERIFY(!service_.methods.contains("Cancel"));
        QVERIFY(service_.complete(server_)); QTest::qWait(20);
        QVERIFY(client.notice().isEmpty());
    }
    void serviceProbeErrorsAreSpecificAndSecretFree() {
        service_.current = v2Snapshot({});
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available());
        const QList<QPair<QString, QString>> cases{
            {"starttls-unavailable", "STARTTLS"},
            {"authentication-method-unavailable", "password authentication"},
            {"authentication-rejected", "app password"},
            {"protocol-error", "protocol response"},
            {"tls", "certificate"},
            {"unsafe-endpoint", "unsafe sign-in endpoint"},
            {"discovery-unavailable", "service collection"},
            {"invalid-response", "server response"}};
        for (const auto &[code, expected] : cases) {
            client.beginMailPassword({}, "icloud", "imap.mail.me.com", 993, "implicit-tls",
                "person@example.test", "PRIVATE_SENTINEL", "smtp.mail.me.com", 587,
                "starttls-required", "person@example.test", "PRIVATE_SENTINEL");
            QTRY_VERIFY(!service_.requestId.isEmpty());
            QVERIFY(service_.complete(server_, code)); QTRY_VERIFY(!client.busy());
            QVERIFY2(client.errorMessage().contains(expected, Qt::CaseInsensitive),
                qPrintable(client.errorMessage()));
            QVERIFY(!client.errorMessage().contains("PRIVATE_SENTINEL"));
            QVERIFY(client.notice().isEmpty());
            service_.requestId.clear();
        }
    }
    void sharingProjectionIsBoundedNativeOnlyAndSecretFree() {
        service_.current = encoded(sharedSnapshot());
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.calendarSharingAvailable());
        QCOMPARE(client.calendarSources().size(), 1);
        const auto source = client.calendarSources().first().toMap();
        QCOMPARE(source.value("sourceId"), sharedSource().value("sourceUid").toVariant());
        QCOMPARE(source.value("uri"), sharedSource().value("url").toVariant());
        QCOMPARE(source.value("status").toString(), QString("online"));
        QVERIFY(!QJsonDocument::fromVariant(client.calendarSources()).toJson().contains("PRIVATE_SENTINEL"));
        QVERIFY(!QJsonDocument::fromVariant(client.accounts()).toJson().contains("PRIVATE_SENTINEL"));
        QVERIFY(client.metaObject()->indexOfProperty("calendarSources") == -1);
        QVERIFY(service_.methods.isEmpty()); QVERIFY(opened_.isEmpty());
        QVERIFY(server_.unregisterService(name)); QTRY_VERIFY(!client.available());
        QVERIFY(!client.calendarSharingAvailable());
        QCOMPARE(client.calendarSources().size(), 1); // Retained, but no longer authoritative.
    }
    void failClosedSharingUnavailableSnapshotIsAcceptedAndMalformedFollowupRetainsIt() {
        auto row = calendarAccount();
        row.insert("calendarSharing", QJsonObject{{"enabled", true}, {"status", "unavailable"},
            {"errorCode", "storage-error"}});
        auto calendar = serviceState("available", "implemented", "ready");
        calendar.insert("authorization", "authorized");
        calendar.insert("validation", "blocked");
        calendar.insert("connectionErrorCode", "storage-error");
        calendar.insert("consumerEnabled", true);
        calendar.insert("consumerState", "unavailable");
        calendar.insert("syncHealth", "blocked");
        calendar.insert("consumerErrorCode", "storage-error");
        row.insert("services", QJsonObject{{"calendar", calendar},
            {"email", serviceState("available")}, {"files", serviceState("conditional")}});
        auto object = QJsonDocument::fromJson(calendarSnapshot({row}).toUtf8()).object();
        object.insert("serviceModelVersion", 1);
        object.insert("calendarSharingAvailable", false);
        service_.current = encoded(object);

        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available());
        QVERIFY(!client.calendarSharingAvailable());
        const auto projected = client.accounts().first().toMap();
        QCOMPARE(projected.value("calendarSharing").toMap().value("status").toString(),
            QString("unavailable"));
        QCOMPARE(projected.value("services").toMap().value("calendar").toMap()
            .value("consumerState").toString(), QString("unavailable"));
        const auto retained = client.accounts();

        row.insert("calendarSharing", QJsonObject{{"enabled", true}, {"status", "unexpected"},
            {"errorCode", "storage-error"}});
        object.insert("accounts", QJsonArray{row});
        service_.current = encoded(object); QVERIFY(service_.publish(server_));
        QTRY_VERIFY(!client.available());
        QCOMPARE(client.accounts(), retained);
        QVERIFY(service_.methods.isEmpty()); QVERIFY(opened_.isEmpty());
    }
    void sharingUsesExactAccountAndIsNotCancelledByPageClosure() {
        service_.current = encoded(sharedSnapshot());
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.calendarSharingAvailable());
        client.setCalendarSharing(accountId, false);
        QTRY_COMPARE(service_.methods, QStringList{"SetCalendarSharing"});
        QCOMPARE(service_.args.mid(1), QVariantList({accountId, false}));
        client.cancel(); client.setActive(false);
        QTest::qWait(20); QCOMPARE(service_.methods.size(), 1);
        QVERIFY(service_.complete(server_)); QTRY_VERIFY(!client.busy());
        QVERIFY(client.notice().contains("paused")); QVERIFY(client.notice().contains("offline changes"));
        QVERIFY(!client.notice().contains("uploaded")); QVERIFY(opened_.isEmpty());
    }
    void sharingRefusesIdentityOnlyAndOldServiceButAllowsPauseRetry() {
        service_.current = calendarSnapshot();
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available());
        QVERIFY(!client.calendarSharingAvailable());
        client.setCalendarSharing(accountId, true); QTest::qWait(20); QVERIFY(service_.methods.isEmpty());
        auto object = sharedSnapshot(); object.insert("calendarSharingAvailable", false);
        service_.current = encoded(object); QVERIFY(service_.publish(server_));
        QTRY_COMPARE(client.calendarSources().size(), 1);
        client.setCalendarSharing(accountId, false); QTRY_COMPARE(service_.methods, QStringList{"SetCalendarSharing"});
        QVERIFY(service_.complete(server_, "pause-unconfirmed")); QTRY_VERIFY(!client.busy());
        QVERIFY(client.errorMessage().contains("not confirmed")); QVERIFY(client.notice().isEmpty());
        object = QJsonDocument::fromJson(googleSnapshot().toUtf8()).object();
        object.insert("calendarSharingAvailable", true);
        service_.current = encoded(object); QVERIFY(service_.publish(server_));
        QTRY_VERIFY(client.calendarSources().isEmpty());
        client.setCalendarSharing(accountId, true); QTest::qWait(20); QCOMPARE(service_.methods.size(), 1);
    }
    void sharingTimeoutReconcilesWithoutCancellingSavedPolicy() {
        service_.current = encoded(sharedSnapshot());
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.calendarSharingAvailable());
        client.setCalendarSharing(accountId, false); QTRY_COMPARE(service_.methods, QStringList{"SetCalendarSharing"});
        const auto calls = service_.snapshotCalls;
        auto *deadline = client.findChild<QTimer *>("accountOperationDeadline");
        QVERIFY(deadline); QVERIFY(QMetaObject::invokeMethod(deadline, "timeout", Qt::DirectConnection));
        QTRY_VERIFY(service_.snapshotCalls > calls); QTRY_VERIFY(!client.busy());
        QVERIFY(client.errorMessage().contains("not cancelled"));
        QVERIFY(!service_.methods.contains("Cancel"));
        // Late completion cannot turn an unconfirmed result into a success
        // notification for a different subsequent request.
        QVERIFY(service_.complete(server_)); QTest::qWait(20);
        QVERIFY(client.notice().isEmpty());
        client.setCalendarSharing(accountId, false); QTRY_COMPARE(service_.methods.size(), 2);
        QVERIFY(service_.complete(server_)); QTRY_VERIFY(!client.busy());
        QVERIFY(client.notice().contains("paused"));
    }
    void retainedSourcesCanOutliveAnAccountButCannotBeUnboundActiveSources() {
        auto object = sharedSnapshot(); object.insert("accounts", QJsonArray{});
        auto source = sharedSource(); source.insert("retained", true);
        source.insert("syncState", "paused:98b4dc5a-fd48-493e-b756-31a6d92cbd87"); source.insert("status", "paused");
        object.insert("calendarSources", QJsonArray{source});
        service_.current = encoded(object);
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available());
        QVERIFY(client.accounts().isEmpty()); QCOMPARE(client.calendarSources().size(), 1);
        QCOMPARE(client.calendarSources().first().toMap().value("status").toString(), QString("paused"));
        source.insert("retained", false); object.insert("calendarSources", QJsonArray{source});
        service_.current = encoded(object); QVERIFY(service_.publish(server_));
        QTRY_VERIFY(!client.available()); QCOMPARE(client.calendarSources().size(), 1);
    }
    void malformedSharingSources_data() {
        QTest::addColumn<QString>("field"); QTest::addColumn<QJsonValue>("value");
        QTest::newRow("uid") << QString("sourceUid") << QJsonValue("foreign-source");
        QTest::newRow("unknown-account") << QString("accountId") << QJsonValue("56f1b1cf-26d8-49a4-a06b-dddc9e85d3bb");
        QTest::newRow("http") << QString("url") << QJsonValue("http://p12-caldav.icloud.com/home/user/personal/");
        QTest::newRow("changed-endpoint") << QString("url") << QJsonValue("https://p13-caldav.icloud.com/home/user/personal/");
        QTest::newRow("injected-login") << QString("loginName") << QJsonValue("person:password");
        QTest::newRow("invalid-token") << QString("syncState") << QJsonValue("active:bad");
        QTest::newRow("mismatched-receipt") << QString("status") << QJsonValue("paused");
        QTest::newRow("unknown-status") << QString("status") << QJsonValue("uploaded");
        QTest::newRow("account-only-unavailable-status") << QString("status") << QJsonValue("unavailable");
        QTest::newRow("retained-type") << QString("retained") << QJsonValue("true");
        QTest::newRow("unsupported-provider") << QString("provider") << QJsonValue("google");
        QTest::newRow("label-control") << QString("displayName") << QJsonValue("name\ncontrol");
    }
    void malformedSharingSources() {
        QFETCH(QString, field); QFETCH(QJsonValue, value);
        auto object = sharedSnapshot(); auto source = sharedSource(); source.insert(field, value);
        object.insert("calendarSources", QJsonArray{source}); service_.current = encoded(object);
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(!client.errorMessage().isEmpty());
        QVERIFY(!client.available()); QVERIFY(client.calendarSources().isEmpty()); QVERIFY(service_.methods.isEmpty());
    }
    void calendarProjectionAndLifecycle_data() {
        QTest::addColumn<QString>("provider");
        for (const auto *provider : {"icloud", "yahoo", "fastmail", "caldav"}) QTest::newRow(provider) << QString(provider);
    }
    void calendarProjectionAndLifecycle() {
        QFETCH(QString, provider);
        const auto row = calendarAccount(provider);
        service_.current = calendarSnapshot({row});
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.caldavAvailable());
        const auto projection = client.accounts().at(0).toMap();
        QVERIFY(projection.value("calendarOnly").toBool());
        QVERIFY(!QJsonDocument::fromVariant(client.accounts()).toJson().contains("PRIVATE_SENTINEL"));
        QCOMPARE(projection.value("calendar").toMap().value("calendars").toList().size(), 1);
        client.checkAccount(accountId); QTRY_COMPARE(service_.methods, QStringList{"CheckCalendars"});
        QVERIFY(service_.complete(server_)); QTRY_VERIFY(!client.busy());
        QVERIFY(client.notice().contains("Discovery alone does not enable event syncing"));
        const auto endpoint = provider == "caldav" ? row.value("server").toString() : QString{};
        client.beginCalDav(provider, endpoint, "person@example.test", "APP_PASSWORD_SENTINEL", accountId);
        QTRY_COMPARE(service_.methods.last(), QString("BeginCalDav"));
        QCOMPARE(service_.args.size(), 6); QCOMPARE(service_.args.at(1).toString(), provider);
        QCOMPARE(service_.args.at(4).toString(), QString("APP_PASSWORD_SENTINEL"));
        QCOMPARE(service_.args.at(5).toString(), accountId);
        QVERIFY(service_.authorize(server_, service_.requestId)); QTest::qWait(20); QVERIFY(opened_.isEmpty());
        client.cancel(); QTRY_VERIFY(!client.busy());
        QVERIFY(!client.notice().contains("browser")); QVERIFY(!client.errorMessage().contains("SENTINEL"));
        client.beginCalDav(provider, endpoint, "person@example.test", "APP_PASSWORD_SENTINEL", accountId);
        QTRY_COMPARE(service_.methods.last(), QString("BeginCalDav"));
        QVERIFY(service_.complete(server_, "identity-mismatch")); QTRY_VERIFY(!client.busy());
        QVERIFY(client.errorMessage().contains("different principal"));
        QVERIFY(client.errorMessage().contains("saved connection was retained"));
        client.removeAccount(accountId); QTRY_COMPARE(service_.methods.last(), QString("RemoveAccount"));
        QVERIFY(service_.complete(server_)); QTRY_VERIFY(!client.busy());
    }
    void malformedCalendarProjection_data() {
        QTest::addColumn<QString>("field"); QTest::addColumn<QJsonValue>("value");
        QTest::newRow("unsafe-server") << QString("server") << QJsonValue("https://evil.example.test");
        QTest::newRow("unsafe-principal") << QString("principal") << QJsonValue("https://p12-caldav.icloud.com.evil.test/user/");
        QTest::newRow("unsafe-home") << QString("home") << QJsonValue("http://p12-caldav.icloud.com/home/");
        QTest::newRow("traversal") << QString("home") << QJsonValue("https://p12-caldav.icloud.com/home/../other/");
        QTest::newRow("invalid-time") << QString("lastChecked") << QJsonValue("yesterday");
        QTest::newRow("collections-type") << QString("calendars") << QJsonValue("bad");
        QTest::newRow("collection-outside-home") << QString("calendars")
            << QJsonValue(QJsonArray{QJsonObject{{"url", "https://p12-caldav.icloud.com/other/"}, {"displayName", "Other"}}});
        QTest::newRow("state-type") << QString("calendarStatus") << QJsonValue(true);
        QTest::newRow("only-type") << QString("calendarOnly") << QJsonValue("true");
        QTest::newRow("availability-type") << QString("caldavAvailable") << QJsonValue("true");
    }
    void malformedCalendarProjection() {
        QFETCH(QString, field); QFETCH(QJsonValue, value);
        auto row = calendarAccount(); auto calendar = row.value("calendar").toObject();
        if (field == "calendarStatus" || field == "calendarOnly") row.insert(field, value);
        else { calendar.insert(field, value); row.insert("calendar", calendar); }
        auto object = QJsonDocument::fromJson(calendarSnapshot({row}).toUtf8()).object();
        if (field == "caldavAvailable") object.insert(field, value);
        service_.current = QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact));
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(!client.errorMessage().isEmpty());
        QVERIFY(!client.available()); QVERIFY(!client.caldavAvailable()); QVERIFY(service_.methods.isEmpty());
    }
    void calendarConnectionUsesExplicitAccountAndNoBrowser() {
        service_.current = calendarSnapshot({account()});
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.caldavAvailable());
        client.connectCalendars(accountId); QTRY_COMPARE(service_.methods, QStringList{"ConnectCalendars"});
        QCOMPARE(service_.args.mid(1), QVariantList({accountId, "", ""}));
        QVERIFY(service_.complete(server_)); QTRY_VERIFY(!client.busy());
        service_.current = calendarSnapshot({fastmailAccount()}); QVERIFY(service_.publish(server_));
        QTRY_COMPARE(client.accounts().at(0).toMap().value("provider").toString(), QString("fastmail"));
        client.connectCalendars(accountId); QTest::qWait(20); QCOMPARE(service_.methods.size(), 1);
        client.connectCalendars(accountId, "user@example.test", "APP_PASSWORD_SENTINEL");
        QTRY_COMPARE(service_.methods.size(), 2);
        QCOMPARE(service_.args.mid(1), QVariantList({accountId, "user@example.test", "APP_PASSWORD_SENTINEL"}));
        QVERIFY(service_.complete(server_)); QTRY_VERIFY(!client.busy()); QVERIFY(opened_.isEmpty());
    }
    void calendarInputErrorsStayLocalAndNeverLeakPassword() {
        service_.current = calendarSnapshot({});
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.caldavAvailable());
        client.beginCalDav("icloud", "", "bad:username", "PRIVATE_SENTINEL");
        QVERIFY(!client.errorMessage().isEmpty()); QVERIFY(!client.errorMessage().contains("PRIVATE_SENTINEL"));
        client.beginCalDav("caldav", "http://dav.example.test", "user", "PRIVATE_SENTINEL");
        client.beginCalDav("proton", "", "user", "PRIVATE_SENTINEL");
        QTest::qWait(20); QVERIFY(service_.methods.isEmpty()); QVERIFY(opened_.isEmpty());
    }
    void fastmailAvailabilityDefaultsFalseAndLocalRemovalRemainsAvailable() {
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available()); QVERIFY(!client.fastmailAvailable());
        client.beginFastmail(); QVERIFY(client.errorMessage().contains("Fastmail"));
        QTest::qWait(20); QVERIFY(service_.methods.isEmpty());
        service_.current = fastmailSnapshot({fastmailAccount()}, false); QVERIFY(service_.publish(server_));
        QTRY_COMPARE(client.accounts().at(0).toMap().value("provider").toString(), QString("fastmail"));
        client.removeAccount(accountId); QTRY_COMPARE(service_.methods, QStringList{"RemoveAccount"});
        QVERIFY(service_.complete(server_)); QTRY_VERIFY(!client.busy());
        QVERIFY(opened_.isEmpty());
    }
    void fastmailProjectionNeverClaimsVerifiedEmail() {
        auto row = fastmailAccount(); row.insert("emailVerified", true); row.insert("refreshToken", "SECRET_SENTINEL");
        service_.current = fastmailSnapshot({row});
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.fastmailAvailable());
        const auto projected = client.accounts().at(0).toMap();
        QCOMPARE(projected.value("identity").toString(), QString("u123_456-abc"));
        QVERIFY(!projected.value("emailVerified").toBool()); QVERIFY(!projected.contains("refreshToken"));
        QVERIFY(service_.methods.isEmpty()); QVERIFY(opened_.isEmpty());
    }
    void fastmailRejectsInvalidSnapshot_data() {
        QTest::addColumn<QString>("field"); QTest::addColumn<QJsonValue>("value");
        QTest::newRow("wrong-origin") << QString("server") << QJsonValue("https://evil.example.test");
        QTest::newRow("extra-path") << QString("server") << QJsonValue("https://api.fastmail.com/jmap/session");
        QTest::newRow("empty-id") << QString("identity") << QJsonValue("");
        QTest::newRow("invalid-id") << QString("identity") << QJsonValue("user@example.invalid");
        QTest::newRow("long-id") << QString("identity") << QJsonValue(QString(256, 'a'));
        QTest::newRow("availability-type") << QString("fastmailAvailable") << QJsonValue("true");
    }
    void fastmailRejectsInvalidSnapshot() {
        QFETCH(QString, field); QFETCH(QJsonValue, value);
        auto row = fastmailAccount();
        if (field != "fastmailAvailable") row.insert(field, value);
        auto object = QJsonDocument::fromJson(fastmailSnapshot({row}).toUtf8()).object();
        if (field == "fastmailAvailable") object.insert(field, value);
        service_.current = QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact));
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(!client.errorMessage().isEmpty());
        QVERIFY(!client.available()); QVERIFY(!client.fastmailAvailable()); QVERIFY(opened_.isEmpty());
    }
    void fastmailTypedLifecycleAndRefreshGuardError() {
        service_.current = fastmailSnapshot();
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.fastmailAvailable());
        client.beginFastmail(); QTRY_COMPARE(service_.methods, QStringList{"BeginFastmail"});
        QCOMPARE(service_.args.size(), 2); QCOMPARE(service_.args.at(1).toString(), QString{});
        QVERIFY(service_.authorize(server_, service_.requestId, "https://api.fastmail.com/oauth/authorize?state=PRIVATE_SENTINEL"));
        QTRY_COMPARE(opened_.size(), 1);
        QVERIFY(service_.complete(server_)); QTRY_VERIFY(!client.busy());
        QVERIFY(!client.notice().contains("identity verified", Qt::CaseInsensitive));
        client.beginFastmail(accountId); QTRY_COMPARE(service_.methods.size(), 2);
        QCOMPARE(service_.args.at(1).toString(), accountId);
        QVERIFY(service_.complete(server_)); QTRY_VERIFY(!client.busy());
        service_.admissionError = "Error.ReconnectRequired";
        client.checkAccount(accountId); QTRY_VERIFY(client.errorMessage().contains("previous refresh credential"));
        QVERIFY(!client.busy()); QVERIFY(!client.errorMessage().contains("PRIVATE_ERROR_SENTINEL"));
    }
    void fastmailRejectsUnapprovedAuthorizationUrls_data() {
        QTest::addColumn<QString>("url");
        for (const auto &url : {"https://evil.example.test/oauth/authorize", "https://api.fastmail.com/jmap/session",
                 "https://api.fastmail.com:444/oauth/authorize", "https://user@api.fastmail.com/oauth/authorize",
                 "https://api.fastmail.com/oauth/authorize#fragment", "http://api.fastmail.com/oauth/authorize"})
            QTest::newRow(url) << QString::fromLatin1(url);
    }
    void fastmailRejectsUnapprovedAuthorizationUrls() {
        QFETCH(QString, url); service_.current = fastmailSnapshot();
        AccountsClient client(bus_, [this](const QUrl &value) { return open(value); });
        client.setActive(true); QTRY_VERIFY(client.fastmailAvailable());
        client.beginFastmail(); QTRY_VERIFY(!service_.requestId.isEmpty());
        QVERIFY(service_.authorize(server_, service_.requestId, url));
        QTRY_VERIFY(!client.busy()); QVERIFY(opened_.isEmpty());
        QVERIFY(client.errorMessage().contains("could not be verified"));
    }
    void fastmailProviderGuardsAndCancellation() {
        service_.current = fastmailSnapshot({googleAccount()});
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.fastmailAvailable());
        client.beginFastmail(accountId); QTest::qWait(20); QVERIFY(service_.methods.isEmpty());
        auto row = fastmailAccount(); row.insert("removalPending", true); row.insert("status", "removal-pending");
        service_.current = fastmailSnapshot({row}); QVERIFY(service_.publish(server_));
        QTRY_COMPARE(client.accounts().at(0).toMap().value("provider").toString(), QString("fastmail"));
        client.beginFastmail(accountId); client.checkAccount(accountId); QTest::qWait(20); QVERIFY(service_.methods.isEmpty());
        client.beginFastmail(); QTRY_VERIFY(!service_.requestId.isEmpty());
        client.cancel(); QTRY_VERIFY(!client.busy());
        QVERIFY(service_.authorize(server_, service_.requestId, "https://api.fastmail.com/oauth/authorize"));
        QTest::qWait(20); QVERIFY(opened_.isEmpty());
        QVERIFY(server_.unregisterService(name)); QTRY_VERIFY(!client.fastmailAvailable());
    }
    void fastmailKnownErrors_data() {
        QTest::addColumn<QString>("code"); QTest::addColumn<QString>("expected");
        QTest::newRow("registration") << QString("fastmail-registration-unavailable") << QString("registration");
        QTest::newRow("identity") << QString("fastmail-identity-unavailable") << QString("exactly one personal account");
        QTest::newRow("temporary") << QString("fastmail-temporarily-unavailable") << QString("temporarily unavailable");
        QTest::newRow("uncertain") << QString("fastmail-renewal-uncertain") << QString("previous refresh credential");
    }
    void fastmailKnownErrors() {
        QFETCH(QString, code); QFETCH(QString, expected); service_.current = fastmailSnapshot();
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.fastmailAvailable());
        client.beginFastmail(); QTRY_VERIFY(!service_.requestId.isEmpty());
        QVERIFY(service_.complete(server_, code)); QTRY_VERIFY(!client.busy());
        QVERIFY(client.errorMessage().contains(expected)); QVERIFY(!client.errorMessage().contains("Google"));
    }
    void initTestCase() {
        QVERIFY(bus_.isConnected());
        const auto names = bus_.interface()->activatableServiceNames();
        QVERIFY(names.isValid());
        QCOMPARE(names.value(), QStringList{QStringLiteral("org.freedesktop.DBus")});
    }
    void init() {
        service_.current = snapshot(); service_.snapshotCalls = 0; service_.methods.clear();
        service_.notesStatus.clear(); service_.notesReads = 0; service_.notesMutation.clear(); service_.acceptNotes = false;
        service_.requestId.clear(); service_.owner.clear(); service_.args.clear();
        service_.earlyAuthorization = false; service_.cancellationAccepted = true; service_.cancellationCompletes = true;
        service_.challengeBeforeSubmitReply = false;
        service_.admissionError.clear();
        opened_.clear();
        connectionName_ = "accounts-client-" + QString::number(++serial_);
        server_ = QDBusConnection::connectToBus(QDBusConnection::SessionBus, connectionName_);
        QVERIFY(server_.isConnected()); QVERIFY(server_.registerVirtualObject(path, &service_));
        QVERIFY(server_.registerService(name));
    }
    void cleanup() {
        server_.unregisterService(name); server_.unregisterObject(path);
        QDBusConnection::disconnectFromBus(connectionName_);
    }
    void staysInactiveUntilPageRequestsLocalRecords() {
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        QTest::qWait(30);
        QCOMPARE(service_.snapshotCalls, 0);
        client.refresh(); client.beginNextcloud("https://cloud.example.test");
        QTest::qWait(30); QCOMPARE(service_.snapshotCalls, 0); QVERIFY(service_.methods.isEmpty());
        client.setActive(true); QTRY_VERIFY(client.available()); QVERIFY(client.storeReady());
        QCOMPARE(client.accounts().size(), 1); QVERIFY(opened_.isEmpty());
        QVERIFY(service_.methods.isEmpty());
    }
    void projectsOnlySafeAccountFieldsAndRejectsMalformedSnapshot() {
        auto row = account(); row.insert("password", "SECRET_SENTINEL"); service_.current = snapshot({row});
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available());
        QVERIFY(!client.accounts().first().toMap().contains("password"));
        const auto retained = client.accounts();
        row.insert("server", "https://user:SECRET_SENTINEL@cloud.example.test");
        service_.current = snapshot({row}); QVERIFY(service_.publish(server_));
        QTRY_VERIFY(!client.available()); QCOMPARE(client.accounts(), retained);
        QVERIFY(!client.errorMessage().contains("SECRET_SENTINEL"));
        client.checkAccount(accountId); QTest::qWait(20); QVERIFY(service_.methods.isEmpty());
    }
    void opensOnlyOwnFreshAuthorizationExactlyOnceIncludingEarlySignal() {
        service_.earlyAuthorization = true;
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available());
        client.beginNextcloud("https://cloud.example.test");
        QTRY_COMPARE(opened_.size(), 1); QVERIFY(!QUuid(service_.requestId).isNull());
        QCOMPARE(service_.args.at(1).toString(), QString("https://cloud.example.test"));
        QVERIFY(service_.authorize(server_, service_.requestId));
        QVERIFY(service_.authorize(server_, QUuid::createUuid().toString(QUuid::WithoutBraces)));
        QTest::qWait(30); QCOMPARE(opened_.size(), 1);
        QVERIFY(!client.notice().contains("SENTINEL")); QVERIFY(!client.errorMessage().contains("SENTINEL"));
        QVERIFY(service_.complete(server_)); QTRY_VERIFY(client.operation().isEmpty());
        QVERIFY(service_.authorize(server_, service_.requestId)); QTest::qWait(20); QCOMPARE(opened_.size(), 1);
        QVERIFY(client.notice().contains("securely saved"));
    }
    void cancellationWaitsForCleanupAndDoesNotOpenLateBrowser() {
        service_.cancellationCompletes = false;
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available());
        client.beginNextcloud("https://cloud.example.test"); QTRY_VERIFY(!service_.requestId.isEmpty());
        client.cancel(); QTRY_VERIFY(service_.methods.contains("Cancel"));
        QVERIFY(client.busy()); QVERIFY(client.cancelling()); QVERIFY(service_.authorize(server_, service_.requestId));
        QTest::qWait(30); QVERIFY(opened_.isEmpty());
        QVERIFY(service_.complete(server_, "cancelled")); QTRY_VERIFY(!client.busy());
        QVERIFY(!client.cancelling());
        QVERIFY(client.notice().contains("cancelled"));
    }
    void foreignOwnerCannotPublishStateOpenBrowserOrCompleteRequest() {
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available());
        client.beginNextcloud("https://cloud.example.test"); QTRY_VERIFY(!service_.requestId.isEmpty());
        const auto retained = client.accounts();
        // The client connection is not the Accounts1 owner. Reusing the real
        // request id and signal path must not grant it any authority.
        service_.current = "{}";
        QVERIFY(service_.publish(bus_));
        QVERIFY(service_.authorize(bus_, service_.requestId));
        QVERIFY(service_.complete(bus_));
        QTest::qWait(30);
        QVERIFY(client.available()); QCOMPARE(client.accounts(), retained);
        QVERIFY(client.busy()); QVERIFY(opened_.isEmpty()); QVERIFY(client.notice().isEmpty());
        QVERIFY(service_.authorize(server_, service_.requestId)); QTRY_COMPARE(opened_.size(), 1);
        QVERIFY(service_.complete(server_)); QTRY_VERIFY(!client.busy());
        QVERIFY(client.notice().contains("securely saved"));
    }
    void committedOperationStillFinishesAfterPageHides() {
        service_.cancellationAccepted = false;
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available());
        client.beginNextcloud("https://cloud.example.test", accountId); QTRY_VERIFY(!service_.requestId.isEmpty());
        client.setActive(false); QTRY_VERIFY(service_.methods.contains("Cancel"));
        QVERIFY(client.busy());
        QVERIFY(service_.complete(server_)); QTRY_VERIFY(!client.busy());
        QVERIFY(client.notice().contains("securely saved"));
    }
    void browserFailureCancelsWithoutPublishingUrl() {
        service_.earlyAuthorization = true;
        AccountsClient client(bus_, [](const QUrl &) { return false; });
        client.setActive(true); QTRY_VERIFY(client.available());
        client.beginNextcloud("https://cloud.example.test");
        QTRY_VERIFY(service_.methods.contains("Cancel")); QTRY_VERIFY(!client.busy());
        QVERIFY(client.errorMessage().contains("browser"));
        QVERIFY(!client.errorMessage().contains("SENTINEL"));
    }
    void rejectsUnsafeBrowserSchemeWithoutCallingHandler() {
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available());
        client.beginNextcloud("https://cloud.example.test"); QTRY_VERIFY(!service_.requestId.isEmpty());
        QVERIFY(service_.authorize(server_, service_.requestId, "file:///tmp/SECRET_SENTINEL"));
        QTRY_VERIFY(service_.methods.contains("Cancel")); QTRY_VERIFY(!client.busy()); QVERIFY(opened_.isEmpty());
        QVERIFY(!client.errorMessage().contains("SECRET_SENTINEL"));
    }
    void pendingRemovalCannotCheckOrReconnectButCanRetryRemoval() {
        auto row = account(); row.insert("removalPending", true); row.insert("status", "removal-pending");
        service_.current = snapshot({row});
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available());
        client.checkAccount(accountId); client.beginNextcloud("https://cloud.example.test", accountId);
        QTest::qWait(20); QVERIFY(service_.methods.isEmpty());
        client.removeAccount(accountId); QTRY_COMPARE(service_.methods, QStringList{"RemoveAccount"});
        client.setActive(false); client.cancel(); QTest::qWait(20);
        QCOMPARE(service_.methods, QStringList{"RemoveAccount"});
        QVERIFY(service_.complete(server_)); QTRY_VERIFY(!client.busy());
        QVERIFY(client.notice().contains("browser session are unchanged"));
    }
    void losingServiceClearsRequestWithoutReopeningBrowser() {
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available());
        client.beginNextcloud("https://cloud.example.test"); QTRY_VERIFY(!service_.requestId.isEmpty());
        QVERIFY(server_.unregisterService(name)); QTRY_VERIFY(!client.available());
        QVERIFY(!client.busy()); QVERIFY(client.operation().isEmpty());
        QVERIFY(service_.authorize(server_, service_.requestId)); QTest::qWait(20); QVERIFY(opened_.isEmpty());
        QVERIFY(server_.registerService(name)); QTRY_VERIFY(client.available());
        QCOMPARE(service_.methods, QStringList{"BeginNextcloud"});
    }
    void invalidServerNeverStartsProvider() {
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available());
        for (const auto *server : {"http://cloud.example.test", "https://user:password@cloud.example.test", "https://cloud.example.test?secret=1", "file:///tmp/server"}) {
            client.beginNextcloud(QString::fromLatin1(server));
            QVERIFY(!client.busy()); QVERIFY(client.errorMessage().contains("HTTPS"));
        }
        QTest::qWait(20); QVERIFY(service_.methods.isEmpty());
    }
    void googleRegistrationUnavailableNeverStartsSignIn() {
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available());
        QVERIFY(!client.googleAvailable());
        client.beginGoogle();
        QVERIFY(client.errorMessage().contains("registration"));
        QTest::qWait(20); QVERIFY(service_.methods.isEmpty()); QVERIFY(opened_.isEmpty());
        service_.current = googleSnapshot({}, false); QVERIFY(service_.publish(server_));
        QTest::qWait(20); QVERIFY(client.available()); QVERIFY(!client.googleAvailable());
        client.beginGoogle(); QTest::qWait(20); QVERIFY(service_.methods.isEmpty());
        // An unavailable Google registration does not disable Nextcloud.
        client.beginNextcloud("https://cloud.example.test");
        QTRY_COMPARE(service_.methods, QStringList{"BeginNextcloud"});
        QVERIFY(service_.complete(server_));
        QTRY_VERIFY(!client.busy());
    }
    void googleIdentityProjectionKeepsSubjectAndEmailDistinct() {
        auto row = googleAccount();
        row.insert("refreshToken", "REFRESH_SECRET_SENTINEL");
        row.insert("clientId", "PRIVATE_REGISTRATION_SENTINEL");
        service_.current = googleSnapshot({row});
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available()); QVERIFY(client.googleAvailable());
        auto projected = client.accounts().first().toMap();
        QCOMPARE(projected.value("provider").toString(), QString("google"));
        QCOMPARE(projected.value("identity").toString(), QString("google-subject-123"));
        QCOMPARE(projected.value("displayName").toString(), QString("sample@example.invalid"));
        QVERIFY(projected.value("emailVerified").toBool());
        QVERIFY(!projected.contains("refreshToken")); QVERIFY(!projected.contains("clientId"));
        row.remove("emailVerified"); service_.current = googleSnapshot({row});
        QVERIFY(service_.publish(server_));
        QTRY_VERIFY(!client.accounts().first().toMap().value("emailVerified").toBool());
        QVERIFY(client.available()); QVERIFY(opened_.isEmpty()); QVERIFY(service_.methods.isEmpty());
    }
    void googleMalformedProjectionFailsClosed_data() {
        QTest::addColumn<QString>("field"); QTest::addColumn<QJsonValue>("value");
        QTest::newRow("wrong-issuer") << QString("server") << QJsonValue("https://accounts.example.invalid");
        QTest::newRow("issuer-path") << QString("server") << QJsonValue("https://accounts.google.com/untrusted");
        QTest::newRow("email-verification-type") << QString("emailVerified") << QJsonValue("true");
        QTest::newRow("unknown-provider") << QString("provider") << QJsonValue("other");
        QTest::newRow("empty-subject") << QString("identity") << QJsonValue("");
    }
    void googleMalformedProjectionFailsClosed() {
        QFETCH(QString, field); QFETCH(QJsonValue, value);
        service_.current = googleSnapshot();
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available()); QVERIFY(client.googleAvailable());
        const auto retained = client.accounts();
        auto row = googleAccount(); row.insert(field, value);
        service_.current = googleSnapshot({row}); QVERIFY(service_.publish(server_));
        QTRY_VERIFY(!client.available()); QVERIFY(!client.googleAvailable());
        QCOMPARE(client.accounts(), retained);
        client.beginGoogle(); QTest::qWait(20); QVERIFY(service_.methods.isEmpty());
    }
    void malformedGoogleAvailabilityIsNotTrusted() {
        auto object = QJsonDocument::fromJson(googleSnapshot().toUtf8()).object();
        object.insert("googleAvailable", "true");
        service_.current = QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact));
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(!client.errorMessage().isEmpty());
        QVERIFY(!client.available()); QVERIFY(!client.googleAvailable());
    }
    void googleAddAndReconnectUseOnlyTypedAccountIdentifier() {
        service_.current = googleSnapshot();
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available());
        client.beginGoogle(); QTRY_COMPARE(service_.methods, QStringList{"BeginGoogle"});
        QCOMPARE(service_.args.size(), 2); QCOMPARE(service_.args.at(1).toString(), QString{});
        QVERIFY(service_.authorize(server_, service_.requestId, "https://accounts.google.com/o/oauth2/v2/auth?state=PRIVATE_SENTINEL"));
        QTRY_COMPARE(opened_.size(), 1);
        QVERIFY(service_.complete(server_)); QTRY_VERIFY(!client.busy());
        client.beginGoogle(accountId); QTRY_COMPARE(service_.methods.size(), 2);
        QCOMPARE(service_.args.size(), 2); QCOMPARE(service_.args.at(1).toString(), accountId);
        QVERIFY(service_.complete(server_)); QTRY_VERIFY(!client.busy());
        QVERIFY(!client.notice().contains("PRIVATE_SENTINEL"));
        QVERIFY(!client.accounts().first().toMap().contains("authorizationUrl"));
    }
    void reconnectCannotChangeProvider() {
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        service_.current = googleSnapshot({account()});
        client.setActive(true); QTRY_VERIFY(client.available());
        client.beginGoogle(accountId); QTest::qWait(20); QVERIFY(service_.methods.isEmpty());
        service_.current = googleSnapshot(); QVERIFY(service_.publish(server_));
        QTRY_COMPARE(client.accounts().first().toMap().value("provider").toString(), QString("google"));
        client.beginNextcloud("https://accounts.google.com", accountId);
        QTest::qWait(20); QVERIFY(service_.methods.isEmpty());
    }
    void googleCancellationAndErrorsStayProviderNeutral() {
        service_.current = googleSnapshot();
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available());
        client.beginGoogle(); QTRY_COMPARE(service_.methods.size(), 1);
        client.cancel(); QTRY_VERIFY(!client.busy());
        QVERIFY(client.notice().contains("provider")); QVERIFY(!client.notice().contains("Nextcloud"));
        client.beginGoogle(); QTRY_COMPARE(service_.methods.size(), 3);
        QVERIFY(service_.complete(server_, "authorization-denied")); QTRY_VERIFY(!client.busy());
        QVERIFY(client.errorMessage().contains("declined")); QVERIFY(!client.errorMessage().contains("Nextcloud"));
        client.checkAccount(accountId); QTRY_COMPARE(service_.methods.size(), 4);
        QVERIFY(service_.complete(server_, "credentials-rejected")); QTRY_VERIFY(!client.busy());
        QVERIFY(client.errorMessage().contains("provider rejected"));
        QVERIFY(!client.errorMessage().contains("Nextcloud"));
    }
    void googleRegistrationAdmissionErrorIsNotPresentedAsStorageFailure() {
        service_.current = googleSnapshot(); service_.admissionError = "ProviderUnavailable";
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available());
        client.beginGoogle(); QTRY_VERIFY(!client.errorMessage().isEmpty());
        QVERIFY(!client.busy()); QVERIFY(client.errorMessage().contains("registration"));
        QVERIFY(client.errorMessage().contains("original registration"));
        QVERIFY(client.errorMessage().contains("local removal"));
        QVERIFY(!client.errorMessage().contains("storage"));
        QVERIFY(!client.errorMessage().contains("PRIVATE_ERROR_SENTINEL"));
    }
    void microsoftMissingRegistrationLeavesOtherProvidersAndRemovalAvailable() {
        service_.current = microsoftSnapshot({microsoftAccount()}, false);
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available());
        QVERIFY(!client.microsoftAvailable()); QVERIFY(client.googleAvailable());
        client.beginMicrosoft();
        QVERIFY(client.errorMessage().contains("Microsoft"));
        QVERIFY(client.errorMessage().contains("registration"));
        QTest::qWait(20); QVERIFY(service_.methods.isEmpty()); QVERIFY(opened_.isEmpty());
        client.removeAccount(accountId); QTRY_COMPARE(service_.methods, QStringList{"RemoveAccount"});
        QVERIFY(service_.complete(server_)); QTRY_VERIFY(!client.busy());
        client.beginGoogle(); QTRY_COMPARE(service_.methods.last(), QString("BeginGoogle"));
        QVERIFY(service_.complete(server_)); QTRY_VERIFY(!client.busy());
    }
    void microsoftIdentityProjectionNeverCallsEmailVerifiedOrExposesCredential() {
        auto row = microsoftAccount();
        row.insert("emailVerified", true);
        row.insert("refreshToken", "PRIVATE_CREDENTIAL_SENTINEL");
        row.insert("clientId", "PRIVATE_REGISTRATION_SENTINEL");
        service_.current = microsoftSnapshot({row});
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.microsoftAvailable());
        const auto projected = client.accounts().first().toMap();
        QCOMPARE(projected.value("provider").toString(), QString("microsoft"));
        QCOMPARE(projected.value("identity").toString(), QString("microsoft-pairwise-subject"));
        QCOMPARE(projected.value("displayName").toString(), QString("sample@example.invalid"));
        QVERIFY(!projected.value("emailVerified").toBool());
        QVERIFY(!projected.contains("refreshToken")); QVERIFY(!projected.contains("clientId"));
        QVERIFY(opened_.isEmpty()); QVERIFY(service_.methods.isEmpty());
    }
    void microsoftMalformedIssuerFailsClosed_data() {
        QTest::addColumn<QString>("issuer");
        QTest::newRow("common-not-identity") << QString("https://login.microsoftonline.com/common/v2.0");
        QTest::newRow("consumers-not-identity") << QString("https://login.microsoftonline.com/consumers/v2.0");
        QTest::newRow("different-host") << QString("https://login.example.invalid/9188040d-6c67-4c5b-b112-36a304b66dad/v2.0");
        QTest::newRow("suffix-host") << QString("https://login.microsoftonline.com.evil.invalid/9188040d-6c67-4c5b-b112-36a304b66dad/v2.0");
        QTest::newRow("v1") << QString("https://sts.windows.net/9188040d-6c67-4c5b-b112-36a304b66dad/");
        QTest::newRow("zero-tenant") << QString("https://login.microsoftonline.com/00000000-0000-0000-0000-000000000000/v2.0");
        QTest::newRow("trailing-path") << QString("https://login.microsoftonline.com/9188040d-6c67-4c5b-b112-36a304b66dad/v2.0/other");
    }
    void microsoftMalformedIssuerFailsClosed() {
        QFETCH(QString, issuer);
        service_.current = microsoftSnapshot();
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.microsoftAvailable());
        const auto retained = client.accounts();
        auto row = microsoftAccount(); row.insert("server", issuer);
        service_.current = microsoftSnapshot({row}); QVERIFY(service_.publish(server_));
        QTRY_VERIFY(!client.available()); QVERIFY(!client.microsoftAvailable());
        QCOMPARE(client.accounts(), retained);
        client.beginMicrosoft(); QTest::qWait(20); QVERIFY(service_.methods.isEmpty());
    }
    void microsoftAvailabilityIsOptionalButMustBeBoolean() {
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available()); QVERIFY(!client.microsoftAvailable());
        auto object = QJsonDocument::fromJson(microsoftSnapshot().toUtf8()).object();
        object.insert("microsoftAvailable", "true");
        service_.current = QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact));
        QVERIFY(service_.publish(server_)); QTRY_VERIFY(!client.available());
        QVERIFY(!client.microsoftAvailable());
    }
    void microsoftAddReconnectCheckAndRemoveUseTypedIdentifiers() {
        service_.current = microsoftSnapshot();
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.microsoftAvailable());
        client.beginMicrosoft(); QTRY_COMPARE(service_.methods, QStringList{"BeginMicrosoft"});
        QCOMPARE(service_.args.size(), 2); QCOMPARE(service_.args.at(1).toString(), QString{});
        QVERIFY(service_.authorize(server_, service_.requestId, "https://login.microsoftonline.com/common/oauth2/v2.0/authorize?state=PRIVATE_SENTINEL"));
        QTRY_COMPARE(opened_.size(), 1);
        QVERIFY(service_.complete(server_)); QTRY_VERIFY(!client.busy());
        client.beginMicrosoft(accountId); QTRY_COMPARE(service_.methods.size(), 2);
        QCOMPARE(service_.args.size(), 2); QCOMPARE(service_.args.at(1).toString(), accountId);
        QVERIFY(service_.complete(server_)); QTRY_VERIFY(!client.busy());
        client.beginGoogle(accountId); client.beginNextcloud("https://cloud.example.test", accountId);
        QTest::qWait(20); QCOMPARE(service_.methods.size(), 2);
        client.checkAccount(accountId); QTRY_COMPARE(service_.methods.last(), QString("CheckAccount"));
        QCOMPARE(service_.args.at(1).toString(), accountId);
        QVERIFY(service_.complete(server_)); QTRY_VERIFY(!client.busy());
        client.removeAccount(accountId); QTRY_COMPARE(service_.methods.last(), QString("RemoveAccount"));
        QCOMPARE(service_.args.at(1).toString(), accountId);
        QVERIFY(service_.complete(server_)); QTRY_VERIFY(!client.busy());
        QVERIFY(!client.notice().contains("PRIVATE_SENTINEL"));
    }
    void microsoftCannotReconnectDifferentProviderOrPendingRemoval() {
        service_.current = microsoftSnapshot({googleAccount()});
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.microsoftAvailable());
        client.beginMicrosoft(accountId); QTest::qWait(20); QVERIFY(service_.methods.isEmpty());
        auto row = microsoftAccount(); row.insert("removalPending", true); row.insert("status", "removal-pending");
        service_.current = microsoftSnapshot({row}); QVERIFY(service_.publish(server_));
        QTRY_VERIFY(client.accounts().first().toMap().value("removalPending").toBool());
        client.beginMicrosoft(accountId); client.checkAccount(accountId);
        QTest::qWait(20); QVERIFY(service_.methods.isEmpty());
        client.removeAccount(accountId); QTRY_COMPARE(service_.methods, QStringList{"RemoveAccount"});
        QVERIFY(service_.complete(server_)); QTRY_VERIFY(!client.busy());
    }
    void microsoftPolicyAndConsentErrorsAreSafe_data() {
        QTest::addColumn<QString>("code"); QTest::addColumn<QString>("expected");
        QTest::newRow("registration") << QString("microsoft-registration-unavailable") << QString("registration");
        QTest::newRow("policy") << QString("microsoft-policy-blocked") << QString("administrator");
        QTest::newRow("interaction") << QString("microsoft-interaction-required") << QString("Reconnect");
        QTest::newRow("denied") << QString("authorization-denied") << QString("declined");
        QTest::newRow("scope") << QString("insufficient-scope") << QString("exact permissions");
    }
    void microsoftPolicyAndConsentErrorsAreSafe() {
        QFETCH(QString, code); QFETCH(QString, expected);
        service_.current = microsoftSnapshot();
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.microsoftAvailable());
        client.beginMicrosoft(); QTRY_VERIFY(!service_.requestId.isEmpty());
        QVERIFY(service_.complete(server_, code)); QTRY_VERIFY(!client.busy());
        QVERIFY(client.errorMessage().contains(expected));
        QVERIFY(!client.errorMessage().contains("Google")); QVERIFY(!client.errorMessage().contains("Nextcloud"));
        QVERIFY(opened_.isEmpty());
    }
    void microsoftCancelPreventsLateBrowserAndOwnerLossClearsAvailability() {
        service_.current = microsoftSnapshot();
        service_.cancellationCompletes = false;
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.microsoftAvailable());
        client.beginMicrosoft(); QTRY_VERIFY(!service_.requestId.isEmpty());
        client.cancel(); QTRY_VERIFY(service_.methods.contains("Cancel"));
        QVERIFY(service_.authorize(server_, service_.requestId));
        QTest::qWait(20); QVERIFY(opened_.isEmpty());
        QVERIFY(service_.complete(server_, "cancelled")); QTRY_VERIFY(!client.busy());
        QVERIFY(client.notice().contains("provider"));
        QVERIFY(server_.unregisterService(name)); QTRY_VERIFY(!client.microsoftAvailable());
        QVERIFY(!client.available());
    }
    void registeredV3ProjectionIsBoundedAndSecretFree() {
        for (const auto &provider : {"google", "microsoft", "fastmail", "dropbox"}) {
            service_.current = v3Snapshot({v3Account(provider)});
            AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
            client.setActive(true); QTRY_VERIFY(client.available());
            QCOMPARE(client.serviceModelVersion(), 3);
            QVERIFY(client.dropboxAvailable());
            const auto row = client.accounts().first().toMap();
            QCOMPARE(row.value("provider").toString(), QString(provider));
            QVERIFY(!row.contains("refreshToken"));
            for (const auto &kind : {"calendar", "email", "files"}) {
                const auto connection = row.value(kind).toMap();
                if (connection.isEmpty()) continue;
                QCOMPARE(connection.value("connectionMethod").toString(), QString("provider-api"));
                QCOMPARE(connection.value("authorizedOperations").toStringList(),
                    QString(kind) == "email" ? QStringList({"read", "send", "write"}) : QStringList({"read", "write"}));
                QVERIFY(!connection.contains("accessToken"));
            }
            QVERIFY(!QString::fromUtf8(QJsonDocument::fromVariant(client.accounts()).toJson()).contains("PRIVATE_SENTINEL"));
        }
    }
    void malformedRegisteredProjectionRetainsLastGoodSnapshot_data() {
        QTest::addColumn<QString>("kind");
        for (const auto *kind : {"adapter", "operations", "quota", "resource", "consumer", "method", "date", "provider"})
            QTest::newRow(kind) << QString::fromLatin1(kind);
    }
    void malformedRegisteredProjectionRetainsLastGoodSnapshot() {
        QFETCH(QString, kind);
        service_.current = v3Snapshot();
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available());
        const auto retained = client.accounts();
        auto row = v3Account();
        if (kind == "provider") row.insert("provider", "dropbox");
        else if (kind == "consumer") {
            auto services = row.value("services").toObject();
            auto calendar = services.value("calendar").toObject();
            calendar.insert("consumerEnabled", true); services.insert("calendar", calendar); row.insert("services", services);
        } else {
            auto calendar = row.value("calendar").toObject();
            if (kind == "adapter") calendar.insert("adapter", "gmail-api");
            else if (kind == "operations") calendar.insert("authorizedOperations", QJsonArray{"write", "read"});
            else if (kind == "quota") calendar.insert("quotaAvailableBytes", "10");
            else if (kind == "resource") calendar.insert("resourceId", "https://evil.example.test/resource?secret=PRIVATE_SENTINEL");
            else if (kind == "method") calendar.insert("connectionMethod", "webdav");
            else if (kind == "date") calendar.insert("lastChecked", "bad-date");
            row.insert("calendar", calendar);
        }
        service_.current = v3Snapshot({row}); QVERIFY(service_.publish(server_));
        QTRY_VERIFY(!client.available());
        QCOMPARE(client.accounts(), retained);
        QCOMPARE(client.serviceModelVersion(), 3);
    }
    void microsoftFilesFailuresKeepAccountManagementAvailable_data() {
        QTest::addColumn<QString>("result");
        QTest::addColumn<QString>("connectionError");
        QTest::addColumn<QString>("message");
        QTest::newRow("empty") << QString("drive-unavailable") << QString("discovery-unavailable") << QString("no OneDrive");
        QTest::newRow("changed") << QString("drive-changed") << QString("identity-mismatch") << QString("different drive");
    }
    void microsoftFilesFailuresKeepAccountManagementAvailable() {
        QFETCH(QString, result);
        QFETCH(QString, connectionError);
        QFETCH(QString, message);
        auto row = v3Account("microsoft");
        auto services = row["services"].toObject();
        auto files = services["files"].toObject();
        files.insert("authorization", "authorized");
        files.insert("validation", "failed");
        files.insert("connectionErrorCode", connectionError);
        services.insert("files", files);
        row.insert("services", services);
        service_.current = v3Snapshot({row});
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true);
        QTRY_VERIFY(client.available());
        client.checkFiles(accountId);
        QTRY_COMPARE(service_.methods, QStringList{"CheckFiles"});
        QVERIFY(service_.complete(server_, result));
        QTRY_VERIFY(!client.busy());
        QVERIFY(client.errorMessage().contains(message));
        QVERIFY(client.available() && client.storeReady());
        QCOMPARE(client.accounts().first().toMap()["files"].toMap()["resourceId"].toString(), QString("resource-123"));
    }
    void v3RoutesRegisteredAuthorizationAndPersistentCalendarDisconnect() {
        service_.current = v3Snapshot();
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available());
        client.authorizeService(accountId, "calendar");
        QTRY_COMPARE(service_.methods, QStringList{"BeginServiceAuthorization"});
        QCOMPARE(service_.args.size(), 3); QCOMPARE(service_.args.at(1).toString(), accountId);
        QCOMPARE(service_.args.at(2).toString(), QString("calendar"));
        QVERIFY(service_.authorize(server_, service_.requestId, "https://accounts.google.com/o/oauth2/v2/auth?state=PRIVATE_SENTINEL"));
        QTRY_COMPARE(opened_.size(), 1);
        client.setActive(false); QTest::qWait(20);
        QVERIFY(service_.methods.contains("Cancel"));
        QVERIFY(service_.complete(server_, "cancelled")); QTRY_VERIFY(!client.busy());
        client.setActive(true); QTRY_VERIFY(client.available());
        client.disconnectCalendars(accountId);
        QTRY_COMPARE(service_.methods.last(), QString("DisconnectCalendars"));
        QCOMPARE(service_.args.size(), 2); QCOMPARE(service_.args.at(1).toString(), accountId);
        client.setActive(false); QTest::qWait(20);
        QCOMPARE(service_.methods.count("Cancel"), 1);
        QVERIFY(service_.complete(server_)); QTRY_VERIFY(!client.busy());

        client.setActive(true);
        QTRY_VERIFY(client.available());
        auto fastmail = v3Account("fastmail");
        const auto caldav = calendarAccount("fastmail");
        fastmail.insert("calendar", caldav.value("calendar"));
        fastmail.insert("calendarOnly", false);
        fastmail.insert("calendarStatus", "saved");
        auto services = fastmail.value("services").toObject();
        auto calendarService = serviceState("available", "implemented", "ready");
        calendarService.insert("authorization", "authorized");
        calendarService.insert("validation", "valid");
        calendarService.insert("lastValidated", "2026-09-20T12:00:00.000Z");
        services.insert("calendar", calendarService);
        fastmail.insert("services", services);
        service_.current = v3Snapshot({fastmail});
        QVERIFY(service_.publish(server_));
        QTRY_COMPARE(client.accounts().first().toMap().value("provider").toString(), QString("fastmail"));
        const auto methodCount = service_.methods.size();
        client.disconnectCalendars(accountId);
        QTest::qWait(20);
        QCOMPARE(service_.methods.size(), methodCount);
    }
    void v3DropboxAvailabilityRoutingAndBrowserGuard() {
        service_.current = v3Snapshot({v3Account("dropbox")});
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.dropboxAvailable());
        client.beginDropboxFiles(accountId);
        QTRY_COMPARE(service_.methods, QStringList{"BeginDropboxFiles"});
        QCOMPARE(service_.args.size(), 2); QCOMPARE(service_.args.at(1).toString(), accountId);
        QVERIFY(service_.authorize(server_, service_.requestId, "https://www.dropbox.com/oauth2/authorize?state=PRIVATE_SENTINEL"));
        QTRY_COMPARE(opened_.size(), 1);
        QVERIFY(service_.complete(server_)); QTRY_VERIFY(!client.busy());
        client.beginDropboxFiles(); QTRY_COMPARE(service_.methods.size(), 2);
        QCOMPARE(service_.args.at(1).toString(), QString{});
        QVERIFY(service_.authorize(server_, service_.requestId, "https://www.dropbox.com.evil.test/oauth2/authorize"));
        QTRY_VERIFY(service_.methods.contains("Cancel"));
        QCOMPARE(opened_.size(), 1);
        QTRY_VERIFY(!client.busy());
    }
    void v3AuthorizationGuardsKindProviderAndBrowserOwner() {
        service_.current = v3Snapshot({v3Account("microsoft")});
        service_.cancellationCompletes = false;
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available());
        client.authorizeService(accountId, "contacts");
        client.authorizeService("be13cfcf-1d50-49f9-ae5b-9b1bfbc946ae", "calendar");
        QTest::qWait(20); QVERIFY(service_.methods.isEmpty());
        client.authorizeService(accountId, "email");
        QTRY_COMPARE(service_.methods, QStringList{"BeginServiceAuthorization"});
        QCOMPARE(service_.args.at(1).toString(), accountId);
        QCOMPARE(service_.args.at(2).toString(), QString("email"));
        QVERIFY(service_.authorize(bus_, service_.requestId,
            "https://login.microsoftonline.com/common/oauth2/v2.0/authorize"));
        QVERIFY(service_.authorize(server_, "be13cfcf-1d50-49f9-ae5b-9b1bfbc946ae",
            "https://login.microsoftonline.com/common/oauth2/v2.0/authorize"));
        QTest::qWait(20); QVERIFY(opened_.isEmpty());
        QVERIFY(service_.authorize(server_, service_.requestId,
            "https://login.microsoftonline.com.evil.test/common/oauth2/v2.0/authorize"));
        QTRY_VERIFY(service_.methods.contains("Cancel"));
        QVERIFY(opened_.isEmpty());
        QVERIFY(service_.complete(server_, "cancelled")); QTRY_VERIFY(!client.busy());
    }
    void v3UnavailableRegistrationBlocksAuthorizationButAllowsLocalRemoval() {
        auto object = QJsonDocument::fromJson(v3Snapshot({v3Account("dropbox")}).toUtf8()).object();
        object.insert("dropboxAvailable", false);
        service_.current = encoded(object);
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available());
        QVERIFY(!client.dropboxAvailable());
        client.beginDropboxFiles(accountId);
        QTest::qWait(20); QVERIFY(service_.methods.isEmpty());
        QVERIFY(client.errorMessage().contains("registration"));
        client.removeAccount(accountId);
        QTRY_COMPARE(service_.methods, QStringList{"RemoveAccount"});
        QVERIFY(service_.complete(server_)); QTRY_VERIFY(!client.busy());
    }
    void companionV4ProjectionIsStrictBoundedAndSecretFree() {
        const QString driveId = QStringLiteral("be13cfcf-1d50-49f9-ae5b-9b1bfbc946ae");
        service_.current = v4Snapshot({v4Account("email")});
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available());
        QCOMPARE(client.serviceModelVersion(), 4);
        QVERIFY(client.protonMailAvailable()); QVERIFY(client.protonDriveAvailable());
        QCOMPARE(client.accounts().size(), 1);
        const auto mail = client.accounts().first().toMap();
        QCOMPARE(mail.value("provider").toString(), QString("proton"));
        QCOMPARE(mail.value("server").toString(), QString{});
        const auto email = mail.value("email").toMap();
        QCOMPARE(email.value("connectionMethod").toString(), QString("official-companion"));
        QCOMPARE(email.value("adapter").toString(), QString("proton-mail-bridge"));
        QCOMPARE(email.value("companionId").toString(), QString("proton-mail-bridge"));
        QCOMPARE(email.value("version").toString(), QString("3.27.0"));
        QCOMPARE(email.value("sessionOwnerUid").toString(), QString("1000"));
        QCOMPARE(email.value("sessionSlot").toString(), QString("default"));
        QCOMPARE(email.value("credentialOwner").toString(), QString("external-companion"));
        QCOMPARE(email.value("accountBinding").toString(), QString("verified-mailbox"));
        QCOMPARE(email.value("incoming").toMap().value("host").toString(), QString("127.0.0.1"));
        QCOMPARE(email.value("outgoing").toMap().value("host").toString(), QString("127.0.0.1"));
        auto mail326 = v4Account("email");
        auto mail326Connection = mail326.value("email").toObject();
        mail326Connection.insert("version", "3.26.0"); mail326.insert("email", mail326Connection);
        service_.current = v4Snapshot({mail326}); QVERIFY(service_.publish(server_));
        QTRY_COMPARE(client.accounts().first().toMap().value("email").toMap()
            .value("version").toString(), QString("3.26.0"));
        for (const QString version : {QString("3.27.3"), QString("3.25.0"), QString("4.0.0")}) {
            mail326Connection.insert("version", version);
            mail326.insert("email", mail326Connection);
            service_.current = v4Snapshot({mail326});
            QVERIFY(service_.publish(server_));
            QTRY_COMPARE_WITH_TIMEOUT(client.accounts().first().toMap().value("email").toMap()
                                      .value("version").toString(), version, 1000);
        }
        service_.current = v4Snapshot({v4Account("files", driveId)}); QVERIFY(service_.publish(server_));
        QTRY_COMPARE(client.accounts().first().toMap().value("id").toString(), driveId);
        const auto files = client.accounts().first().toMap().value("files").toMap();
        QCOMPARE(files.value("adapter").toString(), QString("proton-drive-cli"));
        QCOMPARE(files.value("version").toString(), QString("0.8.0"));
        QCOMPARE(files.value("sessionSlot").toString(), QString("auth-session"));
        QCOMPARE(files.value("accountBinding").toString(), QString("identity-unavailable"));
        QVERIFY(!files.value("resourceId").toString().isEmpty());
        QVERIFY(!QJsonDocument::fromVariant(client.accounts()).toJson().contains("PRIVATE_SENTINEL"));
        QVERIFY(!email.contains("cloudToken")); QVERIFY(!email.value("incoming").toMap().contains("password"));
    }
    void malformedCompanionV4ProjectionRetainsLastGoodSnapshot_data() {
        QTest::addColumn<QString>("kind");
        for (const auto *kind : {"method", "adapter", "companion", "version", "owner-type",
                 "owner-canonical", "owner-range", "slot", "credential", "resource-url", "mail-resource-mismatch",
                 "display-control", "display-mismatch", "binding", "date", "incoming-host", "incoming-protocol", "outgoing-login",
                 "drive-empty-resource", "drive-malformed-resource"})
            QTest::newRow(kind) << QString::fromLatin1(kind);
    }
    void malformedCompanionV4ProjectionRetainsLastGoodSnapshot() {
        QFETCH(QString, kind);
        service_.current = v4Snapshot();
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available());
        const auto retained = client.accounts();
        const bool drive = kind == "drive-empty-resource" || kind == "drive-malformed-resource";
        auto row = v4Account(drive ? "files" : "email");
        auto connection = row.value(drive ? "files" : "email").toObject();
        if (kind == "method") connection.insert("connectionMethod", "provider-api");
        else if (kind == "adapter") connection.insert("adapter", "unqualified-bridge");
        else if (kind == "companion") connection.insert("companionId", "other-companion");
        else if (kind == "version") connection.insert("version", "3.27.0-rc1");
        else if (kind == "owner-type") connection.insert("sessionOwnerUid", 1000);
        else if (kind == "owner-canonical") connection.insert("sessionOwnerUid", "01000");
        else if (kind == "owner-range") connection.insert("sessionOwnerUid", "42949672960");
        else if (kind == "slot") connection.insert("sessionSlot", "other");
        else if (kind == "credential") connection.insert("credentialOwner", "hyprshelld");
        else if (kind == "resource-url") connection.insert("resourceId", "https://proton.example/private");
        else if (kind == "mail-resource-mismatch") connection.insert("resourceId", "other@example.invalid");
        else if (kind == "display-control") connection.insert("displayName", "Proton\nMail");
        else if (kind == "display-mismatch") connection.insert("displayName", "Unofficial Proton Helper");
        else if (kind == "binding") connection.insert("accountBinding", "unverified");
        else if (kind == "date") connection.insert("lastChecked", "recently");
        else if (kind == "incoming-host") {
            auto incoming = connection.value("incoming").toObject(); incoming.insert("host", "localhost");
            connection.insert("incoming", incoming);
        } else if (kind == "incoming-protocol") {
            auto incoming = connection.value("incoming").toObject(); incoming.insert("protocol", "pop3");
            connection.insert("incoming", incoming);
        } else if (kind == "outgoing-login") {
            auto outgoing = connection.value("outgoing").toObject(); outgoing.insert("loginName", "other@example.invalid");
            connection.insert("outgoing", outgoing);
        } else if (kind == "drive-malformed-resource") connection.insert("resourceId", "proton-drive-root");
        else connection.insert("resourceId", "");
        row.insert(drive ? "files" : "email", connection);
        service_.current = v4Snapshot({row}); QVERIFY(service_.publish(server_));
        QTRY_VERIFY(!client.available());
        QCOMPARE(client.accounts(), retained); QCOMPARE(client.serviceModelVersion(), 4);
        QVERIFY(!client.protonMailAvailable()); QVERIFY(!client.protonDriveAvailable());
    }
    void companionV4ClosedErrorVocabularyIsAccepted() {
        service_.current = v4Snapshot();
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available());
        for (const auto *code : {"companion-unavailable", "unsafe-executable", "unsupported-version",
                 "session-not-connected", "session-unavailable", "session-owner-mismatch",
                 "keyring-unavailable", "keyring-locked", "certificate-changed", "companion-busy"}) {
            auto row = v4Account();
            auto services = row.value("services").toObject();
            auto email = services.value("email").toObject(); email.insert("connectionErrorCode", code);
            services.insert("email", email); row.insert("services", services);
            service_.current = v4Snapshot({row}); QVERIFY(service_.publish(server_));
            QTRY_COMPARE(client.accounts().first().toMap().value("services").toMap()
                .value("email").toMap().value("connectionErrorCode").toString(), QString::fromLatin1(code));
        }
        const auto retained = client.accounts();
        auto row = v4Account(); auto services = row.value("services").toObject();
        auto email = services.value("email").toObject(); email.insert("connectionErrorCode", "unknown-companion-error");
        services.insert("email", email); row.insert("services", services);
        service_.current = v4Snapshot({row}); QVERIFY(service_.publish(server_));
        QTRY_VERIFY(!client.available()); QCOMPARE(client.accounts(), retained);
    }
    void companionAvailabilityIsOptionalButMustBeBoolean() {
        auto object = QJsonDocument::fromJson(v4Snapshot().toUtf8()).object();
        object.remove("protonMailAvailable"); object.remove("protonDriveAvailable");
        service_.current = encoded(object);
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available());
        QVERIFY(!client.protonMailAvailable()); QVERIFY(!client.protonDriveAvailable());
        const auto retained = client.accounts();
        object.insert("protonMailAvailable", "true");
        service_.current = encoded(object); QVERIFY(service_.publish(server_));
        QTRY_VERIFY(!client.available()); QCOMPARE(client.accounts(), retained);
        QVERIFY(!client.protonMailAvailable()); QVERIFY(!client.protonDriveAvailable());
    }
    void companionV4MethodsRouteTypedArgumentsAndReconnectOnlyProton() {
        service_.current = v4Snapshot();
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.protonMailAvailable());
        const QString fingerprint(64, u'a');
        client.beginProtonBridgeEmail({}, "sample@example.invalid", "BRIDGE_PRIVATE_SENTINEL",
            1143, "starttls-required", 1025, "implicit-tls", fingerprint);
        QTRY_COMPARE(service_.methods, QStringList{"BeginProtonBridgeEmail"});
        QCOMPARE(service_.args.mid(1), QVariantList({QString{}, QString("sample@example.invalid"),
            QString("BRIDGE_PRIVATE_SENTINEL"), 1143, QString("starttls-required"), 1025,
            QString("implicit-tls"), fingerprint}));
        QCOMPARE(client.operation(), QString("connect-proton-email"));
        QVERIFY(service_.complete(server_)); QTRY_VERIFY(!client.busy());

        client.beginProtonBridgeEmail(accountId, "sample@example.invalid", "BRIDGE_PRIVATE_SENTINEL",
            1143, "starttls-required", 1025, "starttls-required", fingerprint);
        QTRY_COMPARE(service_.methods.size(), 2);
        QCOMPARE(service_.args.at(1).toString(), accountId);
        QCOMPARE(client.operation(), QString("reconnect-proton-email"));
        QVERIFY(service_.complete(server_)); QTRY_VERIFY(!client.busy());

        client.beginProtonDriveFiles(accountId);
        QTRY_COMPARE(service_.methods.last(), QString("BeginProtonDriveFiles"));
        QCOMPARE(service_.args.mid(1), QVariantList({accountId}));
        QCOMPARE(client.operation(), QString("reconnect-proton-files"));
        QVERIFY(service_.complete(server_)); QTRY_VERIFY(!client.busy());

        service_.current = v4Snapshot({v3Account("google")}); QVERIFY(service_.publish(server_));
        QTRY_COMPARE(client.accounts().first().toMap().value("provider").toString(), QString("google"));
        const auto count = service_.methods.size();
        client.beginProtonDriveFiles(accountId); client.beginProtonBridgeEmail(accountId,
            "sample@example.invalid", "BRIDGE_PRIVATE_SENTINEL", 1143, "starttls-required",
            1025, "starttls-required", fingerprint);
        QTest::qWait(20); QCOMPARE(service_.methods.size(), count);
    }
    void companionV4InputAndAvailabilityGuardsNeverDispatchSecrets() {
        service_.current = v4Snapshot({}, false, false);
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available());
        const QString fingerprint(64, u'a');
        client.beginProtonDriveFiles();
        client.beginProtonBridgeEmail({}, "sample@example.invalid", "BRIDGE_PRIVATE_SENTINEL",
            1143, "starttls-required", 1025, "starttls-required", fingerprint);
        QTest::qWait(20); QVERIFY(service_.methods.isEmpty());
        QVERIFY(client.errorMessage().contains("companion", Qt::CaseInsensitive));

        service_.current = v4Snapshot({}, true, true); QVERIFY(service_.publish(server_));
        QTRY_VERIFY(client.protonMailAvailable());
        client.beginProtonBridgeEmail({}, "bad:identity", "BRIDGE_PRIVATE_SENTINEL",
            1143, "starttls-required", 1025, "starttls-required", fingerprint);
        client.beginProtonBridgeEmail({}, "sample@example.invalid", "BRIDGE_PRIVATE_SENTINEL",
            0, "starttls-required", 1025, "starttls-required", fingerprint);
        client.beginProtonBridgeEmail({}, "sample@example.invalid", "BRIDGE_PRIVATE_SENTINEL",
            1143, "plaintext", 1025, "starttls-required", fingerprint);
        client.beginProtonBridgeEmail({}, "sample@example.invalid", "BRIDGE_PRIVATE_SENTINEL",
            1143, "starttls-required", 1025, "starttls-required", QString(63, u'a'));
        QTest::qWait(20); QVERIFY(service_.methods.isEmpty());
        QVERIFY(!client.errorMessage().contains("BRIDGE_PRIVATE_SENTINEL"));
    }
    void experimentalV5ProjectionIsStrictBoundedAndSecretFree() {
        service_.current = v5Snapshot();
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available());
        QCOMPARE(client.serviceModelVersion(), 5);
        QVERIFY(client.icloudDriveAvailable());
        QCOMPARE(client.accounts().size(), 1);
        const auto row = client.accounts().first().toMap();
        QCOMPARE(row.value("provider").toString(), QString("icloud"));
        const auto files = row.value("files").toMap();
        QCOMPARE(files.value("connectionMethod").toString(), QString("experimental-adapter"));
        QCOMPARE(files.value("adapter").toString(), QString("rclone-icloud-drive"));
        QCOMPARE(files.value("version").toString(), QString("1.75.1"));
        QCOMPARE(files.value("credentialOwner").toString(), QString("hyprshelld-secret-service"));
        QCOMPARE(files.value("resourceId").toString(), QString(64, u'a'));
        QCOMPARE(files.value("displayName").toString(), QString("iCloud Drive"));
        QCOMPARE(files.value("accountBinding").toString(), QString("apple-account-verified"));
        QCOMPARE(files.value("retentionMode").toString(), QString("session-only"));
        QCOMPARE(files.value("authorizedOperations").toStringList(),
                 QStringList{"drive-service-validation"});
        QVERIFY(!files.contains("protectedConfigState"));
        QVERIFY(!QJsonDocument::fromVariant(client.accounts()).toJson().contains("PRIVATE_SENTINEL"));
    }
    void malformedExperimentalV5ProjectionRetainsLastGoodSnapshot_data() {
        QTest::addColumn<QString>("kind");
        for (const auto *kind : {"method", "adapter", "version", "credential", "resource-short",
                 "resource-uppercase", "display", "binding", "retention", "operations", "date",
                 "service-capability", "service-implementation", "cross-service-error"})
            QTest::newRow(kind) << QString::fromLatin1(kind);
    }
    void malformedExperimentalV5ProjectionRetainsLastGoodSnapshot() {
        QFETCH(QString, kind);
        service_.current = v5Snapshot();
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available());
        const auto retained = client.accounts();
        auto row = v5ICloudAccount();
        auto connection = row.value("files").toObject();
        if (kind == "method") connection.insert("connectionMethod", "provider-api");
        else if (kind == "adapter") connection.insert("adapter", "rclone");
        else if (kind == "version") connection.insert("version", "1.75.0");
        else if (kind == "credential") connection.insert("credentialOwner", "global-rclone-config");
        else if (kind == "resource-short") connection.insert("resourceId", QString(63, u'a'));
        else if (kind == "resource-uppercase") connection.insert("resourceId", QString(64, u'A'));
        else if (kind == "display") connection.insert("displayName", "Apple Drive");
        else if (kind == "binding") connection.insert("accountBinding", "unverified");
        else if (kind == "retention") connection.insert("retentionMode", "always-retain");
        else if (kind == "operations") connection.insert("authorizedOperations", QJsonArray{"read"});
        else if (kind == "date") connection.insert("lastChecked", "recently");
        row.insert("files", connection);
        if (kind == "service-capability" || kind == "service-implementation") {
            auto services = row.value("services").toObject();
            auto files = services.value("files").toObject();
            files.insert(kind == "service-capability" ? "providerCapability" : "implementation",
                         kind == "service-capability" ? "available" : "implemented");
            services.insert("files", files);
            row.insert("services", services);
        } else if (kind == "cross-service-error") {
            auto services = row.value("services").toObject();
            auto calendar = services.value("calendar").toObject();
            calendar.insert("connectionErrorCode", "terms-required");
            services.insert("calendar", calendar);
            row.insert("services", services);
        }
        service_.current = v5Snapshot({row}); QVERIFY(service_.publish(server_));
        QTRY_VERIFY(!client.available());
        QCOMPARE(client.accounts(), retained);
        QCOMPARE(client.serviceModelVersion(), 5);
        QVERIFY(!client.icloudDriveAvailable());
    }
    void experimentalV5ChallengeRoutingAndTerminalDisclosure() {
        service_.current = v5Snapshot();
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.icloudDriveAvailable());
        client.beginICloudDriveFiles(accountId, "person@example.invalid",
                                     "PRIMARY_PRIVATE_SENTINEL", true);
        QTRY_COMPARE(service_.methods, QStringList{"BeginICloudDriveFiles"});
        QCOMPARE(service_.args.mid(1), QVariantList({accountId, QString("person@example.invalid"),
            QString("PRIMARY_PRIVATE_SENTINEL"), true}));
        QCOMPARE(client.operation(), QString("reconnect-icloud-files"));

        QVERIFY(service_.icloudChallenge(server_, service_.requestId, "two-factor",
                                         "sms-available"));
        QTRY_COMPARE(client.icloudDriveChallenge(), QString("two-factor"));
        QCOMPARE(client.icloudDriveChallengeHint(), QString("sms-available"));
        client.submitICloudDriveChallenge("123456");
        QTRY_COMPARE(service_.methods.last(), QString("SubmitICloudDriveChallenge"));
        QCOMPARE(service_.args, QVariantList({service_.requestId, QString("123456")}));
        QTRY_VERIFY(client.icloudDriveChallenge().isEmpty());

        QVERIFY(service_.icloudChallenge(server_, service_.requestId, "sms"));
        QTRY_COMPARE(client.icloudDriveChallenge(), QString("sms"));
        QVERIFY(service_.complete(server_, "advanced-data-protection-approval-required"));
        QTRY_VERIFY(!client.busy());
        QCOMPARE(client.icloudDriveChallenge(), QString("adp"));
        QVERIFY(client.errorMessage().contains("Advanced Data Protection"));
        QVERIFY(!client.errorMessage().contains("PRIMARY_PRIVATE_SENTINEL"));
        client.clearICloudDrivePrompt();
        QCOMPARE(client.icloudDriveChallenge(), QString{});
    }
    void experimentalV5AuthenticationFailureNamesPrimaryCredential() {
        service_.current = v5Snapshot();
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.icloudDriveAvailable());
        client.beginICloudDriveFiles(accountId, "person@example.invalid",
                                     "PRIMARY_PRIVATE_SENTINEL", false);
        QTRY_COMPARE(service_.methods, QStringList{"BeginICloudDriveFiles"});
        QVERIFY(service_.complete(server_, "authentication-rejected"));
        QTRY_VERIFY(!client.busy());
        QVERIFY(client.errorMessage().contains("primary password", Qt::CaseInsensitive));
        QVERIFY(!client.errorMessage().contains("app password", Qt::CaseInsensitive));
        QVERIFY(!client.errorMessage().contains("PRIMARY_PRIVATE_SENTINEL"));
    }
    void experimentalV5ChallengeVocabularyFailsClosed() {
        service_.current = v5Snapshot();
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.icloudDriveAvailable());
        client.beginICloudDriveFiles(accountId, "person@example.invalid",
                                     "PRIMARY_PRIVATE_SENTINEL", false);
        QTRY_COMPARE(service_.methods, QStringList{"BeginICloudDriveFiles"});

        QVERIFY(service_.icloudChallenge(server_, service_.requestId, "two-factor",
                                         "Unreviewed provider prose"));
        QTRY_VERIFY(service_.methods.contains(QStringLiteral("Cancel")));
        QVERIFY(client.icloudDriveChallenge().isEmpty());
        QVERIFY(client.icloudDriveChallengeHint().isEmpty());
        QVERIFY(!client.errorMessage().contains("Unreviewed provider prose"));
    }
    void experimentalV5ChallengeRejectsForeignSignalOwner() {
        service_.current = v5Snapshot();
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.icloudDriveAvailable());
        client.beginICloudDriveFiles(accountId, "person@example.invalid",
                                     "PRIMARY_PRIVATE_SENTINEL", false);
        QTRY_COMPARE(service_.methods, QStringList{"BeginICloudDriveFiles"});

        QVERIFY(service_.icloudChallenge(bus_, service_.requestId, "two-factor",
                                         "sms-available"));
        QTest::qWait(30);
        QVERIFY(client.icloudDriveChallenge().isEmpty());
        QVERIFY(client.icloudDriveChallengeHint().isEmpty());
        QVERIFY(client.busy());

        QVERIFY(service_.icloudChallenge(server_, service_.requestId, "two-factor",
                                         "sms-available"));
        QTRY_COMPARE(client.icloudDriveChallenge(), QString("two-factor"));
        QCOMPARE(client.icloudDriveChallengeHint(), QString("sms-available"));
        QVERIFY(service_.complete(server_));
        QTRY_VERIFY(!client.busy());
    }
    void experimentalV5ChallengeSubmissionIsClosedAndPreservesFollowingPrompt() {
        service_.current = v5Snapshot();
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.icloudDriveAvailable());
        client.beginICloudDriveFiles(accountId, "person@example.invalid",
                                     "PRIMARY_PRIVATE_SENTINEL", false);
        QTRY_COMPARE(service_.methods, QStringList{"BeginICloudDriveFiles"});
        QVERIFY(service_.icloudChallenge(server_, service_.requestId, "two-factor"));
        QTRY_COMPARE(client.icloudDriveChallenge(), QString("two-factor"));

        client.submitICloudDriveChallenge("sms");
        client.submitICloudDriveChallenge("12345");
        QTest::qWait(20);
        QCOMPARE(service_.methods, QStringList{"BeginICloudDriveFiles"});

        QVERIFY(service_.icloudChallenge(server_, service_.requestId, "two-factor",
                                         "sms-available"));
        QTRY_COMPARE(client.icloudDriveChallengeHint(), QString("sms-available"));
        service_.challengeBeforeSubmitReply = true;
        client.submitICloudDriveChallenge("sms");
        QTRY_COMPARE(service_.methods.last(), QString("SubmitICloudDriveChallenge"));
        QTRY_COMPARE(client.icloudDriveChallenge(), QString("sms"));
        QVERIFY(client.icloudDriveChallengeHint().isEmpty());
        QVERIFY(service_.complete(server_));
        QTRY_VERIFY(!client.busy());
    }
    void malformedSnapshotClearsActiveICloudChallenge() {
        service_.current = v5Snapshot();
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.icloudDriveAvailable());
        client.beginICloudDriveFiles(accountId, "person@example.invalid",
                                     "PRIMARY_PRIVATE_SENTINEL", false);
        QTRY_COMPARE(service_.methods, QStringList{"BeginICloudDriveFiles"});
        QVERIFY(service_.icloudChallenge(server_, service_.requestId, "two-factor",
                                         "sms-available"));
        QTRY_COMPARE(client.icloudDriveChallenge(), QString("two-factor"));

        service_.current = QStringLiteral("{\"version\":1,\"PRIVATE_SENTINEL\":true}");
        QVERIFY(service_.publish(server_));
        QTRY_VERIFY(!client.available());
        QVERIFY(client.icloudDriveChallenge().isEmpty());
        QVERIFY(client.icloudDriveChallengeHint().isEmpty());
        QVERIFY(!client.busy());
        QVERIFY(!client.errorMessage().contains("PRIVATE_SENTINEL"));
    }
    void experimentalV5AdmissionUnavailableUsesAdapterGuidance() {
        service_.current = v5Snapshot();
        service_.admissionError = QStringLiteral("ProviderUnavailable");
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.icloudDriveAvailable());
        client.beginICloudDriveFiles(accountId, "person@example.invalid",
                                     "PRIMARY_PRIVATE_SENTINEL", false);
        QTRY_VERIFY(!client.busy());
        QVERIFY(client.errorMessage().contains(QStringLiteral("rclone 1.75.1")));
        QVERIFY(!client.errorMessage().contains(QStringLiteral("registration")));
        QVERIFY(!client.errorMessage().contains(QStringLiteral("PRIVATE_ERROR_SENTINEL")));
        QVERIFY(!client.errorMessage().contains(QStringLiteral("PRIMARY_PRIVATE_SENTINEL")));

        QTRY_VERIFY(service_.methods.contains(QStringLiteral("Cancel")));
        service_.methods.clear();
        client.checkFiles(accountId);
        QTRY_VERIFY(!client.busy());
        QVERIFY(service_.methods.contains(QStringLiteral("CheckFiles")));
        QVERIFY(client.errorMessage().contains(QStringLiteral("rclone 1.75.1")));
        QVERIFY(!client.errorMessage().contains(QStringLiteral("registration")));
        QVERIFY(!client.errorMessage().contains(QStringLiteral("PRIVATE_ERROR_SENTINEL")));
    }
    void experimentalV5EmailDependencyAdmissionIsActionable() {
        auto row = v5ICloudAccount();
        row.insert(QStringLiteral("email"), emailConnection(QStringLiteral("icloud")));
        auto services = row.value(QStringLiteral("services")).toObject();
        auto email = services.value(QStringLiteral("email")).toObject();
        email.insert(QStringLiteral("authorization"), QStringLiteral("authorized"));
        email.insert(QStringLiteral("validation"), QStringLiteral("valid"));
        email.insert(QStringLiteral("lastValidated"),
                     QStringLiteral("2026-09-27T12:00:00.000Z"));
        services.insert(QStringLiteral("email"), email);
        row.insert(QStringLiteral("services"), services);
        service_.current = v5Snapshot({row});
        service_.admissionError = QStringLiteral("Error.DependentService");

        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true);
        QTRY_VERIFY(client.available());
        client.disconnectEmail(accountId);
        QTRY_VERIFY(!client.busy());
        QVERIFY(service_.methods.contains(QStringLiteral("DisconnectEmail")));
        QVERIFY(client.errorMessage().contains(QStringLiteral("Remove this account from Emaild")));
        QVERIFY(client.errorMessage().contains(QStringLiteral("Calendar and unrelated services remain unchanged")));
        QVERIFY(!client.errorMessage().contains(QStringLiteral("PRIVATE_ERROR_SENTINEL")));

        service_.methods.clear();
        client.beginMailPassword(accountId, QStringLiteral("icloud"),
            QStringLiteral("imap.mail.me.com"), 993, QStringLiteral("implicit-tls"),
            QStringLiteral("different@example.invalid"), QStringLiteral("MAIL_PRIVATE_SENTINEL"),
            QStringLiteral("smtp.mail.me.com"), 587, QStringLiteral("starttls-required"),
            QStringLiteral("different@example.invalid"), QStringLiteral("MAIL_PRIVATE_SENTINEL"));
        QTRY_VERIFY(!client.busy());
        QVERIFY(service_.methods.contains(QStringLiteral("BeginMailPassword")));
        QVERIFY(client.errorMessage().contains(
            QStringLiteral("Remove any Emaild binding")));
        QVERIFY(!client.errorMessage().contains(QStringLiteral("PRIVATE_ERROR_SENTINEL")));
        QVERIFY(!client.errorMessage().contains(QStringLiteral("MAIL_PRIVATE_SENTINEL")));
    }
    void experimentalV5AvailabilityAndInputGuardsDoNotDispatchSecrets() {
        service_.current = v5Snapshot({v5ICloudAccount()}, false);
        AccountsClient client(bus_, [this](const QUrl &url) { return open(url); });
        client.setActive(true); QTRY_VERIFY(client.available());
        QVERIFY(!client.icloudDriveAvailable());
        client.beginICloudDriveFiles(accountId, "person@example.invalid",
                                     "PRIMARY_PRIVATE_SENTINEL", false);
        QTest::qWait(20); QVERIFY(service_.methods.isEmpty());
        QVERIFY(client.errorMessage().contains("rclone 1.75.1"));
        QVERIFY(!client.errorMessage().contains("PRIMARY_PRIVATE_SENTINEL"));

        service_.current = v5Snapshot(); QVERIFY(service_.publish(server_));
        QTRY_VERIFY(client.icloudDriveAvailable());
        client.beginICloudDriveFiles(accountId, "person:example.invalid",
                                     "PRIMARY_PRIVATE_SENTINEL", false);
        client.beginICloudDriveFiles(accountId, "person@example.invalid", QString{}, false);
        QTest::qWait(20); QVERIFY(service_.methods.isEmpty());
        QVERIFY(!client.errorMessage().contains("PRIMARY_PRIVATE_SENTINEL"));

        service_.current = v5Snapshot({v5ICloudAccount("primary-password-retained")});
        QVERIFY(service_.publish(server_));
        QTRY_COMPARE(client.accounts().first().toMap().value("files").toMap()
            .value("retentionMode").toString(), QString("primary-password-retained"));
        client.beginICloudDriveFiles(accountId, "person@example.invalid", QString{}, true);
        QTRY_COMPARE(service_.methods, QStringList{"BeginICloudDriveFiles"});
        QCOMPARE(service_.args.mid(1), QVariantList({accountId,
            QString("person@example.invalid"), QString{}, true}));
        QVERIFY(service_.complete(server_));
        QTRY_VERIFY(!client.busy());
        QVERIFY(client.notice().contains(QStringLiteral("service/session")));
        QVERIFY(!client.notice().contains(QStringLiteral("Files access verified")));
    }
};
QTEST_GUILESS_MAIN(AccountsClientTest)
#include "accounts_client_test.moc"
