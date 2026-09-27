#include <QDBusConnectionInterface>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusReply>
#include <QDBusVirtualObject>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QUuid>
#include <QXmlStreamReader>
#include <QtTest>

namespace {
const QString service = QStringLiteral("org.hyprshelld.Accounts1");
const QString path = QStringLiteral("/org/hyprshelld/Accounts1");
const QString vaultService = QStringLiteral("org.freedesktop.secrets");
const QString vaultPath = QStringLiteral("/org/freedesktop/secrets");
const QString server = QStringLiteral("https://cloud.example.invalid/nextcloud");

QString uuid() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }

// A private fixture holds the initial keyring session exchange. It never
// supplies a session, credential or Ready result, so provider HTTP cannot start.
class HeldVault final : public QDBusVirtualObject {
public:
    int opens = 0;
    QString introspect(const QString &) const override {
        return QStringLiteral(R"(<interface name="org.freedesktop.Secret.Service">
          <method name="OpenSession"><arg type="s" direction="in"/>
          <arg type="v" direction="in"/><arg type="v" direction="out"/>
          <arg type="o" direction="out"/></method>
          <property name="Collections" type="ao" access="read"/>
        </interface>)");
    }
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &bus) override {
        if (message.interface() == "org.freedesktop.DBus.Properties" && message.member() == "GetAll") {
            const QVariantMap properties{{"Collections", QVariant::fromValue(QList<QDBusObjectPath>{})}};
            bus.send(message.createReply(QVariantList{properties}));
            return true;
        }
        if (message.interface() == "org.freedesktop.Secret.Service" && message.member() == "OpenSession") {
            ++opens;
            message.setDelayedReply(true);
            return true;
        }
        return false;
    }
};
}

class AccountsSignalReceiver final : public QObject {
    Q_OBJECT
public slots:
    void finished(const QString &id, const QString &code, const QString &accountId) {
        emit operation(id, code, accountId);
    }
    void authorization(const QString &id, const QString &url) { emit browser(id, url); }
signals:
    void operation(const QString &id, const QString &code, const QString &accountId);
    void browser(const QString &id, const QString &url);
};

class AccountsDbusTest final : public QObject {
    Q_OBJECT
    QDBusConnection bus_ = QDBusConnection::sessionBus();
    QDBusConnection observer_{QStringLiteral("accounts-contract-observer")};
    QProcess daemon_;
    QTemporaryDir directory_;
    HeldVault vault_;
    bool privateBus_ = false;
    bool fixtureRegistered_ = false;
    AccountsSignalReceiver ownerSignals_, observerSignals_;

