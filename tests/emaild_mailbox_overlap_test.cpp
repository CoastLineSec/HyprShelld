#include "emaild_mailbox_fixture.h"

#include <QRandomGenerator>

#include <utility>

using namespace MailboxFixture;

class EmaildMailboxOverlapTest final : public EmaildMailboxFixture {
  Q_OBJECT

private slots:
  void coveredAutomaticCheckFinishes_data();
  void coveredAutomaticCheckFinishes();
  void mixedOperations_data();
  void mixedOperations();
  void overlappingResults_data();
  void overlappingResults();
  void interruptedLifecycle_data();
  void interruptedLifecycle();
  void sendAndCheckResults_data();
  void sendAndCheckResults();
  void readWaitingForSendDoesNotBlockChecks_data();
  void readWaitingForSendDoesNotBlockChecks();
};

void EmaildMailboxOverlapTest::coveredAutomaticCheckFinishes_data() {
  QTest::addColumn<bool>("manual");
  QTest::addColumn<bool>("refused");
  QTest::newRow("superseded") << true << false;
  QTest::newRow("offline") << false << false;
  QTest::newRow("failed-then-offline") << true << true;
}

void EmaildMailboxOverlapTest::coveredAutomaticCheckFinishes() {
  QFETCH(bool, manual);
  QFETCH(bool, refused);
  QTemporaryDir temp;
  EmailStorage storage(temp.filePath("mail"));
  QVERIFY(storage.open().ok());
  const auto profile = binding(QStringLiteral("fixture"));
  QVERIFY(storage.reconcileProfile(profile).ok());
  QVERIFY(storage.setSyncSettings({profile.profileId, profile.bindingReceipt, 7}, {15, false, false}).ok());
  EmailEngineService service(storage, nullptr, [&](const QString &owner) { return owner == app.baseService(); });
  QVERIFY(engine.registerObject(emailObjectPath, &service, QDBusConnection::ExportAllSlots));
  QSignalSpy changes(&service, &EmailEngineService::MailboxChanged);
  MailboxTarget active;
  EmailEngineService::SyncCompletion finish;
  service.setSyncRuntime([&](auto, MailboxTarget target, auto done) {
    active = target;
    finish = std::move(done);
    return true;
  }, {});
  service.setSyncConditions({.online = true, .meteringKnown = true});
  QTRY_VERIFY_WITH_TIMEOUT(active.background, 8000);
  active.check->interactive();
  QTRY_VERIFY(active.check->ready);
  if (manual)
    QCOMPARE(requestSync(profile).value("state").toString(), u"queued");
  else
    active.check->yieldRequested = true;
  changes.clear();
  EmailSyncOutcome resume;
  resume.nextTurn = CheckTurn::NewMail;
  finish(resume);
  if (manual) {
    QTRY_VERIFY(!active.background);
    if (refused) {
      finish({QStringLiteral("degraded"), QStringLiteral("timed-out")});
      QTRY_COMPARE(changes.size(), 1);
      service.setSyncConditions({});
      QCOMPARE(changes.size(), 1);
      QCOMPARE(changes.last()[1].toString(), u"degraded");
      QCOMPARE(changes.last()[2].toString(), u"timed-out");
      const auto mailbox = call("GetMailbox", {profile.profileId, QString{}, 10u});
      QCOMPARE(mailbox["state"].toString(), u"degraded");
      QCOMPARE(mailbox["errorCode"].toString(), u"timed-out");
      return;
    }
    finish({QStringLiteral("metadata-ready"), {}});
  } else {
    QTRY_VERIFY(!active.check->yieldRequested);
    service.setSyncConditions({});
  }
  QTRY_COMPARE(changes.size(), 1);
  QCOMPARE(changes.first().at(1).toString(), manual ? "metadata-ready" : "cancelled");
}

void EmaildMailboxOverlapTest::mixedOperations_data() {
  QTest::addColumn<uint>("seedValue");
  for (uint i = 0; i < 16; ++i)
    QTest::addRow("run-%u", i) << (0xa561177u + i);
}

