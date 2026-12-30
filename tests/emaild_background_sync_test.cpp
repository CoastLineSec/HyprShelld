#include "emaild/email_engine_service.h"
#include "email/email_client.h"

#include <QDBusPendingCall>
#include <QFileInfo>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

using namespace HyprShelld::Emaild;
using HyprShelld::SyncConditions;
using namespace Qt::StringLiterals;

namespace {

QString id() {
  return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

EmailProfileBinding account(bool allowed = true) {
  return {
      .profileId = id(),
      .accountId = id(),
      .serviceConnectionId = id(),
      .providerId = u"fixture"_s,
      .displayName = u"Personal"_s,
      .adapterKind = u"imap-smtp"_s,
      .bindingReceipt = id(),
      .bindingGeneration = 7,
      .activationState = u"active"_s,
      .backgroundEnabled = allowed,
  };
}

QVariantMap row(const HyprShelld::EmailClient &client, const EmailProfileBinding &binding) {
  const auto profiles = client.profiles();
  for (const auto &item : profiles) {
    if (item.toMap().value(u"profileId"_s) == binding.profileId)
      return item.toMap();
  }
  return {};
}

const SyncConditions online{.online = true, .meteringKnown = true};

} // namespace

class EmaildBackgroundSyncTest final : public QObject {
  Q_OBJECT
  QDBusConnection engine = QDBusConnection::connectToBus(QDBusConnection::SessionBus, u"engine"_s);
  QDBusConnection app = QDBusConnection::connectToBus(QDBusConnection::SessionBus, u"app"_s);

private slots:
  void initTestCase() {
    QVERIFY(engine.registerService(emailBusName));
    QVERIFY(app.registerService(u"org.hyprshelld.EmailApp1"_s));
  }

  void cleanup() { engine.unregisterObject(emailObjectPath); }

  void policyAndRecovery() {
    SyncSchedule check{account(), {}, 42};
    QCOMPARE(check.state(online, true), u"manual"_s);
    QVERIFY(!check.eligible(online, true));
    check.settings.intervalMinutes = 15;
    QCOMPARE(check.state(online, false), u"suspended"_s);
    QCOMPARE(check.state({}, true), u"offline"_s);
    QCOMPARE(check.dueAt(online), 5042);
    SyncConditions network{.online = true};
    QCOMPARE(check.state(network, true), u"unknown-network"_s);
    network.metered = network.meteringKnown = true;
    QCOMPARE(check.state(network, true), u"metered"_s);
    check.settings.allowMetered = true;
    QVERIFY(check.eligible(network, true));
    network.onBattery = true;
    check.complete(1000, 77, 3, {});
    QCOMPARE(check.dueAt(online), 901000);
    QCOMPARE(check.dueAt(network), 1801000);
    check.settings.pauseOnBattery = true;
    QCOMPARE(check.state(network, true), u"battery"_s);
    check.settings.pauseOnBattery = false;
    network.lowBattery = true;
    QCOMPARE(check.state(network, true), u"low-battery"_s);
    network.lowBattery = false;
    network.powerSaver = true;
    QCOMPARE(check.state(network, true), u"power-saver"_s);
    network.sleeping = true;
    QCOMPARE(check.state(network, true), u"sleeping"_s);
    for (const int minutes : {1, 2, 4, 8, 16, 32, 60, 60}) {
      check.complete(500, 0, 0, u"timed-out");
      QCOMPARE(check.dueAt(online), 500 + minutes * 60000);
      QCOMPARE(check.state(online, true), u"retrying"_s);
      QCOMPARE(check.lastSyncUtcMs, 77);
      QCOMPARE(check.newMessages, 3);
    }
    check.complete(600, 0, 0, u"authentication-rejected");
    QCOMPARE(check.state(online, true), u"needs-attention"_s);
    QVERIFY(!check.eligible(online, true));
    check.complete(700, 88, 1, {});
    QCOMPARE(check.state(online, true), u"scheduled"_s);
    QCOMPARE(check.failures, 0);
    QCOMPARE(check.newMessages, 1);
    QCOMPARE(check.dueAt(online), 900700);
    check.continueSoon(1000);
    QCOMPARE(check.dueAt(online), 6000);
    QCOMPARE(check.lastSyncUtcMs, 88);
    check.complete(7000, 90, 4, {});
    QCOMPARE(check.dueAt(online), 907000);
  }