    QDBusMessage invoke(const QString &method, const QVariantList &arguments = {},
                        const QDBusConnection *connection = nullptr) const {
        auto request = QDBusMessage::createMethodCall(service, path, service, method);
        request.setArguments(arguments);
        return (connection ? *connection : bus_).call(request, QDBus::Block, 2000);
    }
    QJsonObject snapshot() const {
        const QDBusReply<QString> reply = invoke("GetSnapshot");
        return QJsonDocument::fromJson(reply.value().toUtf8()).object();
    }
    QString registry() const {
        return directory_.filePath(QStringLiteral("data/hyprshelld/accounts/accounts.json"));
    }
    bool subscribe(QDBusConnection &connection, AccountsSignalReceiver *receiver) {
        return connection.connect(service, path, service, "OperationFinished", receiver,
                                  SLOT(finished(QString,QString,QString))) &&
               connection.connect(service, path, service, "AuthorizationRequired", receiver,
                                  SLOT(authorization(QString,QString)));
    }
    void installHeldVault() {
        QVERIFY(!bus_.interface()->isServiceRegistered(vaultService).value());
        QVERIFY(bus_.registerVirtualObject(vaultPath, &vault_));
        QVERIFY(bus_.registerService(vaultService));
        fixtureRegistered_ = true;
    }

private slots:
    void initTestCase() {
        QVERIFY(directory_.isValid());
        QVERIFY(bus_.isConnected());
        QCOMPARE(bus_.interface()->activatableServiceNames().value(), QStringList{"org.freedesktop.DBus"});
        QVERIFY(!bus_.interface()->isServiceRegistered(service).value());
        QVERIFY(!bus_.interface()->isServiceRegistered(vaultService).value());
        privateBus_ = true;
        qDBusRegisterMetaType<QList<QDBusObjectPath>>();
        observer_ = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "accounts-contract-observer");
        QVERIFY(observer_.isConnected());
        QVERIFY(observer_.baseService() != bus_.baseService());
        QVERIFY(subscribe(bus_, &ownerSignals_));
        QVERIFY(subscribe(observer_, &observerSignals_));
        auto environment = QProcessEnvironment::systemEnvironment();
        for (const auto &key : {"HOME", "XDG_CONFIG_HOME", "XDG_STATE_HOME", "XDG_CACHE_HOME", "XDG_RUNTIME_DIR"})
            environment.insert(key, directory_.path());
        environment.insert("XDG_DATA_HOME", directory_.filePath("data"));
        environment.remove("WAYLAND_DISPLAY");
        environment.remove("DISPLAY");
        environment.remove("HYPRLAND_INSTANCE_SIGNATURE");
        daemon_.setProcessEnvironment(environment);
        daemon_.start(QStringLiteral(ACCOUNTSD_EXECUTABLE), {});
        QVERIFY(daemon_.waitForStarted(2000));
        QTRY_VERIFY(bus_.interface()->isServiceRegistered(service).value());
        QTRY_COMPARE(snapshot().value("storeState").toString(), QString("ready"));
    }

    void exactPublicContractAndQuietReads() {
        auto request = QDBusMessage::createMethodCall(service, path, "org.freedesktop.DBus.Introspectable", "Introspect");
        const QDBusReply<QString> reply = bus_.call(request);
        QVERIFY(reply.isValid());
        QXmlStreamReader xml(reply.value());
        QString currentInterface;
        QSet<QString> methods, signalNames, properties;
        QMap<QString, QStringList> arguments, argumentNames;
        QString currentMember;
        while (!xml.atEnd()) {
            xml.readNext();
            if (xml.isStartElement()) {
                const auto tag = xml.name();
                if (tag == u"interface") currentInterface = xml.attributes().value("name").toString();
                if (currentInterface != service) continue;
                if (tag == u"method" || tag == u"signal" || tag == u"property") {
                    currentMember = xml.attributes().value("name").toString();
                    if (tag == u"method") methods.insert(currentMember);
                    else if (tag == u"signal") signalNames.insert(currentMember);
                    else properties.insert(currentMember);
                } else if (tag == u"arg") {
                    arguments[currentMember].append(xml.attributes().value("type").toString()
                        + ':' + xml.attributes().value("direction").toString());
                    argumentNames[currentMember].append(
                        xml.attributes().value("name").toString());
                }
            } else if (xml.isEndElement() && xml.name() == u"interface") currentInterface.clear();
        }
        QVERIFY(!xml.hasError());
        QCOMPARE(methods, QSet<QString>({"GetSnapshot", "BeginNextcloud", "BeginGoogle", "BeginMicrosoft", "BeginFastmail", "BeginServiceAuthorization", "BeginDropboxFiles", "BeginProtonBridgeEmail", "BeginProtonDriveFiles", "BeginCalDav", "ConnectCalendars", "CheckCalendars", "DisconnectCalendars", "BeginMailPassword", "CheckEmail", "DisconnectEmail", "ConnectFiles", "CheckFiles", "DisconnectFiles", "CheckAccount", "SetCalendarSharing", "RequestCalendarAuthentication", "RemoveAccount", "Cancel"}));
        QCOMPARE(signalNames, QSet<QString>({"SnapshotChanged", "AuthorizationRequired", "OperationFinished"}));
        QVERIFY(properties.isEmpty());
        QCOMPARE(arguments["GetSnapshot"], QStringList({"s:out"}));
        QCOMPARE(arguments["BeginNextcloud"], QStringList({"s:in", "s:in", "s:in", "b:out"}));
        QCOMPARE(arguments["BeginGoogle"], QStringList({"s:in", "s:in", "b:out"}));
        QCOMPARE(arguments["BeginMicrosoft"], QStringList({"s:in", "s:in", "b:out"}));
        QCOMPARE(arguments["BeginFastmail"], QStringList({"s:in", "s:in", "b:out"}));
        QCOMPARE(arguments["BeginServiceAuthorization"], QStringList({"s:in", "s:in", "s:in", "b:out"}));
        QCOMPARE(argumentNames["BeginServiceAuthorization"], QStringList({"requestId", "accountId", "serviceKind", "accepted"}));
        QCOMPARE(arguments["BeginDropboxFiles"], QStringList({"s:in", "s:in", "b:out"}));
        QCOMPARE(argumentNames["BeginDropboxFiles"], QStringList({"requestId", "reconnectAccountId", "accepted"}));
        QCOMPARE(arguments["BeginProtonBridgeEmail"], QStringList({"s:in", "s:in", "s:in", "s:in",
            "i:in", "s:in", "i:in", "s:in", "s:in", "b:out"}));
        QCOMPARE(argumentNames["BeginProtonBridgeEmail"], QStringList({"requestId", "reconnectAccountId",
            "mailboxIdentity", "bridgePassword", "imapPort", "imapSecurity", "smtpPort",
            "smtpSecurity", "certificateSha256", "accepted"}));
        QCOMPARE(arguments["BeginProtonDriveFiles"], QStringList({"s:in", "s:in", "b:out"}));
        QCOMPARE(argumentNames["BeginProtonDriveFiles"], QStringList({"requestId", "reconnectAccountId", "accepted"}));
        QCOMPARE(arguments["BeginCalDav"], QStringList({"s:in", "s:in", "s:in", "s:in", "s:in", "s:in", "b:out"}));
        QCOMPARE(arguments["ConnectCalendars"], QStringList({"s:in", "s:in", "s:in", "s:in", "b:out"}));
        QCOMPARE(arguments["CheckCalendars"], QStringList({"s:in", "s:in", "b:out"}));
        QCOMPARE(arguments["DisconnectCalendars"], QStringList({"s:in", "s:in", "b:out"}));
        QCOMPARE(argumentNames["DisconnectCalendars"], QStringList({"requestId", "accountId", "accepted"}));
        QCOMPARE(arguments["BeginMailPassword"], QStringList({"s:in", "s:in", "s:in", "s:in", "i:in", "s:in", "s:in", "s:in", "s:in", "i:in", "s:in", "s:in", "s:in", "b:out"}));
        QCOMPARE(arguments["CheckEmail"], QStringList({"s:in", "s:in", "b:out"}));
        QCOMPARE(arguments["DisconnectEmail"], QStringList({"s:in", "s:in", "b:out"}));
        QCOMPARE(arguments["ConnectFiles"], QStringList({"s:in", "s:in", "s:in", "s:in", "s:in", "s:in", "b:out"}));
        QCOMPARE(arguments["CheckFiles"], QStringList({"s:in", "s:in", "b:out"}));
        QCOMPARE(arguments["DisconnectFiles"], QStringList({"s:in", "s:in", "b:out"}));
        QCOMPARE(argumentNames["BeginMailPassword"], QStringList({"requestId", "accountId",
            "provider", "incomingHost", "incomingPort", "incomingSecurity", "incomingLogin",
            "incomingPassword", "outgoingHost", "outgoingPort", "outgoingSecurity",
            "outgoingLogin", "outgoingPassword", "accepted"}));
        QCOMPARE(argumentNames["CheckEmail"], QStringList({"requestId", "accountId", "accepted"}));
        QCOMPARE(argumentNames["DisconnectEmail"], QStringList({"requestId", "accountId", "accepted"}));
        QCOMPARE(argumentNames["ConnectFiles"], QStringList({"requestId", "accountId", "provider",
            "server", "loginName", "appPassword", "accepted"}));
        QCOMPARE(argumentNames["CheckFiles"], QStringList({"requestId", "accountId", "accepted"}));
        QCOMPARE(argumentNames["DisconnectFiles"], QStringList({"requestId", "accountId", "accepted"}));
        QCOMPARE(arguments["CheckAccount"], QStringList({"s:in", "s:in", "b:out"}));
        QCOMPARE(arguments["RemoveAccount"], QStringList({"s:in", "s:in", "b:out"}));
        QCOMPARE(arguments["Cancel"], QStringList({"s:in", "b:out"}));
        QCOMPARE(arguments["SnapshotChanged"], QStringList({"s:"}));
        QCOMPARE(arguments["AuthorizationRequired"], QStringList({"s:", "s:"}));
        QCOMPARE(arguments["OperationFinished"], QStringList({"s:", "s:", "s:"}));
        for (const auto &member : {"operationCompleted", "authorizationRequested", "loginAuthenticated"})
            QVERIFY(!reply.value().contains(member));
        const auto first = snapshot();
        QCOMPARE(first.value("version").toInt(), 1);
        QCOMPARE(first.value("serviceModelVersion").toInt(), 4);
        for (const auto &key : {"googleAvailable", "microsoftAvailable", "fastmailAvailable", "dropboxAvailable",
                 "protonMailAvailable", "protonDriveAvailable"})
            QVERIFY(first.value(key).isBool());
        QVERIFY(first.value("accounts").toArray().isEmpty());
        QVERIFY(!first.value("busy").toBool());
        QCOMPARE(first, snapshot());
        QVERIFY(!QFileInfo::exists(registry()));
        QVERIFY(!bus_.interface()->isServiceRegistered(vaultService).value());
        const auto names = bus_.interface()->registeredServiceNames().value();
        for (const auto &name : {"org.hyprshelld.Config1", "org.hyprshelld.Coordinator1", "org.freedesktop.systemd1"})
            QVERIFY(!names.contains(name));
    }

    void invalidArgumentsNeverCreateAccountOrAuthorization() {
        QSignalSpy browser(&ownerSignals_, &AccountsSignalReceiver::browser);
        const auto invalidId = QStringLiteral("invalid-private-sentinel");
        for (const auto &request : QList<QPair<QString, QVariantList>>{
                 {"BeginNextcloud", {invalidId, server, ""}},
                 {"BeginNextcloud", {uuid(), "http://cloud.example.invalid", ""}},
                 {"BeginNextcloud", {uuid(), "https://user:private-secret@cloud.example.invalid", ""}},
                 {"BeginNextcloud", {uuid(), server, uuid()}},
                 {"BeginCalDav", {uuid(), "icloud", "https://evil.example.invalid", "user", "private-secret", ""}},
                 {"BeginCalDav", {uuid(), "yahoo", "", "user", "", ""}},
                 {"ConnectCalendars", {uuid(), uuid(), "", ""}},
                 {"CheckCalendars", {uuid(), uuid()}},
                 {"DisconnectCalendars", {uuid(), uuid()}},
                 {"BeginServiceAuthorization", {invalidId, uuid(), "calendar"}},
                 {"BeginServiceAuthorization", {uuid(), uuid(), "calendar"}},
                 {"BeginServiceAuthorization", {uuid(), uuid(), "contacts"}},
                 {"BeginMailPassword", {invalidId, "", "fastmail", "imap.fastmail.com", 993,
                     "implicit-tls", "user", "private-secret", "smtp.fastmail.com", 465,
                     "implicit-tls", "user", "private-secret"}},
                 {"CheckEmail", {uuid(), uuid()}},
                 {"DisconnectEmail", {uuid(), uuid()}},
                 {"ConnectFiles", {invalidId, "", "fastmail", "", "user", "private-secret"}},
                 {"CheckFiles", {uuid(), uuid()}},
                 {"DisconnectFiles", {uuid(), uuid()}},
                 {"CheckAccount", {uuid(), uuid()}}, {"RemoveAccount", {uuid(), uuid()}}}) {
            const auto reply = invoke(request.first, request.second);
            QCOMPARE(reply.type(), QDBusMessage::ErrorMessage);
            QCOMPARE(reply.errorName(), service + ".Error.InvalidRequest");
            QVERIFY(!reply.errorMessage().contains("private"));
        }
        const QDBusReply<bool> cancel = invoke("Cancel", {uuid()});
        QVERIFY(cancel.isValid());
        QVERIFY(!cancel.value());
        QCOMPARE(browser.size(), 0);
        QVERIFY(!QFileInfo::exists(registry()));
        QVERIFY(snapshot().value("accounts").toArray().isEmpty());
        QVERIFY(!snapshot().value("busy").toBool());
    }

    void protonMethodsFailClosedBeforeAnyAccountOrAuthorizationSideEffect() {
        QSignalSpy browser(&ownerSignals_, &AccountsSignalReceiver::browser);
        QSignalSpy finished(&ownerSignals_, &AccountsSignalReceiver::operation);
        const auto before = snapshot();
        const auto invalidId = QStringLiteral("invalid-private-sentinel");
        const auto bridge = invoke("BeginProtonBridgeEmail", {invalidId, "", "sample@example.invalid",
            "private-secret", 1143, "starttls-required", 1025, "starttls-required", QString(64, u'a')});
        QCOMPARE(bridge.type(), QDBusMessage::ErrorMessage);
        QCOMPARE(bridge.errorName(), service + (before.value("protonMailAvailable").toBool()
            ? ".Error.InvalidRequest" : ".Error.ProviderUnavailable"));
        QVERIFY(!bridge.errorMessage().contains("private"));

        const auto drive = invoke("BeginProtonDriveFiles", {invalidId, ""});
        QCOMPARE(drive.type(), QDBusMessage::ErrorMessage);
        QCOMPARE(drive.errorName(), service + (before.value("protonDriveAvailable").toBool()
            ? ".Error.InvalidRequest" : ".Error.ProviderUnavailable"));
        QVERIFY(!drive.errorMessage().contains("private"));

        const auto malformed = invoke("BeginProtonBridgeEmail", {uuid(), "", "sample@example.invalid",
            "private-secret", 1143, "starttls-required", 1025, "starttls-required", QString(63, u'a')});
        QCOMPARE(malformed.type(), QDBusMessage::ErrorMessage);
        QCOMPARE(malformed.errorName(), service + (before.value("protonMailAvailable").toBool()
            ? ".Error.InvalidRequest" : ".Error.ProviderUnavailable"));
        QVERIFY(!malformed.errorMessage().contains("private"));

        QCOMPARE(browser.size(), 0); QCOMPARE(finished.size(), 0);
        QCOMPARE(snapshot(), before); QVERIFY(!QFileInfo::exists(registry()));
    }

    void unconfiguredGoogleNeverOpensVaultOrBrowser_data() {
        QTest::addColumn<QString>("provider");
        QTest::newRow("google") << QString("Google");
        QTest::newRow("microsoft") << QString("Microsoft");
        QTest::newRow("fastmail") << QString("Fastmail");
        QTest::newRow("dropbox") << QString("DropboxFiles");
    }
    void unconfiguredGoogleNeverOpensVaultOrBrowser() {
        QFETCH(QString, provider);
        const auto before = snapshot();
        const auto availableKey = provider == "DropboxFiles" ? QStringLiteral("dropboxAvailable") : provider.toLower() + "Available";
        QVERIFY(before.value(availableKey).isBool());
        if (before.value(availableKey).toBool())
            QSKIP("This build has a provider registration; missing-registration behavior is covered by the service fixture.");
        QSignalSpy browser(&ownerSignals_, &AccountsSignalReceiver::browser);
        QSignalSpy finished(&ownerSignals_, &AccountsSignalReceiver::operation);
        const auto reply = invoke("Begin" + provider, {uuid(), ""});
        QCOMPARE(reply.type(), QDBusMessage::ErrorMessage);
        QCOMPARE(reply.errorName(), service + ".Error.ProviderUnavailable");
        QCOMPARE(snapshot(), before);
        QCOMPARE(browser.size(), 0);
        QCOMPARE(finished.size(), 0);
        QVERIFY(!QFileInfo::exists(registry()));
        QVERIFY(!bus_.interface()->isServiceRegistered(vaultService).value());
    }

    void secondProcessCannotReplaceOwnerOrWriteRecords() {
        const auto owner = bus_.interface()->serviceOwner(service).value();
        QProcess second;
        second.setProcessEnvironment(daemon_.processEnvironment());
        second.start(QStringLiteral(ACCOUNTSD_EXECUTABLE), {});
        QVERIFY(second.waitForStarted(2000));
        QVERIFY(second.waitForFinished(2000));
        QCOMPARE(second.exitStatus(), QProcess::NormalExit);
        QCOMPARE(second.exitCode(), 1);
        QCOMPARE(bus_.interface()->serviceOwner(service).value(), owner);
        QVERIFY(!QFileInfo::exists(registry()));
        QCOMPARE(daemon_.state(), QProcess::Running);
        const auto diagnostics = second.readAllStandardError() + second.readAllStandardOutput();
        QVERIFY(!diagnostics.contains("cloud.example.invalid"));
    }

    void missingVaultFailureIsTargetedAndNeverStartsProvider() {
        QSignalSpy finished(&ownerSignals_, &AccountsSignalReceiver::operation);
        QSignalSpy leaked(&observerSignals_, &AccountsSignalReceiver::operation);
        QSignalSpy browser(&ownerSignals_, &AccountsSignalReceiver::browser);
        QSignalSpy leakedBrowser(&observerSignals_, &AccountsSignalReceiver::browser);
        const auto id = uuid();
        const QDBusReply<bool> accepted = invoke("BeginNextcloud", {id, server, ""});
        QVERIFY2(accepted.isValid(), qPrintable(accepted.error().message()));
        QVERIFY(accepted.value());
        QTRY_COMPARE(finished.size(), 1);
        QCOMPARE(finished[0], QVariantList({id, QStringLiteral("vault-unavailable"), QString{}}));
        QTest::qWait(30);
        QCOMPARE(leaked.size(), 0);
        QCOMPARE(browser.size(), 0);
        QCOMPARE(leakedBrowser.size(), 0);
        QVERIFY(!bus_.interface()->isServiceRegistered(vaultService).value());
        QVERIFY(!QFileInfo::exists(registry()));
        QVERIFY(!snapshot().value("busy").toBool());
    }

    void foreignCancellationCannotStopAnOwnersVaultRequest() {
        installHeldVault();
        QSignalSpy finished(&ownerSignals_, &AccountsSignalReceiver::operation);
        QSignalSpy leaked(&observerSignals_, &AccountsSignalReceiver::operation);
        QSignalSpy browser(&ownerSignals_, &AccountsSignalReceiver::browser);
        const auto id = uuid();
        const int before = vault_.opens;
        QVERIFY(!snapshot().value("busy").toBool());
        QVERIFY(snapshot().value("accounts").toArray().isEmpty());
        QTest::qWait(30);
        QCOMPARE(vault_.opens, before);
        const QDBusReply<bool> accepted = invoke("BeginNextcloud", {id, server, ""});
        QVERIFY(accepted.isValid() && accepted.value());
        QTRY_COMPARE(vault_.opens, before + 1);
        const QDBusReply<bool> refused = invoke("Cancel", {id}, &observer_);
        QVERIFY(refused.isValid());
        QVERIFY(!refused.value());
        QVERIFY(snapshot().value("busy").toBool());
        const QDBusReply<bool> cancelled = invoke("Cancel", {id});
        QVERIFY(cancelled.isValid() && cancelled.value());
        QTRY_COMPARE(finished.size(), 1);
        QCOMPARE(finished[0], QVariantList({id, QStringLiteral("cancelled"), QString{}}));
        QTest::qWait(30);
        QCOMPARE(leaked.size(), 0);
        QCOMPARE(browser.size(), 0);
        QVERIFY(!snapshot().value("busy").toBool());
        QVERIFY(!QFileInfo::exists(registry()));
    }

    void ownerLossCancelsPendingSignIn() {
        QVERIFY(fixtureRegistered_);
        QSignalSpy leaked(&observerSignals_, &AccountsSignalReceiver::operation);
        QSignalSpy browser(&observerSignals_, &AccountsSignalReceiver::browser);
        const int before = vault_.opens;
        const auto id = uuid();
        const QString connectionName = "accounts-disappearing-owner";
        {
            auto transient = QDBusConnection::connectToBus(QDBusConnection::SessionBus, connectionName);
            QVERIFY(transient.isConnected());
            const QDBusReply<bool> accepted = invoke("BeginNextcloud", {id, server, ""}, &transient);
            QVERIFY(accepted.isValid() && accepted.value());
            QTRY_COMPARE(vault_.opens, before + 1);
            QVERIFY(snapshot().value("busy").toBool());
            QDBusConnection::disconnectFromBus(connectionName);
        }
        QTRY_VERIFY(!snapshot().value("busy").toBool());
        QCOMPARE(leaked.size(), 0);
        QCOMPARE(browser.size(), 0);
        QVERIFY(!QFileInfo::exists(registry()));
        QVERIFY(snapshot().value("accounts").toArray().isEmpty());
    }

    void cleanupTestCase() {
        if (daemon_.state() != QProcess::NotRunning) {
            daemon_.terminate();
            if (!daemon_.waitForFinished(2000)) { daemon_.kill(); daemon_.waitForFinished(2000); }
        }
        const auto diagnostics = daemon_.readAllStandardError() + daemon_.readAllStandardOutput();
        QVERIFY(!diagnostics.contains("private-secret"));
        QVERIFY(!diagnostics.contains("cloud.example.invalid"));
        QVERIFY(!diagnostics.contains("invalid-private-sentinel"));
        if (privateBus_) {
            QTRY_VERIFY(!bus_.interface()->isServiceRegistered(service).value());
            if (fixtureRegistered_) {
                bus_.unregisterService(vaultService);
                bus_.unregisterObject(vaultPath);
            }
            QDBusConnection::disconnectFromBus("accounts-contract-observer");
        }
    }
};

QTEST_GUILESS_MAIN(AccountsDbusTest)
#include "accounts_dbus_test.moc"
