#include "email_client.h"

#include <QDBusConnectionInterface>
#include <QSignalSpy>
#include <QTest>

using HyprShelld::EmailClient;

namespace {

const auto profileId = QStringLiteral("11111111-1111-4111-8111-111111111111");
const auto accountId = QStringLiteral("22222222-2222-4222-8222-222222222222");
const auto connectionId = QStringLiteral("33333333-3333-4333-8333-333333333333");
const auto bindingReceipt = QStringLiteral("44444444-4444-4444-8444-444444444444");
const auto resourceId = QStringLiteral("55555555-5555-4555-8555-555555555555");
const auto identityId = QStringLiteral("66666666-6666-4666-8666-666666666666");

QVariantMap preferences()
{
    return {
        {QStringLiteral("backgroundEnabled"), true},
        {QStringLiteral("remoteImagesDefault"), false},
        {QStringLiteral("notificationPreview"), QStringLiteral("sender")},
        {QStringLiteral("messageListDensity"), QStringLiteral("comfortable")},
        {QStringLiteral("readingPane"), QStringLiteral("right")},
        {QStringLiteral("conversationView"), true},
    };
}

QVariantMap profile()
{
    return {
        {QStringLiteral("profileId"), profileId},
        {QStringLiteral("accountId"), accountId},
        {QStringLiteral("serviceConnectionId"), connectionId},
        {QStringLiteral("providerId"), QStringLiteral("fastmail")},
        {QStringLiteral("displayName"), QStringLiteral("Personal mail")},
        {QStringLiteral("adapterKind"), QStringLiteral("fastmail-jmap-mail")},
        {QStringLiteral("bindingReceipt"), bindingReceipt},
        {QStringLiteral("generation"), QVariant::fromValue<qulonglong>(4)},
        {QStringLiteral("activationState"), QStringLiteral("active")},
        {QStringLiteral("backgroundEnabled"), true},
        {QStringLiteral("allowedResourceIds"), QStringList{resourceId}},
        {QStringLiteral("sendingIdentityIds"), QStringList{identityId}},
        {QStringLiteral("storageHealth"), QStringLiteral("ready")},
        {QStringLiteral("dirtyDraftCount"), QVariant::fromValue<qulonglong>(0)},
        {QStringLiteral("queuedOutboxCount"), QVariant::fromValue<qulonglong>(0)},
        {QStringLiteral("unknownSubmissionCount"), QVariant::fromValue<qulonglong>(0)},
        {QStringLiteral("pendingMutationCount"), QVariant::fromValue<qulonglong>(0)},
    };
}

QVariantMap snapshot(const qulonglong revision = 7)
{
    return {
        {QStringLiteral("version"), 1u},
        {QStringLiteral("revision"), QVariant::fromValue<qulonglong>(revision)},
        {QStringLiteral("state"), QStringLiteral("ready")},
        {QStringLiteral("quiesceGeneration"), QVariant::fromValue<qulonglong>(0)},
        {QStringLiteral("mailState"), QStringLiteral("not-synchronized")},
        {QStringLiteral("preferences"), preferences()},
        {QStringLiteral("profiles"), QVariantList{profile()}},
    };
}

class FakeEmailRuntime final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.Email1")

public:
    explicit FakeEmailRuntime(QVariantMap value = snapshot())
        : snapshot_(std::move(value))
    {
    }

    ~FakeEmailRuntime() override { stop(); }

    bool start()
    {
        auto bus = QDBusConnection::sessionBus();
        if (!bus.registerObject(QStringLiteral("/org/hyprshelld/Email1"), this,
                QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals))
            return false;
        if (!bus.registerService(QStringLiteral("org.hyprshelld.Email1"))) {
            bus.unregisterObject(QStringLiteral("/org/hyprshelld/Email1"));
            return false;
        }
        started_ = true;
        return true;
    }

    void stop()
    {
        if (!started_)
            return;
        auto bus = QDBusConnection::sessionBus();
        bus.unregisterObject(QStringLiteral("/org/hyprshelld/Email1"));
        bus.unregisterService(QStringLiteral("org.hyprshelld.Email1"));
        started_ = false;
    }