void EmaildMailboxOverlapTest::mixedOperations() {
  QFETCH(uint, seedValue);
  QRandomGenerator random(seedValue);
  QTemporaryDir temp;
  EmailStorage storage(temp.filePath("mail"));
  QVERIFY(storage.open().ok());
  const auto a = binding(QStringLiteral("one")), b = binding(QStringLiteral("two"));
  const auto folder = id(), messageId = id();
  seed(storage, a, folder, {envelope(messageId, 1, 1000)});
  seed(storage, b, id(), {envelope(id(), 1, 1000)});
  const ProfileScope scope{b.profileId, b.bindingReceipt, 7};
  const auto identity = HyprShelld::EmailIdentity::make(u"smtp", u"local@example.test");
  QVERIFY(identity && storage.replaceIdentities(scope, {*identity}, true).ok());
  LocalDraft draft{.draftId = id(), .to = QStringLiteral("local@example.test"),
                   .identityId = identity->id, .identitySpecified = true};
  QVERIFY(storage.saveDraft(scope, draft).ok());
  const auto entry = storage.queueDraft(scope, {draft.draftId, 1}).entry.outboxId;
  EmailEngineService service(storage, nullptr, [&](const auto &owner) { return owner == app.baseService(); });
  QVERIFY(engine.registerObject(emailObjectPath, &service, QDBusConnection::ExportAllSlots));
  QSignalSpy changes(&service, &EmailEngineService::MailboxChanged);
  EmailEngineService::SyncCompletion send, page, mark;
  std::shared_ptr<CheckControl> check;
  service.setSyncRuntime([&](auto, MailboxTarget target, auto done) {
    if (target.submission)
      send = std::move(done);
    else if (target.flags)
      mark = std::move(done);
    else {
      page = std::move(done);
      check = target.check;
    }
    return true;
  }, [](auto) {});
  const auto status = [&](const auto &account) {
    return call("GetMailbox", {account.profileId, QString{}, 10u});
  };
  const auto verify = [&](const auto &account, const QString &state, const QString &reason) {
    const auto list = status(account);
    const auto signal = std::find_if(changes.crbegin(), changes.crend(), [&](const auto &row) {
      return row[0].toString() == account.profileId;
    });
    QVERIFY(signal != changes.crend());
    QCOMPARE(signal->at(1).toString(), state);
    QCOMPARE(signal->at(2).toString(), reason);
    QCOMPARE(list["state"].toString(), state == u"degraded" ? u"degraded" : u"metadata-ready");
    QCOMPARE(list["errorCode"].toString(), state == u"degraded" ? reason : QString{});
  };
  const auto request = [&](QString method, QVariantList args) {
    auto message = QDBusMessage::createMethodCall(emailBusName, emailObjectPath, emailBusName, method);
    message.setArguments(args);
    return app.asyncCall(message, 5000);
  };
  const bool early = random.bounded(2), error = random.bounded(2);
  const auto mode = random.bounded(3);
  const auto outcome = random.bounded(3);
  const auto sending = request("CheckSubmission", {b.profileId, b.bindingReceipt, 7ULL, entry});
  QTRY_VERIFY(send);
  QCOMPARE(status(b)["state"].toString(), u"synchronizing");
  QCOMPARE(requestSync(a)["state"].toString(), u"queued");
  QVERIFY(page && check);
  check->interactive();
  QTRY_VERIFY(check->ready);
  const auto finishSend = [&] {
    EmailSyncOutcome result{QStringLiteral("metadata-ready"), {}};
    if (error)
      result = {QStringLiteral("degraded"), QStringLiteral("authentication-rejected")};
    result.submissionState = error ? QStringLiteral("retryable") : QStringLiteral("accepted");
    send(result);
    QTRY_VERIFY(sending.isFinished());
    verify(b, result.state, result.errorCode);
  };
  if (early)
    finishSend();
  if (mode == 0) {
    const auto pending = request("SetMessageFlags", {a.profileId, a.bindingReceipt, 7ULL, folder,
                                                      QStringList{messageId}, QStringLiteral("star")});
    QTRY_VERIFY(check->yieldRequested);
  } else {
    QCOMPARE(call("RequestFolderSync", {id(), a.profileId, a.bindingReceipt, 7ULL, folder, true})
                 ["state"].toString(), u"queued");
  }
  if (mode == 1)
    QVERIFY(service.PrepareProfilePause(id(), a.profileId, id(), 8).isEmpty());
  EmailSyncOutcome result{QStringLiteral("metadata-ready"), {}};
  if (outcome == 1)
    result = {QStringLiteral("degraded"), QStringLiteral("offline")};
  if (outcome == 2)
    result = {QStringLiteral("cancelled"), QStringLiteral("more-mail")};
  std::exchange(page, {})(result);
  if (mode == 0) {
    QTRY_VERIFY(mark);
    verify(a, result.state, result.errorCode);
    mark({QStringLiteral("unconfirmed"), {}});
  } else if (mode == 1) {
    result = {QStringLiteral("cancelled"), {}};
  } else {
    QTRY_VERIFY(page);
    QCOMPARE(status(a)["state"].toString(), u"synchronizing");
    page({QStringLiteral("metadata-ready"), {}});
  }
  if (!early)
    finishSend();
  QCoreApplication::sendPostedEvents(&service, QEvent::MetaCall);
  verify(a, result.state, result.errorCode);
  QCOMPARE(requestSync(a)["state"].toString(), u"queued");
  QCOMPARE(requestSync(b)["state"].toString(), u"queued");
  for (int i = 0; i < 2; ++i) {
    QTRY_VERIFY(page);
    std::exchange(page, {})({QStringLiteral("metadata-ready"), {}});
  }
  QCoreApplication::sendPostedEvents(&service, QEvent::MetaCall);
  for (const auto &account : {a, b})
    verify(account, QStringLiteral("metadata-ready"), {});
}