  void clientSettingsAndLifecycle() {
    QTemporaryDir temporary;
    EmailStorage storage(temporary.filePath(u"emaild"_s));
    QVERIFY(storage.open().ok());
    auto first = account();
    const auto second = account();
    const auto denied = account(false);
    for (const auto &profile : {first, second, denied})
      QVERIFY(storage.reconcileProfile(profile).ok());
    const auto hint = storage.rootPath() + u"/background"_s;
    EmailEngineService service(storage, nullptr, [&](const auto &peer) {
      return peer == app.baseService();
    });
    QStringList requests;
    QStringList cancellations;
    EmailEngineService::SyncCompletion complete;
    bool background = false;
    service.setSyncRuntime([&](auto binding, MailboxTarget target, auto finish) {
      requests.append(binding.profileId);
      background = target.background && target.id == u"inbox" && !target.older && !target.read;
      complete = std::move(finish);
      return true;
    }, [&](auto which) { cancellations << which.value_or(u"all"_s); });
    QVERIFY(engine.registerObject(emailObjectPath, &service,
        QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals));
    HyprShelld::EmailClient client(app, nullptr, [&](const auto &, const auto &owner) {
      return owner == engine.baseService();
    });
    QSignalSpy saved(&client, &HyprShelld::EmailClient::syncSettingsSaved);
    QSignalSpy rejected(&client, &HyprShelld::EmailClient::syncSettingsSaveFailed);
    client.start();
    const auto state = [&](const auto &profile) {
      return row(client, profile).value(u"backgroundState"_s).toString();
    };
    QTRY_VERIFY(!client.busy() && state(first) == u"manual");
    QVERIFY(!QFileInfo::exists(hint));
    QVERIFY(!row(client, denied).value(u"backgroundEnabled"_s).toBool());
    client.saveSyncSettings(denied.profileId, 5, true, true);
    client.saveSyncSettings(first.profileId, 9, false, false);
    QCOMPARE(rejected.count(), 2);
    client.saveSyncSettings(first.profileId, 5, false, true);
    QTRY_VERIFY(saved.count() == 1 && !client.busy() && state(first) == u"offline");
    QCOMPARE(row(client, first).value(u"syncInterval"_s).toUInt(), 5u);
    QCOMPARE(state(second), u"manual"_s);
    QVERIFY(QFileInfo::exists(hint));
    QCOMPARE(QFileInfo(hint).size(), 0);
    service.setSyncConditions({.online = true, .metered = true, .meteringKnown = true});
    QTRY_COMPARE(state(first), u"metered"_s);
    client.saveSyncSettings(second.profileId, 30, true, false);
    QTRY_VERIFY(saved.count() == 2 && !client.busy() && state(second) == u"scheduled");
    QTRY_COMPARE_WITH_TIMEOUT(requests.size(), 1, 8000);
    QCOMPARE(requests.last(), second.profileId);
    QVERIFY(background);
    QTRY_COMPARE(state(second), u"checking"_s);
    service.setSyncConditions(online);
    QTest::qWait(60);
    QCOMPARE(requests.size(), 1);
    EmailSyncOutcome result{u"metadata-ready"_s, {}};
    result.newMessageIds = {id(), id()};
    complete(result);
    QTRY_COMPARE(requests.size(), 2);
    QCOMPARE(requests.last(), first.profileId);
    QTRY_COMPARE(row(client, second).value(u"newMessages"_s).toUInt(), 2u);
    QVERIFY(row(client, second).value(u"lastSyncUtcMs"_s).toLongLong() > 0);
    QVERIFY(!service.GetSnapshot().contains(u"newMessages"_s));
    service.setSyncConditions({.online = true, .meteringKnown = true, .onBattery = true});
    QCOMPARE(cancellations, QStringList{first.profileId});
    complete(result); // Late result after cancellation cannot affect the count.
    QTRY_VERIFY(!client.busy() && state(first) == u"battery");
    QCOMPARE(row(client, first).value(u"newMessages"_s).toUInt(), 0u);
    service.setSyncConditions(online);
    QTRY_COMPARE(requests.size(), 3);
    complete({u"degraded"_s, u"timed-out"_s});
    QTRY_VERIFY(!client.busy() && state(first) == u"retrying");
    QTest::qWait(60);
    QCOMPARE(requests.size(), 3);
    // An explicit refresh bypasses automatic cost limits and clears backoff.
    auto manual = QDBusMessage::createMethodCall(emailBusName, emailObjectPath,
                                                 emailBusName, u"RequestSync"_s);
    manual.setArguments({id(), first.profileId, first.bindingReceipt, first.bindingGeneration});
    app.asyncCall(manual);
    QTRY_COMPARE(requests.size(), 4);
    QVERIFY(!background);
    service.setSyncConditions({.online = true, .metered = true, .meteringKnown = true});
    QCOMPARE(cancellations.size(), 1);
    complete({u"metadata-ready"_s, {}});
    QTRY_VERIFY(!client.busy() && state(first) == u"metered"
                && row(client, first).value(u"lastSyncUtcMs"_s).toLongLong() > 0);
    service.setSyncConditions(online);
    QTRY_VERIFY(!client.busy() && state(first) == u"scheduled");
    client.saveSyncSettings(second.profileId, 0, false, false);
    QTRY_VERIFY(saved.count() == 3 && !client.busy() && state(second) == u"manual");
    QVERIFY(QFileInfo::exists(hint));
    client.saveSyncSettings(first.profileId, 0, false, false);
    QTRY_VERIFY(saved.count() == 4 && !client.busy() && state(first) == u"manual");
    QVERIFY(!QFileInfo::exists(hint));
    service.setAuthorityAvailable(false);
    QTRY_VERIFY(!row(client, first).value(u"syncEligible"_s).toBool());
    QVERIFY(!row(client, second).contains(u"newMessages"_s));
  }