    void replaceSnapshot(QVariantMap value)
    {
        snapshot_ = std::move(value);
        emit SnapshotChanged(snapshot_.value(QStringLiteral("revision")).toULongLong());
    }

    QVariantMap lastPreferences;
    QString lastRequestId;
    qulonglong lastExpectedRevision = 0;
    int saveCount = 0;
    int readCount = 0;
    bool failSave = false;
    bool unchangedRevision = false;

public slots:
    QVariantMap GetSnapshot()
    {
        ++readCount;
        return snapshot_;
    }

    qulonglong SetPreferences(const QString &requestId,
                             qulonglong expectedRevision,
                             const QVariantMap &nextPreferences)
    {
        ++saveCount;
        lastRequestId = requestId;
        lastExpectedRevision = expectedRevision;
        lastPreferences = nextPreferences;
        if (failSave)
            return 0;
        if (unchangedRevision)
            return expectedRevision;
        snapshot_.insert(QStringLiteral("preferences"), nextPreferences);
        const auto nextRevision = snapshot_.value(QStringLiteral("revision")).toULongLong() + 1;
        snapshot_.insert(QStringLiteral("revision"), QVariant::fromValue<qulonglong>(nextRevision));
        emit SnapshotChanged(nextRevision);
        return nextRevision;
    }

signals:
    void SnapshotChanged(qulonglong revision);
    void AuthorityChanged(bool available);

private:
    QVariantMap snapshot_;
    bool started_ = false;
};

} // namespace

class EmailClientTest final : public QObject {
    Q_OBJECT

private slots:
    void initTestCase()
    {
        auto bus = QDBusConnection::sessionBus();
        QVERIFY(bus.isConnected());
        const auto names = bus.interface()->activatableServiceNames();
        QVERIFY(names.isValid());
        QCOMPARE(names.value(), QStringList{QStringLiteral("org.freedesktop.DBus")});
    }

    void strictSnapshotProjectsPresentationOnly()
    {
        FakeEmailRuntime runtime;
        QVERIFY(runtime.start());
        EmailClient client(QDBusConnection::sessionBus(), nullptr);
        client.start();
        QTRY_VERIFY_WITH_TIMEOUT(client.ready(), 3000);
        QCOMPARE(client.density(), QStringLiteral("comfortable"));
        QCOMPARE(client.readingPane(), QStringLiteral("right"));
        QCOMPARE(client.profiles().size(), 1);
        QVERIFY(client.folders().isEmpty());
        QVERIFY(client.messages().isEmpty());
        const auto projected = client.profiles().first().toMap();
        QCOMPARE(projected.size(), 4);
        QCOMPARE(projected.value(QStringLiteral("profileId")).toString(), profileId);
        QCOMPARE(projected.value(QStringLiteral("accountName")).toString(), QStringLiteral("Personal mail"));
        QCOMPARE(projected.value(QStringLiteral("statusText")).toString(),
            QStringLiteral("Access enabled · no mail downloaded"));
        QVERIFY(!projected.contains(QStringLiteral("accountId")));
        QVERIFY(!projected.contains(QStringLiteral("serviceConnectionId")));
        QVERIFY(!projected.contains(QStringLiteral("bindingReceipt")));
        for (const auto &value : projected) {
            const auto text = value.toString();
            QVERIFY(!text.contains(accountId));
            QVERIFY(!text.contains(connectionId));
            QVERIFY(!text.contains(bindingReceipt));
        }
    }

    void waitForExplicitStartup()
    {
        EmailClient client(QDBusConnection::sessionBus(), nullptr);
        FakeEmailRuntime runtime;
        QVERIFY(runtime.start());
        runtime.replaceSnapshot(snapshot());
        QTest::qWait(100);
        QCOMPARE(runtime.readCount, 0);
        QVERIFY(!client.ready());
        client.start();
        QTRY_VERIFY_WITH_TIMEOUT(client.ready(), 3000);
        QCOMPARE(runtime.readCount, 1);
    }