void EmaildMailboxOverlapTest::overlappingResults_data() {
  QTest::addColumn<bool>("older");
  QTest::addColumn<QString>("problem");
  QTest::newRow("folder") << false << QStringLiteral("offline");
  QTest::newRow("older") << true << QStringLiteral("offline");
  QTest::newRow("incomplete") << false << QStringLiteral("more-mail");
}

void EmaildMailboxOverlapTest::overlappingResults() {
  QFETCH(bool, older);
  QFETCH(QString, problem);
  QTemporaryDir temp;
  EmailStorage storage(temp.filePath("mail"));
  QVERIFY(storage.open().ok());
  const auto profile = binding(QStringLiteral("fixture"));
  const auto folder = id();
  seed(storage, profile, folder, {envelope(id(), 1, 1000)});
  EmailEngineService service(storage, nullptr, [&](const auto &owner) { return owner == app.baseService(); });
  QVERIFY(engine.registerObject(emailObjectPath, &service,
      QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals));
  QSignalSpy changes(&service, &EmailEngineService::MailboxChanged);
  QSignalSpy snapshots(&service, &EmailEngineService::SnapshotChanged);
  QList<MailboxTarget> jobs;
  EmailEngineService::SyncCompletion finish;
  service.setSyncRuntime([&](auto, MailboxTarget target, auto done) {
    jobs.append(target);
    finish = std::move(done);
    return true;
  }, {});
  const auto mailbox = [&] { return call("GetMailbox", {profile.profileId, folder, 10u}); };
  HyprShelld::EmailClient client(app, nullptr, [&](const auto &, const auto &owner) {
    return owner == engine.baseService();
  });
  client.start();
  QTRY_VERIFY(!client.busy() && client.messages().size() == 1);
  client.selectProfile(profile.profileId);
  QTRY_VERIFY(!client.busy() && client.messages().size() == 1);
  const auto status = [&] {
    for (const auto &row : client.profiles())
      if (row.toMap()["profileId"] == profile.profileId)
        return row.toMap()["statusText"].toString();
    return QString{};
  };
  const bool incomplete = problem == u"more-mail";
  QCOMPARE(requestSync(profile)["state"].toString(), u"queued");
  QCOMPARE(call("RequestFolderSync", {id(), profile.profileId, profile.bindingReceipt,
                                     7ULL, folder, older})["state"].toString(), u"queued");
  QTRY_COMPARE(status(), u"Syncing headers…");
  changes.clear();
  finish({incomplete ? QStringLiteral("cancelled") : QStringLiteral("degraded"), problem});
  QTRY_COMPARE(jobs.size(), 2);
  QVERIFY(changes.isEmpty());
  const auto pending = mailbox();
  QCOMPARE(pending["state"].toString(), u"synchronizing");
  QVERIFY(pending["errorCode"].toString().isEmpty());
  client.selectProfile(profile.profileId);
  QTRY_VERIFY(!client.busy());
  QCOMPARE(client.messages().size(), 1);
  QCOMPARE(client.activeFolder(), folder);
  QVERIFY(client.errorMessage().isEmpty());
  if (!older) {
    jobs.last().check->interactive();
    QTRY_COMPARE(changes.size(), 1);
    QCOMPARE(changes.last().last().toString(), incomplete ? u"catching-up" : u"offline");
    QTRY_COMPARE(status(), incomplete ? u"Checking more mail…" : u"Sync needs attention");
  }
  snapshots.clear();
  finish({QStringLiteral("metadata-ready"), {}});
  QTRY_VERIFY(!snapshots.isEmpty());
  QCOMPARE(changes.size(), incomplete ? 2 : 1);
  QCOMPARE(changes.last().last().toString(), problem);
  QTRY_COMPARE(status(), incomplete ? u"More mail to fetch" : u"Sync needs attention");
  const auto final = mailbox();
  QCOMPARE(final["state"].toString(), incomplete ? u"metadata-ready" : u"degraded");
  QCOMPARE(final["errorCode"].toString(), incomplete ? QString{} : problem);
  QCOMPARE(requestSync(profile)["state"].toString(), u"queued");
  finish({QStringLiteral("metadata-ready"), {}});
  QTRY_COMPARE(status(), u"Headers available");
}