  void backgroundRevocationDoesNotResumeAStoppedSchedule() {
    QTemporaryDir temporary;
    EmailStorage storage(temporary.filePath(u"emaild"_s));
    QVERIFY(storage.open().ok());
    auto profile = account();
    QVERIFY(storage.reconcileProfile(profile).ok());
    const ProfileScope scope{profile.profileId, profile.bindingReceipt, profile.bindingGeneration};
    QVERIFY(storage.setSyncSettings(scope, {15, true, false, true, u"sender"_s}).ok());
    EmailEngineService service(storage);
    int checks = 0, cancelled = 0;
    service.setSyncRuntime([&](auto, MailboxTarget target, auto) {
      checks += target.background;
      return true;
    }, [&](auto which) { cancelled += which == profile.profileId; });
    service.setSyncConditions(online);
    QTRY_COMPARE_WITH_TIMEOUT(checks, 1, 8000);
    for (const auto enable : {false, true}) {
      profile.backgroundEnabled = enable;
      QVERIFY(storage.reconcileProfile(profile).ok());
      emit service.SnapshotChanged(storage.snapshot().revision);
      if (!enable)
        QTRY_VERIFY(cancelled > 0);
    }
    const auto settings = storage.snapshot().profiles.first().syncSettings;
    QCOMPARE(settings.intervalMinutes, 0);
    QVERIFY(!settings.notificationsEnabled);
    QCOMPARE(checks, 1);
  }

  void automaticChecksWithoutApplication() {
    QTemporaryDir temporary;
    EmailStorage storage(temporary.filePath(u"emaild"_s));
    QVERIFY(storage.open().ok());
    QVERIFY(app.unregisterService(u"org.hyprshelld.EmailApp1"_s));
    const auto profile = account();
    QVERIFY(storage.reconcileProfile(profile).ok());
    QVERIFY(storage.setSyncSettings({profile.profileId, profile.bindingReceipt, 7},
                                    {60, false, false}).ok());
    EmailEngineService service(storage);
    int attempts = 0;
    service.setAuthorityAvailable(false);
    service.setSyncRuntime([&](auto, auto, auto) { ++attempts; return false; }, {});
    service.setSyncConditions(online);
    QCOMPARE(attempts, 0);
    service.setAuthorityAvailable(true);
    QTRY_COMPARE_WITH_TIMEOUT(attempts, 1, 8000);
    service.setSyncConditions({});
    service.setSyncConditions(online);
    QTest::qWait(100);
    QCOMPARE(attempts, 1);
  }
};

QTEST_GUILESS_MAIN(EmaildBackgroundSyncTest)
#include "emaild_background_sync_test.moc"