    void profileProblemsAreNotReportedAsSuccess()
    {
        auto item = profile();
        item["activationState"] = "pause-unconfirmed";
        item["backgroundEnabled"] = false;
        auto value = snapshot();
        value["profiles"] = QVariantList{item};
        FakeEmailRuntime runtime(value);
        QVERIFY(runtime.start());
        EmailClient client(QDBusConnection::sessionBus(), nullptr);
        client.start();
        QTRY_VERIFY_WITH_TIMEOUT(client.ready(), 3000);
        QVERIFY(client.notice().contains("attention"));
        QVERIFY(!client.notice().contains("is paused"));

        item = profile();
        item["storageHealth"] = "missing";
        value = snapshot(8);
        value["profiles"] = QVariantList{item};
        runtime.replaceSnapshot(value);
        QTRY_COMPARE_WITH_TIMEOUT(client.profiles().first().toMap().value("statusText").toString(),
            QStringLiteral("Local mail storage needs attention"), 3000);
        QVERIFY(client.notice().contains("attention"));
        QVERIFY(!client.notice().contains("is ready"));
    }

    void authorityLossMakesPreferencesReadOnly()
    {
        FakeEmailRuntime runtime;
        QVERIFY(runtime.start());
        EmailClient client(QDBusConnection::sessionBus(), nullptr);
        client.start();
        QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);
        emit runtime.AuthorityChanged(false);
        runtime.replaceSnapshot(snapshot(8));
        QTRY_VERIFY_WITH_TIMEOUT(runtime.readCount >= 2 && !client.busy(), 3000);
        QVERIFY(!client.available());
        QCOMPARE(client.profiles().size(), 1);
        client.save(QStringLiteral("compact"), QStringLiteral("hidden"));
        QCOMPARE(runtime.saveCount, 0);
        emit runtime.AuthorityChanged(true);
        runtime.replaceSnapshot(snapshot(9));
        QTRY_VERIFY_WITH_TIMEOUT(client.available() && !client.busy(), 3000);
        client.save(QStringLiteral("compact"), QStringLiteral("hidden"));
        QTRY_COMPARE_WITH_TIMEOUT(runtime.saveCount, 1, 3000);
        QCOMPARE(runtime.lastExpectedRevision, 9);
    }

    void pausedProfileProjectsTruthfulState()
    {
        auto pausedProfile = profile();
        pausedProfile.insert(QStringLiteral("activationState"), QStringLiteral("paused"));
        pausedProfile.insert(QStringLiteral("backgroundEnabled"), false);
        auto pausedSnapshot = snapshot();
        pausedSnapshot.insert(QStringLiteral("profiles"), QVariantList{pausedProfile});
        FakeEmailRuntime runtime(pausedSnapshot);
        QVERIFY(runtime.start());
        EmailClient client(QDBusConnection::sessionBus(), nullptr);
        client.start();
        QTRY_VERIFY_WITH_TIMEOUT(client.ready(), 3000);
        QCOMPARE(client.profiles().size(), 1);
        QCOMPARE(client.profiles().first().toMap()
                     .value(QStringLiteral("statusText")).toString(),
            QStringLiteral("Paused in Online Accounts"));
        QVERIFY(client.notice().contains(QStringLiteral("paused")));
    }

    void preferenceSavePreservesCompletePrivatePolicy()
    {
        FakeEmailRuntime runtime;
        QVERIFY(runtime.start());
        EmailClient client(QDBusConnection::sessionBus(), nullptr);
        QSignalSpy saved(&client, &EmailClient::saved);
        client.start();
        QTRY_VERIFY_WITH_TIMEOUT(client.ready(), 3000);
        client.save(QStringLiteral("compact"), QStringLiteral("hidden"));
        QTRY_COMPARE_WITH_TIMEOUT(saved.size(), 1, 3000);
        QCOMPARE(runtime.saveCount, 1);
        QCOMPARE(runtime.lastExpectedRevision, 7);
        QCOMPARE(runtime.lastRequestId.size(), 36);
        QCOMPARE(runtime.lastPreferences.size(), 6);
        QCOMPARE(runtime.lastPreferences.value(QStringLiteral("messageListDensity")).toString(),
            QStringLiteral("compact"));
        QCOMPARE(runtime.lastPreferences.value(QStringLiteral("readingPane")).toString(),
            QStringLiteral("hidden"));
        QCOMPARE(runtime.lastPreferences.value(QStringLiteral("backgroundEnabled")).toBool(), true);
        QCOMPARE(runtime.lastPreferences.value(QStringLiteral("remoteImagesDefault")).toBool(), false);
        QCOMPARE(runtime.lastPreferences.value(QStringLiteral("notificationPreview")).toString(),
            QStringLiteral("sender"));
        QCOMPARE(runtime.lastPreferences.value(QStringLiteral("conversationView")).toBool(), true);
        QCOMPARE(client.density(), QStringLiteral("compact"));
        QCOMPARE(client.readingPane(), QStringLiteral("hidden"));
    }

    void invalidPreferenceNeverCrossesTheBus()
    {
        FakeEmailRuntime runtime;
        QVERIFY(runtime.start());
        EmailClient client(QDBusConnection::sessionBus(), nullptr);
        QSignalSpy failed(&client, &EmailClient::saveFailed);
        client.start();
        QTRY_VERIFY_WITH_TIMEOUT(client.ready(), 3000);
        client.save(QStringLiteral("spacious"), QStringLiteral("right"));
        QCOMPARE(failed.size(), 1);
        QCOMPARE(runtime.saveCount, 0);
        QVERIFY(client.errorMessage().contains(QStringLiteral("kept")));
    }

    void changedPreferencesRequireANewRevision()
    {
        FakeEmailRuntime runtime;
        runtime.unchangedRevision = true;
        QVERIFY(runtime.start());
        EmailClient client(QDBusConnection::sessionBus(), nullptr);
        QSignalSpy failed(&client, &EmailClient::saveFailed);
        QSignalSpy saved(&client, &EmailClient::saved);
        client.start();
        QTRY_VERIFY_WITH_TIMEOUT(client.ready(), 3000);
        client.save(client.density(), client.readingPane());
        QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
        QCOMPARE(saved.size(), 1);
        client.save(QStringLiteral("compact"), QStringLiteral("hidden"));
        QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
        QCOMPARE(saved.size(), 1);
        QCOMPARE(failed.size(), 1);
        QCOMPARE(client.density(), QStringLiteral("comfortable"));
    }

    void failedPreferenceSaveSurvivesStatusReload()
    {
        FakeEmailRuntime runtime;
        runtime.failSave = true;
        QVERIFY(runtime.start());
        EmailClient client(QDBusConnection::sessionBus(), nullptr);
        QSignalSpy failed(&client, &EmailClient::saveFailed);
        client.start();
        QTRY_VERIFY_WITH_TIMEOUT(client.ready(), 3000);
        client.save(QStringLiteral("compact"), QStringLiteral("hidden"));
        QTRY_COMPARE_WITH_TIMEOUT(failed.size(), 1, 3000);
        QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
        QVERIFY(client.errorMessage().contains(QStringLiteral("kept")));
        QCOMPARE(client.density(), QStringLiteral("comfortable"));
        QCOMPARE(client.readingPane(), QStringLiteral("right"));
    }

    void malformedReplacementFailsClosed()
    {
        FakeEmailRuntime runtime;
        QVERIFY(runtime.start());
        EmailClient client(QDBusConnection::sessionBus(), nullptr);
        client.start();
        QTRY_VERIFY_WITH_TIMEOUT(client.ready(), 3000);
        auto malformed = snapshot(8);
        malformed.remove(QStringLiteral("mailState"));
        runtime.replaceSnapshot(malformed);
        QTRY_VERIFY_WITH_TIMEOUT(!client.ready(), 3000);
        QVERIFY(client.profiles().isEmpty());
        QVERIFY(client.errorMessage().contains(QStringLiteral("incompatible")));
    }

    void inconsistentSnapshots_data()
    {
        QTest::addColumn<QVariantMap>("value");
        auto value = snapshot();
        value["profiles"] = QStringLiteral("no profiles");
        QTest::newRow("wrong profile type") << value;
        value["profiles"] = QVariantMap{};
        QTest::newRow("map instead of list") << value;
        QTest::newRow("zero revision") << snapshot(0);
        QTest::newRow("older revision") << snapshot(6);
        value = snapshot(8);
        value["quiesceGeneration"] = QVariant::fromValue<qulonglong>(9);
        QTest::newRow("ready with disable generation") << value;
        value = snapshot(8);
        value["state"] = "quiesced";
        QTest::newRow("quiesced without disable generation") << value;
        value = snapshot(8);
        auto item = profile();
        item["generation"] = QVariant::fromValue<qulonglong>(0);
        value["profiles"] = QVariantList{item};
        QTest::newRow("zero profile generation") << value;
        item = profile();
        item["activationState"] = "paused";
        value["profiles"] = QVariantList{item};
        QTest::newRow("paused with background access") << value;
    }

    void inconsistentSnapshots()
    {
        QFETCH(QVariantMap, value);
        FakeEmailRuntime runtime;
        QVERIFY(runtime.start());
        EmailClient client(QDBusConnection::sessionBus(), nullptr);
        client.start();
        QTRY_VERIFY_WITH_TIMEOUT(client.ready(), 3000);
        runtime.replaceSnapshot(value);
        QTRY_VERIFY_WITH_TIMEOUT(runtime.readCount >= 2 && !client.busy(), 3000);
        QVERIFY(!client.ready());
        QVERIFY(client.profiles().isEmpty());
        QVERIFY(client.errorMessage().contains("incompatible"));
        runtime.replaceSnapshot(snapshot(8));
        QTRY_VERIFY_WITH_TIMEOUT(client.ready(), 3000);
    }

    void refreshBurstCoalesces()
    {
        FakeEmailRuntime runtime;
        QVERIFY(runtime.start());
        EmailClient client(QDBusConnection::sessionBus(), nullptr);
        client.start();
        for (int i = 0; i < 10000; ++i)
            client.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
        QVERIFY(client.ready());
        QCOMPARE(runtime.readCount, 2);
    }

    void ownerLossAndReplacementInvalidateImmediately()
    {
        FakeEmailRuntime first;
        QVERIFY(first.start());
        EmailClient client(QDBusConnection::sessionBus(), nullptr);
        client.start();
        QTRY_VERIFY_WITH_TIMEOUT(client.ready(), 3000);
        first.stop();
        QTRY_VERIFY_WITH_TIMEOUT(!client.ready(), 3000);
        QVERIFY(client.profiles().isEmpty());
        QVERIFY(!client.errorMessage().isEmpty());

        auto replacementSnapshot = snapshot(19);
        auto replacementPreferences = preferences();
        replacementPreferences.insert(QStringLiteral("messageListDensity"), QStringLiteral("compact"));
        replacementSnapshot.insert(QStringLiteral("preferences"), replacementPreferences);
        FakeEmailRuntime replacement(replacementSnapshot);
        QVERIFY(replacement.start());
        QTRY_VERIFY_WITH_TIMEOUT(client.ready(), 3000);
        QCOMPARE(client.density(), QStringLiteral("compact"));
        QCOMPARE(client.profiles().size(), 1);
    }

    void missingServiceDoesNotInventAvailability()
    {
        EmailClient client(QDBusConnection::sessionBus(), nullptr);
        client.start();
        QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
        QVERIFY(!client.ready());
        QVERIFY(!client.available());
        QVERIFY(client.profiles().isEmpty());
        QVERIFY(!client.errorMessage().isEmpty());
    }
};

QTEST_GUILESS_MAIN(EmailClientTest)
#include "email_client_test.moc"