void EmaildMailboxOverlapTest::interruptedLifecycle_data() {
  QTest::addColumn<QString>("operation");
  for (const auto *name : {"cancel", "late-cancel", "disable", "wrong-pause", "wrong-retire",
                           "pause", "lost-authority", "late-authority", "refused"})
    QTest::newRow(name) << QString::fromLatin1(name);
}

void EmaildMailboxOverlapTest::interruptedLifecycle() {
  QFETCH(QString, operation);
  QTemporaryDir temp;
  EmailStorage storage(temp.filePath("mail"));
  QVERIFY(storage.open().ok());
  const auto a = binding(QStringLiteral("one")), b = binding(QStringLiteral("two"));
  QVERIFY(storage.reconcileProfile(a).ok());
  QVERIFY(storage.reconcileProfile(b).ok());
  EmailEngineService service(storage, nullptr, [&](const auto &owner) { return owner == app.baseService(); });
  QVERIFY(engine.registerObject(emailObjectPath, &service, QDBusConnection::ExportAllSlots));
  QSignalSpy changes(&service, &EmailEngineService::MailboxChanged);
  EmailEngineService::SyncCompletion finish;
  int started = 0;
  service.setSyncRuntime([&](auto, auto, auto done) {
    ++started;
    finish = std::move(done);
    return true;
  }, [](auto) {});
  QCOMPARE(requestSync(a)["state"].toString(), u"queued");
  QCOMPARE(requestSync(b)["state"].toString(), u"queued");
  QCOMPARE(started, 1);
  changes.clear();
  const auto request = id();
  const bool late = operation.startsWith("late-");
  const bool authority = operation.endsWith("authority");
  const bool pausing = operation.endsWith("pause") || operation == u"wrong-retire";
  if (authority)
    service.setAuthorityAvailable(false);
  else if (pausing) {
    for (const auto &account : {b, a}) {
      if (operation == u"wrong-retire")
        QVERIFY(service.RetireProfile(id(), account.profileId, id(), 8, "retain").isEmpty());
      else
        QCOMPARE(service.PrepareProfilePause(id(), account.profileId,
            operation == u"pause" ? account.bindingReceipt : id(), 8).isEmpty(), operation != u"pause");
    }
  } else {
    if (operation == u"refused") {
      const ProfileScope scope{a.profileId, a.bindingReceipt, 7};
      const auto identity = HyprShelld::EmailIdentity::make(u"smtp", u"local@example.test");
      QVERIFY(identity && storage.replaceIdentities(scope, {*identity}, true).ok());
      LocalDraft draft{.draftId = id(), .to = QStringLiteral("local@example.test"),
                       .identityId = identity->id, .identitySpecified = true};
      QVERIFY(storage.saveDraft(scope, draft).ok());
      const auto entry = storage.queueDraft(scope, {draft.draftId, 1});
      QVERIFY(entry.ok());
      QVERIFY(storage.beginSubmission(scope, entry.entry.outboxId).ok());
    }
    QCOMPARE(service.PrepareDisable(request, 9).isEmpty(), operation == u"refused");
  }
  const auto stop = [&] {
    finish({QStringLiteral("degraded"), QStringLiteral("offline")});
    QCoreApplication::sendPostedEvents(&service, QEvent::MetaCall);
  };
  if (late)
    stop();
  if (authority)
    service.setAuthorityAvailable(true);
  if (operation.endsWith("cancel"))
    QCOMPARE(service.CancelDisable(request, 9)["state"].toString(), u"cancelled");
  if (operation == u"disable" || operation == u"pause") {
    stop();
    QVERIFY(changes.isEmpty());
    return;
  }
  if (!late) {
    QCOMPARE(changes.size(), 1);
    QCOMPARE(changes.first().first().toString(), b.profileId);
    stop();
  }
  QTRY_COMPARE(changes.size(), 2);
  QSet<QString> stopped;
  for (const auto &change : changes) {
    stopped.insert(change.first().toString());
    QCOMPARE(change[1].toString(), u"cancelled");
    QVERIFY(change.last().toString().isEmpty());
  }
  QCOMPARE(stopped.size(), 2);
  QCOMPARE(started, 1);
  for (const auto &account : {a, b}) {
    const auto mailbox = call("GetMailbox", {account.profileId, QString{}, 10u});
    QCOMPARE(mailbox["state"].toString(), u"not-synchronized");
    QCOMPARE(requestSync(account)["state"].toString(), u"queued");
  }
  QCOMPARE(started, 2);
}

void EmaildMailboxOverlapTest::sendAndCheckResults_data() {
  QTest::addColumn<bool>("scheduled");
  QTest::addColumn<bool>("refused");
  QTest::addColumn<bool>("outage");
  QTest::newRow("scheduled") << true << false << false;
  QTest::newRow("reload") << false << false << false;
  QTest::newRow("sign-in") << false << true << false;
  QTest::newRow("scheduled-outage") << true << false << true;
  QTest::newRow("reload-outage") << false << false << true;
  QTest::newRow("sign-in-outage") << false << true << true;
}

void EmaildMailboxOverlapTest::sendAndCheckResults() {
  QFETCH(bool, scheduled);
  QFETCH(bool, refused);
  QTemporaryDir temp;
  qint64 now = 1'800'000'000'000LL;
  EmailStorage storage(temp.filePath("mail"), {}, [&] { return now; });
  QVERIFY(storage.open().ok());
  const auto account = binding(QStringLiteral("fixture"));
  const auto folder = id();
  seed(storage, account, folder, {envelope(id(), 1, 1000)});
  const ProfileScope scope{account.profileId, account.bindingReceipt, 7};
  const auto identity = HyprShelld::EmailIdentity::make(u"smtp", u"local@example.test");
  QVERIFY(identity && storage.replaceIdentities(scope, {*identity}, true).ok());
  LocalDraft draft{.draftId = id(), .to = QStringLiteral("local@example.test"),
                   .identityId = identity->id, .identitySpecified = true};
  QVERIFY(storage.saveDraft(scope, draft).ok());
  const auto entry = storage.queueDraft(scope, {draft.draftId, 1}).entry.outboxId;
  if (scheduled)
    QVERIFY(storage.scheduleOutbox(scope, entry, {}, now + 60000, "UTC").ok());

  EmailEngineService service(storage, nullptr, [&](const auto &owner) { return owner == app.baseService(); });
  QVERIFY(engine.registerObject(emailObjectPath, &service, QDBusConnection::ExportAllSlots));
  QSignalSpy changes(&service, &EmailEngineService::MailboxChanged);
  MailboxTarget current;
  EmailEngineService::SyncCompletion finish;
  service.setSyncRuntime([&](auto, auto target, auto done) {
    current = target;
    finish = std::move(done);
    return true;
  }, {});
  const auto mailbox = [&] { return call("GetMailbox", {account.profileId, folder, 10u}); };
  service.setSyncConditions({.online = true, .meteringKnown = true});
  if (!refused) {
    QCOMPARE(requestSync(account)["state"].toString(), u"queued");
    finish({QStringLiteral("degraded"), QStringLiteral("offline")});
    QTRY_COMPARE(changes.last().at(1).toString(), u"degraded");
  }
  changes.clear();
  if (scheduled) {
    now += 60000;
    emit service.SnapshotChanged(storage.snapshot().revision);
    QTRY_VERIFY(current.submission);
    QCOMPARE(changes.size(), 1);
    QCOMPARE(changes.last().at(1).toString(), u"synchronizing");
  } else {
    auto check = QDBusMessage::createMethodCall(emailBusName, emailObjectPath, emailBusName, "CheckSubmission");
    check.setArguments({account.profileId, account.bindingReceipt, 7ULL, entry});
    const auto pending = app.asyncCall(check);
    QTRY_VERIFY(current.submission);
    const auto busy = mailbox();
    QCOMPARE(busy["state"].toString(), u"synchronizing");
    QVERIFY(busy["errorCode"].toString().isEmpty());
  }
  changes.clear();
  EmailSyncOutcome outcome{QStringLiteral("metadata-ready"), {}};
  if (refused)
    outcome = {QStringLiteral("degraded"), QStringLiteral("authentication-rejected")};
  QFETCH(bool, outage);
  if (outage)
    service.setAuthorityAvailable(false);
  outcome.submissionState = refused ? QStringLiteral("retryable") : QStringLiteral("accepted");
  finish(outcome);
  if (outage) {
    QCoreApplication::sendPostedEvents(&service, QEvent::MetaCall);
    QVERIFY(changes.isEmpty());
    service.setAuthorityAvailable(true);
  }
  QTRY_COMPARE(changes.size(), 1);
  QCOMPARE(changes.first()[1].toString(), u"degraded");
  const auto expected = refused ? QStringLiteral("authentication-rejected") : QStringLiteral("offline");
  QCOMPARE(changes.first()[2].toString(), expected);
  QCOMPARE(mailbox()["errorCode"].toString(), expected);
}

void EmaildMailboxOverlapTest::readWaitingForSendDoesNotBlockChecks_data() {
  QTest::addColumn<bool>("automatic");
  QTest::addColumn<bool>("older");
  QTest::newRow("manual") << false << false;
  QTest::newRow("older") << false << true;
  QTest::newRow("automatic-with-attachment") << true << false;
}

void EmaildMailboxOverlapTest::readWaitingForSendDoesNotBlockChecks() {
  QFETCH(bool, automatic);
  QFETCH(bool, older);
  QTemporaryDir temp;
  qint64 now = 1'800'000'000'000LL;
  EmailStorage storage(temp.filePath("mail"), {}, [&] { return now; });
  QVERIFY(storage.open().ok());
  const auto sender = binding(QStringLiteral("sending"));
  const auto other = binding(QStringLiteral("checking"));
  const auto folder = id(), key = id();
  const ProfileScope scope{sender.profileId, sender.bindingReceipt, 7};
  seed(storage, sender, folder, {envelope(key, 1, 1000)});
  QVERIFY(storage.reconcileProfile(other).ok());
  const auto part = receivedPart(u"provider-id", u"note.txt", u"text/plain", 3);
  if (automatic) {
    const auto local = storage.readMessage(scope, folder, key);
    QVERIFY(local.ok());
    QVERIFY(storage.cacheMessageText(scope, local.source, {}, {}, {part}, false, u"no-plain-text").ok());
    QVERIFY(storage.setSyncSettings({other.profileId, other.bindingReceipt, 7}, {15, false, false}).ok());
  }
  const auto identity = HyprShelld::EmailIdentity::make(u"smtp", u"test@example.test");
  QVERIFY(identity && storage.replaceIdentities(scope, {*identity}, true).ok());
  LocalDraft draft{.draftId = id(), .to = QStringLiteral("test@example.test"),
                   .identityId = identity->id, .identitySpecified = true};
  QVERIFY(storage.saveDraft(scope, draft).ok());
  const auto entry = storage.queueDraft(scope, {draft.draftId, 1}).entry.outboxId;
  QVERIFY(storage.scheduleOutbox(scope, entry, {}, now + 60000, "UTC").ok());

  EmailEngineService service(storage, nullptr, [&](const auto &owner) { return owner == app.baseService(); });
  QVERIFY(engine.registerObject(emailObjectPath, &service, QDBusConnection::ExportAllSlots));
  EmailEngineService::SyncCompletion send, check, read;
  QList<MailboxTarget> pages;
  service.setSyncRuntime([&](auto profile, MailboxTarget target, auto done) {
    if (target.submission)
      send = std::move(done);
    else if (target.read)
      read = std::move(done);
    else if (profile.profileId == other.profileId) {
      pages.append(target);
      check = std::move(done);
    } else {
      return false;
    }
    return true;
  }, {});
  service.setSyncConditions({.online = true, .meteringKnown = true});
  now += 60000;
  emit service.SnapshotChanged(storage.snapshot().revision);
  QTRY_VERIFY(send);
  auto request = QDBusMessage::createMethodCall(emailBusName, emailObjectPath, emailBusName,
                                                 automatic ? "DownloadAttachment" : "ReadMessage");
  const QVariantList source{sender.profileId, sender.bindingReceipt, 7ULL, folder, key};
  request.setArguments(automatic ? QVariantList{id()} + source + QVariantList{part.id} : source);
  QDBusPendingCallWatcher pending(app.asyncCall(request, 15000));
  // This second call also ensures the engine has seen the read.
  QVERIFY(requestSync(sender).contains("error"));
  if (!automatic) {
    const auto reply = call("RequestFolderSync", {id(), other.profileId, other.bindingReceipt,
                                                  7ULL, QStringLiteral("inbox"), older});
    QCOMPARE(reply.value("state").toString(), u"queued");
  }
  QTRY_COMPARE_WITH_TIMEOUT(pages.size(), 1, automatic ? 8000 : 1000);
  QCOMPARE(pages.first().background, automatic);
  QCOMPARE(pages.first().older, older);
  QVERIFY(!read && !pending.isFinished());
  if (automatic) {
    check({.nextTurn = CheckTurn::NewMail});
    QTRY_COMPARE_WITH_TIMEOUT(pages.size(), 2, 2000);
  }
  QSignalSpy completed(&service, &EmailEngineService::MailboxChanged);
  check({QStringLiteral("metadata-ready"), {}});
  QTRY_VERIFY(!completed.isEmpty());
  QCOMPARE(completed.last().at(1).toString(), u"metadata-ready");
  QVERIFY(!read && !pending.isFinished());

  // The send ends during a new page. The read must run before the next page.
  const auto previous = pages.size();
  QCOMPARE(requestSync(other).value("state").toString(), u"queued");
  QTRY_COMPARE(pages.size(), previous + 1);
  send({.state = QStringLiteral("metadata-ready"), .submissionState = QStringLiteral("accepted")});
  check({.nextTurn = CheckTurn::NewMail});
  QTRY_VERIFY(read);
  QCOMPARE(pages.size(), previous + 1);
  if (automatic)
    read({QStringLiteral("ready"), {}, {}, {}, {part}, false, QByteArray("abc")});
  else
    read({QStringLiteral("loaded"), {}, QStringLiteral("text")});
  QTRY_VERIFY(pending.isFinished());
  QCOMPARE(qdbus_cast<QVariantMap>(pending.reply().arguments().value(0)).value("state").toString(),
           automatic ? u"ready" : u"loaded");
  QTRY_COMPARE(pages.size(), previous + 2);
  check({QStringLiteral("metadata-ready"), {}});
}

QTEST_GUILESS_MAIN(EmaildMailboxOverlapTest)
#include "emaild_mailbox_overlap_test.moc"
