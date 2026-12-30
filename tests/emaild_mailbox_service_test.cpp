#include "emaild/email_engine_service.h"
#include "emaild/email_storage.h"
#include "email/email_client.h"

#include <QDateTime>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QEventLoop>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QSignalSpy>
#include <utility>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

#include <sqlite3.h>

using namespace HyprShelld::Emaild;

namespace {

[[nodiscard]] QString id() {
  return QUuid::createUuid().toString(QUuid::WithoutBraces).toLower();
}

[[nodiscard]] EmailProfileBinding binding(QString name) {
  return {
      .profileId = id(),
      .accountId = id(),
      .serviceConnectionId = id(),
      .providerId = QStringLiteral("fixture"),
      .displayName = std::move(name),
      .adapterKind = QStringLiteral("imap-smtp"),
      .bindingReceipt = id(),
      .bindingGeneration = 7,
      .activationState = QStringLiteral("active"),
      .backgroundEnabled = true,
  };
}

[[nodiscard]] ImapFolderInventoryEntry inbox(const QString &folderId,
                                              quint64 total = 2,
                                              quint64 unread = 1) {
  return {
      .folderId = folderId,
      .serverIdentity = QStringLiteral("INBOX"),
      .delimiter = QStringLiteral("/"),
      .attributes = {QStringLiteral("subscribed")},
      .selectable = true,
      .subscribed = true,
      .specialUse = QStringLiteral("inbox"),
      .uidValidity = 41,
      .uidNext = total + 1,
      .highestModSequence = 100,
      .totalMessages = total,
      .unreadMessages = unread,
  };
}

[[nodiscard]] ImapMessageEnvelope envelope(const QString &messageId,
                                           quint64 uid, qint64 received,
                                           bool seen = false) {
  return {
      .messageId = messageId,
      .uid = uid,
      .modSequence = uid + 10,
      .internalDateUtcMs = received,
      .rfcSize = 2048 + uid,
      .rfcMessageId = QStringLiteral("<fixture-%1@example.test>").arg(uid),
      .sender = QStringLiteral("Avery <avery@example.test>"),
      .recipients = {QStringLiteral("user@example.test")},
      .subject = QStringLiteral("Fixture %1").arg(uid),
      .systemFlags = seen ? imapMessageFlagSeen : imapMessageFlagFlagged,
      .keywords = {QStringLiteral("fixture")},
  };
}

void seed(EmailStorage &storage, const EmailProfileBinding &profile,
          const QString &folderId, QVector<ImapMessageEnvelope> messages) {
  QVERIFY(storage.reconcileProfile(profile).ok());
  QVERIFY(storage
              .replaceImapFolderInventory(
                  profile.profileId, profile.bindingReceipt,
                  profile.bindingGeneration,
                  {inbox(folderId, static_cast<quint64>(messages.size()), 1)})
              .ok());
  ImapEnvelopeBatch batch{
      .folderId = folderId,
      .uidValidity = 41,
      .uidNext = static_cast<quint64>(messages.size()) + 1,
      .highestModSequence = 100,
      .cursor = QString::number(messages.size() + 1),
      .messages = std::move(messages),
  };
  QVERIFY(storage
              .applyImapEnvelopeBatch(profile.profileId,
                                      profile.bindingReceipt,
                                      profile.bindingGeneration, batch)
              .ok());
}

} // namespace

class EmaildMailboxServiceTest final : public QObject {
  Q_OBJECT

  QDBusConnection engine = QDBusConnection::connectToBus(
      QDBusConnection::SessionBus, "mailbox-engine");
  QDBusConnection app = QDBusConnection::connectToBus(
      QDBusConnection::SessionBus, "mailbox-app");

  QVariantMap call(const QString &method, const QVariantList &arguments) {
    auto message = QDBusMessage::createMethodCall(emailBusName, emailObjectPath,
                                                  emailBusName, method);
    message.setArguments(arguments);
    QDBusPendingCallWatcher watcher(app.asyncCall(message, 5000));
    if (!watcher.isFinished()) {
      QEventLoop loop;
      connect(&watcher, &QDBusPendingCallWatcher::finished, &loop, &QEventLoop::quit);
      loop.exec();
    }
    const auto reply = watcher.reply();
    if (reply.type() == QDBusMessage::ErrorMessage)
      return {{QStringLiteral("error"), reply.errorName()}};
    if (method == u"SetInboxFolder" || method == u"SetSnooze" || method == u"CancelAttachment")
      return {{QStringLiteral("accepted"), reply.arguments().value(0)}};
    if (method == u"SaveDraft")
      return {{QStringLiteral("revision"), reply.arguments().value(0)}};
    auto value = qdbus_cast<QVariantMap>(reply.arguments().value(0));
    for (const auto &name : {QStringLiteral("folders"), QStringLiteral("messages")}) {
      if (!value.contains(name))
        continue;
      auto items = qdbus_cast<QVariantList>(value.value(name));
      for (auto &item : items)
        item = qdbus_cast<QVariantMap>(item);
      value.insert(name, items);
    }
    return value;
  }

  QVariantMap requestSync(const EmailProfileBinding &profile) {
    return call("RequestSync", {id(), profile.profileId, profile.bindingReceipt,
                                profile.bindingGeneration});
  }

  QVariantList delivered;
  int unrelated = 0;
public slots:
  void deliveredProgress(const QString &request, int progress) {
    delivered = {request, progress};
  }
  void unrelatedProgress(const QString &, int) { ++unrelated; }

private slots:
  void initTestCase() {
    QVERIFY(engine.registerService(emailBusName));
    QVERIFY(app.registerService("org.hyprshelld.EmailApp1"));
  }
  void cleanup() { engine.unregisterObject(emailObjectPath); }
  void projectsBoundedMetadataWithoutAuthorityIdentifiers();
  void mergesUnifiedInboxDeterministically();
  void snoozeAcrossMailboxes();
  void windowSnoozesLocally();
  void windowManagesPrivateMailboxOptions();
  void smartMailboxesUseLiveScopedSearch();
  void searchesBoundedLocalMailAcrossAccounts();
  void rejectsLateSearchAfterPeerLoss();
  void loadOlderReopensFirstChangedPage_data();
  void loadOlderReopensFirstChangedPage();
  void windowSearchesAndPagesThroughTheEngine();
  void conversationsKeepRealFoldersAndPageCursors();
  void unifiedMailboxesPreserveAliasesAcrossProviders();
  void organizationRequiresBoundOneUseUndo();
  void organizationPreservesOfflineCopiesAndLabels();
  void flagChangesRequireAnActivePrivatePeer();
  void flagChangesPreserveFolderScopeAndCounts_data();
  void flagChangesPreserveFolderScopeAndCounts();
  void readsArePrivateScopedAndCached();
  void recipientHistoryIsPrivateAndScoped();
  void sendingIdentitiesStayPrivateAndAccountBound();
  void replyDraftThreadSurvivesEditing();
  void checkingOlderCopiesPreservesTheBody();
  void downloadsRequireAnActiveListedAttachment();
  void lateReadCannotOutliveSelectionOrAuthority();
  void yieldToForegroundChange();
  void newestReadWaitsForInFlightRefresh();
  void synchronizationIsBoundedAndLifecycleCancellable();
  void replacingAccountDuringRefreshDoesNotInheritOldWork();
  void coveredAutomaticCheckFinishes_data();
  void coveredAutomaticCheckFinishes();
  void interruptedCheckKeepsItsPlace();
  void mixedOperations_data();
  void mixedOperations();
  void overlappingResults_data();
  void overlappingResults();
  void interruptedLifecycle_data();
  void interruptedLifecycle();
  void sendAndCheckResults_data();
  void sendAndCheckResults();
  void scheduledSendBypassesWaitingCheck();
  void waitingChecksRespectWindowLifetime();
  void foregroundOnlySyncStopsWithApplication();
  void readWaitingForSendDoesNotBlockChecks_data();
  void readWaitingForSendDoesNotBlockChecks();
};

void EmaildMailboxServiceTest::projectsBoundedMetadataWithoutAuthorityIdentifiers() {
  QTemporaryDir temporary;
  QVERIFY(temporary.isValid());
  EmailStorage storage(temporary.filePath(QStringLiteral("emaild")));
  QVERIFY(storage.open().ok());
  const auto profile = binding(QStringLiteral("Personal"));
  const auto folderId = id();
  const auto newest = id();
  const auto older = id();
  seed(storage, profile, folderId,
       {envelope(older, 1, 1000, true), envelope(newest, 2, 2000)});

  EmailEngineService service(storage, nullptr, [&](const QString &owner) {
    return owner == app.baseService();
  });
  QVERIFY(engine.registerObject(emailObjectPath, &service,
      QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals));
  const auto snapshot = service.GetSnapshot();
  QCOMPARE(snapshot.value(QStringLiteral("mailState")).toString(),
           QStringLiteral("metadata-available"));

  const auto mailbox = call("GetMailbox", {profile.profileId, QString{}, 1u});
  QCOMPARE(mailbox.value(QStringLiteral("version")).toUInt(), quint32(1));
  QCOMPARE(mailbox.value(QStringLiteral("state")).toString(),
           QStringLiteral("metadata-ready"));
  QCOMPARE(mailbox.value(QStringLiteral("selectedFolderId")).toString(),
           folderId);
  QVERIFY(mailbox.value(QStringLiteral("hasMore")).toBool());
  const auto folders = mailbox.value(QStringLiteral("folders")).toList();
  QCOMPARE(folders.size(), 1);
  const auto projectedFolder = folders.constFirst().toMap();
  QCOMPARE(projectedFolder.value(QStringLiteral("role")).toString(),
           QStringLiteral("inbox"));
  QVERIFY(projectedFolder.value(QStringLiteral("totalKnown")).toBool());
  QCOMPARE(projectedFolder.value(QStringLiteral("total")).toULongLong(),
           qulonglong(2));
  const auto messages = mailbox.value(QStringLiteral("messages")).toList();
  QCOMPARE(messages.size(), 1);
  const auto message = messages.constFirst().toMap();
  QCOMPARE(message.value(QStringLiteral("messageId")).toString(), newest);
  QVERIFY(message.value(QStringLiteral("metadataOnly")).toBool());
  QVERIFY(message.value(QStringLiteral("unread")).toBool());
  QVERIFY(message.value(QStringLiteral("flagged")).toBool());
  QCOMPARE(message.value(QStringLiteral("attachmentState")).toString(),
           QStringLiteral("unknown"));

  const auto serialized = QJsonDocument::fromVariant(mailbox).toJson();
  QVERIFY(!serialized.contains(profile.accountId.toUtf8()));
  QVERIFY(!serialized.contains(profile.serviceConnectionId.toUtf8()));
  QVERIFY(!serialized.contains(profile.bindingReceipt.toUtf8()));

  auto container = inbox(id());
  container.serverIdentity = QStringLiteral("Projects");
  container.specialUse = QStringLiteral("none");
  container.selectable = false;
  QVERIFY(storage.replaceImapFolderInventory(
      profile.profileId, profile.bindingReceipt, profile.bindingGeneration,
      {inbox(folderId), container}).ok());
  QCOMPARE(call("GetMailbox", {profile.profileId, container.folderId, 1u})
               .value("error").toString(),
           QStringLiteral("org.hyprshelld.Email1.Error.NotFound"));
  QCOMPARE(call("GetMailbox", {profile.profileId, QString{}, 1u})
               .value("selectedFolderId").toString(), folderId);
}

void EmaildMailboxServiceTest::mergesUnifiedInboxDeterministically() {
  QTemporaryDir temporary;
  QVERIFY(temporary.isValid());
  EmailStorage storage(temporary.filePath(QStringLiteral("emaild")));
  QVERIFY(storage.open().ok());
  const auto first = binding(QStringLiteral("First"));
  const auto second = binding(QStringLiteral("Second"));
  const auto firstMessage = id();
  const auto secondMessage = id();
  seed(storage, first, id(), {envelope(firstMessage, 1, 3000)});
  seed(storage, second, id(), {envelope(secondMessage, 1, 4000)});

  EmailEngineService service(storage, nullptr, [&](const QString &owner) {
    return owner == app.baseService();
  });
  QVERIFY(engine.registerObject(emailObjectPath, &service,
      QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals));
  const auto unified = call("GetUnifiedInbox", {20u});
  QCOMPARE(unified.value(QStringLiteral("state")).toString(),
           QStringLiteral("ready"));
  QVERIFY(!unified.value(QStringLiteral("hasMore")).toBool());
  const auto messages = unified.value(QStringLiteral("messages")).toList();
  QCOMPARE(messages.size(), 2);
  QCOMPARE(messages.at(0).toMap().value(QStringLiteral("messageId")).toString(),
           secondMessage);
  QCOMPARE(messages.at(0).toMap().value(QStringLiteral("accountName")).toString(),
           QStringLiteral("Second"));
  QCOMPARE(messages.at(1).toMap().value(QStringLiteral("messageId")).toString(),
           firstMessage);
}

void EmaildMailboxServiceTest::snoozeAcrossMailboxes() {
  using namespace Qt::StringLiterals;
  QTemporaryDir temp;
  qint64 now = 1'900'000'020'000LL;
  const auto until = now + 60000;
  EmailStorage storage(temp.filePath(u"mail"_s), {}, [&] { return now; });
  QVERIFY(storage.open().ok());
  const auto home = binding(u"Home"_s);
  auto work = binding(u"Work"_s);
  work.backgroundEnabled = false;
  const auto f1 = id(), f2 = id(), first = id(), second = id(), other = id();
  seed(storage, home, f1, {envelope(first, 1, 3000), envelope(other, 2, 2000, true)});
  seed(storage, work, f2, {envelope(second, 1, 4000)});
  EmailEngineService service(storage, nullptr, [&](const auto &owner) {
    return owner == app.baseService();
  });
  int workers = 0;
  service.setSyncRuntime([&](auto, auto, auto) { ++workers; return false; }, {});
  QVERIFY(engine.registerObject(emailObjectPath, &service,
      QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals));
  const auto snooze = [&](const EmailProfileBinding &account, const QString &folder,
                           const QString &key, qint64 expected, qint64 next) {
    return call(u"SetSnooze"_s, {account.profileId, account.bindingReceipt, account.bindingGeneration,
                                 folder, key, expected, next}).value("accepted").toBool();
  };
  const auto page = [&](const QString &role, qint64 before = 0, const QString &cursor = {}) {
    return call(u"GetUnifiedPage"_s, {role, before, cursor, 1u});
  };
  const auto inboxPage = [&] {
    return call(u"GetMailboxPage"_s, {home.profileId, f1, 0LL, QString{}, 10u});
  };
  QSignalSpy changed(&service, &EmailEngineService::SnoozedChanged);
  auto stale = home;
  ++stale.bindingGeneration;
  QVERIFY(!snooze(stale, f1, first, 0, until));
  QVERIFY(!snooze(home, f2, second, 0, until));
  QVERIFY(snooze(home, f1, first, 0, until));
  QVERIFY(snooze(work, f2, second, 0, until));
  QVERIFY(!snooze(home, f1, first, 0, until));
  QCOMPARE(changed.size(), 2);
  QCOMPARE(inboxPage()["messages"].toList().size(), 1);
  QCOMPARE(inboxPage()["folders"].toList().first().toMap()["unread"].toULongLong(), 0ULL);
  const auto ordinary = page(u"inbox"_s);
  QVERIFY(!ordinary["hasMore"].toBool());
  QCOMPARE(ordinary["messages"].toList().first().toMap()["messageId"], other);
  const auto combined = page(u"snoozed"_s);
  QVERIFY(combined["hasMore"].toBool());
  QVERIFY(!combined["canFetchOlder"].toBool());
  QCOMPARE(combined["messages"].toList().size(), 1);
  const auto latest = combined["messages"].toList().first().toMap();
  QCOMPARE(latest["messageId"], second);
  QCOMPARE(latest["folderId"], f2);
  QCOMPARE(latest["snoozedUntilUtcMs"].toLongLong(), until);
  QVERIFY(!latest.contains("bindingReceipt") && !latest.contains("nativeId"));
  const auto next = page(u"snoozed"_s, 4000, second);
  QVERIFY(!next["hasMore"].toBool());
  QCOMPARE(next["messages"].toList().first().toMap()["messageId"], first);
  QVERIFY(call("RequestFolderSync", {id(), home.profileId, home.bindingReceipt,
      home.bindingGeneration, u"snoozed"_s, false}).contains("error"));

  QVERIFY(snooze(home, f1, first, until, until + 60000));
  QVERIFY(!snooze(home, f1, first, until, 0));
  QVERIFY(snooze(work, f2, second, until, 0));
  QVERIFY(!snooze(work, f2, second, until, 0));
  service.setSyncConditions({.sleeping = true});
  now = until + 60000;
  emit service.SnapshotChanged(storage.snapshot().revision);
  QCOMPARE(changed.size(), 4);
  service.setSyncConditions({.online = false});
  QCOMPARE(changed.size(), 5);
  QVERIFY(page(u"snoozed"_s)["messages"].toList().isEmpty());
  QCOMPARE(inboxPage()["messages"].toList().size(), 2);
  QCOMPARE(inboxPage()["folders"].toList().first().toMap()["unread"].toULongLong(), 1ULL);
  emit service.SnapshotChanged(storage.snapshot().revision);
  QCOMPARE(changed.size(), 5);
  QCOMPARE(workers, 0);
}

void EmaildMailboxServiceTest::windowSnoozesLocally() {
  using namespace Qt::StringLiterals;
  QTemporaryDir temp;
  qint64 now = QDateTime::currentMSecsSinceEpoch();
  const auto until = (now / 60000 + 10) * 60000;
  EmailStorage storage(temp.filePath(u"mail"_s), {}, [&] { return now; });
  QVERIFY(storage.open().ok());
  const auto account = binding(u"Local"_s);
  const auto folder = id(), key = id();
  const ProfileScope scope{account.profileId, account.bindingReceipt, account.bindingGeneration};
  seed(storage, account, folder, {envelope(key, 1, now - 1000)});
  const auto cached = storage.readMessage(scope, folder, key);
  QVERIFY(cached.ok());
  QVERIFY(storage.cacheMessageText(scope, cached.source, u"Read offline"_s).ok());
  EmailEngineService service(storage, nullptr, [&](const auto &owner) {
    return owner == app.baseService();
  });
  int workers = 0;
  service.setSyncRuntime([&](auto, auto, auto) { ++workers; return false; }, {});
  QVERIFY(engine.registerObject(emailObjectPath, &service,
      QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals));
  HyprShelld::EmailClient client(app, nullptr, [&](const auto &, const auto &owner) {
    return owner == engine.baseService();
  });
  QSignalSpy completed(&client, &HyprShelld::EmailClient::snoozeFinished);
  client.start();
  QTRY_VERIFY(!client.busy() && client.messages().size() == 1);
  QVERIFY(client.messages().first().toMap().value("canSnooze").toBool());
  client.setSnooze(key, until);
  QTRY_COMPARE(completed.size(), 1);
  QCOMPARE(completed.last(), QVariantList({key, QString{}}));
  QTRY_VERIFY(!client.busy() && client.messages().isEmpty());
  client.selectProfile(u"unified-snoozed"_s);
  QTRY_VERIFY(!client.busy() && client.messages().size() == 1);
  QCOMPARE(client.messages().first().toMap().value("snoozedUntilUtcMs").toLongLong(), until);
  client.synchronize(u"unified-snoozed"_s);
  QTRY_VERIFY(!client.busy());
  client.selectMessage(key);
  QTRY_COMPARE(client.reading().value("state").toString(), u"cached"_s);
  client.setSnooze(key, until + 60000);
  QTRY_COMPARE(completed.size(), 2);
  QTRY_VERIFY(!client.busy() && client.messages().size() == 1 &&
       client.messages().first().toMap().value("snoozedUntilUtcMs").toLongLong() == until + 60000);
  client.setSnooze(key, 0);
  QTRY_COMPARE(completed.size(), 3);
  QTRY_VERIFY(!client.busy() && client.messages().isEmpty());
  client.selectProfile(account.profileId);
  QTRY_VERIFY(!client.busy() && client.messages().size() == 1);
  client.setSnooze(key, until);
  QTRY_COMPARE(completed.size(), 4);
  QTRY_VERIFY(!client.busy() && client.messages().isEmpty());
  now = until;
  emit service.SnapshotChanged(storage.snapshot().revision);
  QTRY_VERIFY(!client.busy() && client.messages().size() == 1);
  QCOMPARE(storage.readMessage(scope, folder, key).source, cached.source);
  QCOMPARE(workers, 0);
}

void EmaildMailboxServiceTest::unifiedMailboxesPreserveAliasesAcrossProviders() {
  QTemporaryDir temporary;
  const auto root = temporary.filePath("emaild");
  EmailStorage storage(root);
  QVERIFY(storage.open().ok());
  auto fastmail = binding(QStringLiteral("Fastmail"));
  fastmail.adapterKind = QStringLiteral("fastmail-jmap-mail");
  auto gmail = binding(QStringLiteral("Gmail"));
  gmail.adapterKind = QStringLiteral("gmail-api");
  const auto icloud = binding(QStringLiteral("iCloud"));
  const auto aliasId = id();
  const auto fixed = [](const ImapFolderInventoryEntry &box, const QString &role,
                        const QString &path) {
    auto value = box;
    value.specialUse = role;
    value.serverIdentity = id();
    value.displayPath = path;
    return value;
  };
  for (const auto &profile : {fastmail, gmail, icloud}) {
    QVERIFY(storage.reconcileProfile(profile).ok());
    QVector<ImapFolderInventoryEntry> inventory{
        fixed(inbox(id()), "inbox", "Inbox"), fixed(inbox(id()), "sent", "Sent"),
        fixed(inbox(id()), "trash", "Trash"), fixed(inbox(id()), "archive", "Archive"),
        fixed(inbox(id()), "junk", "Junk")};
    if (profile.profileId == fastmail.profileId)
      inventory.append(fixed(inbox(aliasId), "none", "Orders/shop@example.test"));
    for (const auto &folder : inventory) {
      // The same provider ID can appear under two labels. The same number
      // in another account must still produce a separate header.
      auto first = envelope(id(), 1, 3000);
      first.recipients = QStringList{QStringLiteral("sales@example.test")};
      ImapEnvelopeBatch batch{
          .folderId = folder.folderId, .uidValidity = 41, .uidNext = 3,
          .highestModSequence = 100, .cursor = QStringLiteral("3"),
          .messages = {first}, .firstUid = 1, .endUid = 3};
      if (folder.folderId == aliasId) {
        batch.cursor = QStringLiteral("api:opaque-page");
        auto routed = envelope(id(), 2, 4000);
        routed.recipients = QStringList{QStringLiteral("shop@example.test")};
        batch.messages.append(routed);
      }
      const auto result = storage.applyImapSync(profile.profileId, profile.bindingReceipt,
                                                profile.bindingGeneration, inventory, batch);
      QVERIFY2(result.ok(), qPrintable(result.detail));
    }
  }
  EmailEngineService service(storage, nullptr, [&](const QString &owner) {
    return owner == app.baseService();
  });
  QVERIFY(engine.registerObject(emailObjectPath, &service, QDBusConnection::ExportAllSlots));
  const auto unified = [&](const QString &role) {
    return call("GetUnifiedPage", {role, 0LL, QString{}, 50u}).value("messages").toList();
  };
  for (const auto &role : {"inbox", "sent", "trash", "junk"}) {
    const auto messages = unified(role);
    QCOMPARE(messages.size(), 3);
    QSet<QString> names;
    for (const auto &row : messages) {
      const auto fields = row.toMap();
      names.insert(fields.value("accountName").toString());
      QCOMPARE(fields.value("folderName").toString().toLower(), QString::fromLatin1(role));
    }
    QCOMPARE(names.size(), 3);
  }
  const auto set = [&](quint64 generation, bool enabled) {
    return call("SetInboxFolder", {fastmail.profileId, fastmail.bindingReceipt,
                                   generation, aliasId, enabled});
  };
  QVERIFY(set(8, true).contains("error"));
  QVERIFY(set(7, true).value("accepted").toBool());
  storage.close();
  QVERIFY(storage.open().ok());
  const auto rows = unified("inbox");
  QCOMPARE(rows.size(), 4);
  const auto newest = rows.first().toMap();
  QCOMPARE(newest.value("accountName").toString(), QStringLiteral("Fastmail"));
  QCOMPARE(newest.value("folderName").toString(), QStringLiteral("Orders/shop@example.test"));
  QCOMPARE(newest.value("recipients").toString(), QStringLiteral("shop@example.test"));
  const auto first = call("GetUnifiedPage", {QStringLiteral("inbox"), 0LL, QString{}, 2u});
  QVERIFY(first.value("hasMore").toBool());
  QVERIFY(first.value("canFetchOlder").toBool());
  const auto counts = qdbus_cast<QVariantMap>(first.value("inboxUnread"));
  QCOMPARE(counts.size(), 3);
  QCOMPARE(counts.value(fastmail.profileId).toULongLong(), 1ULL);
  QCOMPARE(counts.value(gmail.profileId).toULongLong(), 1ULL);
  QCOMPARE(counts.value(icloud.profileId).toULongLong(), 1ULL);
  const auto older = qdbus_cast<QVariantMap>(first.value("olderProfiles"));
  QCOMPARE(older.size(), 1);
  QCOMPARE(older.value(fastmail.profileId).toLongLong(), 3000LL);
  const auto last = first.value("messages").toList().last().toMap();
  const auto second = call("GetUnifiedPage", {QStringLiteral("inbox"),
      last.value("receivedAtUtcMs"), last.value("messageId"), 2u});
  QCOMPARE(first.value("messages").toList() + second.value("messages").toList(), rows);
  QVERIFY(!second.value("hasMore").toBool());
  const auto folder = call("GetMailboxPage", {fastmail.profileId, aliasId, 0LL, QString{}, 1u});
  QVERIFY(folder.value("hasMore").toBool());
  QCOMPARE(folder.value("messages").toList().first().toMap().value("recipients"),
           newest.value("recipients"));
  QVERIFY(set(7, false).value("accepted").toBool());
  QVERIFY(!call("GetUnifiedPage", {QStringLiteral("inbox"), 0LL, QString{}, 2u})
               .value("canFetchOlder").toBool());
  QCOMPARE(unified("inbox").size(), 3);
  QCOMPARE(unified("sent").size(), 3);
  QCOMPARE(unified("trash").size(), 3);
  QCOMPARE(unified("junk").size(), 3);
  QVERIFY(call("GetUnifiedPage", {QStringLiteral("archive"), 0LL, QString{}, 10u})
              .contains("error"));
}

void EmaildMailboxServiceTest::windowManagesPrivateMailboxOptions() {
  using namespace Qt::StringLiterals;
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath("emaild"));
  QVERIFY(storage.open().ok());
  const auto work = binding(u"Work"_s);
  const auto office = id(), first = id();
  seed(storage, work, office, {envelope(first, 1, 1000)});
  EmailEngineService service(storage, nullptr, [&](const QString &owner) {
    return owner == app.baseService();
  });
  QVERIFY(engine.registerObject(emailObjectPath, &service,
      QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals));
  const auto args = QVariantList{work.profileId, work.bindingReceipt, work.bindingGeneration};
  QVERIFY(call("GetMailboxOptions", {work.profileId, id(), work.bindingGeneration}).contains("error"));
  HyprShelld::EmailClient client(app, nullptr, [&](const auto &, const auto &owner) {
    return owner == engine.baseService();
  });
  client.start();
  QTRY_VERIFY(!client.busy() && client.messages().size() == 1);
  const auto token = client.profiles().first().toMap().value("draftScope").toString();
  QVERIFY(!token.isEmpty());
  client.requestMailboxOptions(token);
  QTRY_VERIFY(!client.mailboxOptionsBusy());
  QCOMPARE(client.mailboxOptions().value("cacheLimit").toInt(), 128);
  QSignalSpy saved(&client, &HyprShelld::EmailClient::mailboxOptionsSaved);
  QVariantMap folder{{"folderId", office}, {"alias", "Studio"}, {"muted", true}};
  QVariantMap options{{"colorSlot", "companion"}, {"cacheLimit", 64}, {"clearCache", false},
                     {"quietStart", 1320}, {"quietEnd", 360}, {"folders", QVariantList{folder}}};
  client.saveMailboxOptions(token, 1, options);
  QTRY_VERIFY(!client.mailboxOptionsBusy());
  QVERIFY2(saved.size() == 1, qPrintable(client.mailboxOptionsError()));
  QTRY_VERIFY(!client.busy() && client.folders().first().toMap().value("name") == u"Studio"_s);
  QCOMPARE(client.profiles().first().toMap().value("colorSlot"), u"companion"_s);
  QCOMPARE(client.messages().first().toMap().value("messageId"), first);
  const auto conflict = call("SetMailboxOptions", args + QVariantList{1ULL, options});
  QVERIFY(conflict.value("error").toString().endsWith(".RevisionConflict"));
  options["folders"] = "bad";
  QVERIFY(call("SetMailboxOptions", args + QVariantList{2ULL, options}).contains("error"));
  const auto folders = call("ListSearchFolders", args).value("folders").toList();
  QCOMPARE(folders.first().toMap().value("name"), u"Studio"_s);
  client.requestMailboxOptions({});
  client.requestMailboxOptions(token);
  QTRY_COMPARE(client.mailboxOptions().value("revision").toULongLong(), 2ULL);
  const auto live = client.mailboxOptions().value("folders").toList().first().toMap();
  QCOMPARE(live.value("alias"), u"Studio"_s);
  QVERIFY(live.value("muted").toBool());
  QVERIFY(live.value("name") != u"Studio"_s);
  QCOMPARE(client.mailboxOptions().value("quietStart"), 1320);
  QCOMPARE(client.mailboxOptions().value("quietEnd"), 360);
  service.setAuthorityAvailable(false);
  QVERIFY(call("GetMailboxOptions", args).contains("error"));
}

void EmaildMailboxServiceTest::smartMailboxesUseLiveScopedSearch() {
  using namespace Qt::StringLiterals;
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath("emaild"));
  QVERIFY(storage.open().ok());
  const auto personal = binding(u"Personal"_s), work = binding(u"Work"_s);
  const auto home = id(), office = id(), first = id(), second = id();
  seed(storage, personal, home, {envelope(first, 1, 1000)});
  seed(storage, work, office, {envelope(second, 1, 2000)});
  EmailEngineService service(storage, nullptr, [&](const QString &owner) {
    return owner == app.baseService();
  });
  QVERIFY(engine.registerObject(emailObjectPath, &service,
      QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals));
  const QVariantMap query{{"sender", "avery"}, {"exclude", "  Shipping  "},
                          {"profileId", work.profileId}, {"folderId", office}};
  auto invalid = query;
  invalid["folderId"] = home;
  QVERIFY(call("SaveSmartMailbox", {QString{}, 0ULL, "Private", invalid}).contains("error"));
  const auto created = call("SaveSmartMailbox", {QString{}, 0ULL, "Private", query});
  const auto key = created.value("savedId").toString();
  QVERIFY(EmailStorage::validOpaqueId(key));
  QVERIFY(!call("GetSnapshot", {}).contains("mailboxes"));
  QVERIFY(call("SaveSmartMailbox", {QString{}, 0ULL, "PRIVATE", query}).value("error")
              .toString().endsWith(".DuplicateMailboxName"));
  storage.close();
  QVERIFY(storage.open().ok());
  HyprShelld::EmailClient client(app, nullptr, [&](const auto &, const auto &owner) {
    return owner == engine.baseService();
  });
  client.start();
  QTRY_VERIFY(!client.busy() && !client.smartMailboxBusy() && client.messages().size() == 2);
  QCOMPARE(client.smartMailboxes().size(), 1);
  client.setRememberSearches(true);
  QVERIFY(client.openSmartMailbox(key));
  QTRY_VERIFY(!client.busy() && client.messages().size() == 1);
  QCOMPARE(client.messages().first().toMap().value("messageId"), second);
  QCOMPARE(client.searchQuery().value("exclude").toString(), u"Shipping"_s);
  QVERIFY(client.searchHistory().isEmpty());
  QSignalSpy saved(&client, &HyprShelld::EmailClient::smartMailboxSaved);
  client.saveSmartMailbox(key, 1, u"Both"_s, {{"unread", true}});
  QTRY_COMPARE(saved.size(), 1);
  QCOMPARE(saved.first().first().toString(), key);
  QVERIFY(client.openSmartMailbox(key));
  QTRY_VERIFY(!client.busy() && client.messages().size() == 2);
  QVERIFY(call("DeleteSmartMailbox", {key, 1ULL}).value("error").toString().endsWith(".Conflict"));
  QVERIFY(call("SaveSmartMailbox", {key, 1ULL, "Old", query}).value("error").toString().endsWith(".Conflict"));
  client.deleteSmartMailbox(key, 2);
  QTRY_VERIFY(!client.smartMailboxBusy() && !client.busy() && client.smartMailboxes().isEmpty());
  QVERIFY(!client.searchActive() && client.searchHistory().isEmpty());
  QCOMPARE(client.messages().size(), 2);
  service.setAuthorityAvailable(false);
  QVERIFY(call("ListSmartMailboxes", {}).contains("error"));
}

void EmaildMailboxServiceTest::searchesBoundedLocalMailAcrossAccounts() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath("emaild"));
  QVERIFY(storage.open().ok());
  const auto personal = binding(QStringLiteral("Personal"));
  const auto work = binding(QStringLiteral("Work"));
  const auto home = id(), office = id(), first = id(), second = id(), old = id();
  const auto date = QDate(2026, 11, 1).startOfDay().toMSecsSinceEpoch();
  seed(storage, personal, home, {envelope(old, 1, date - 1), envelope(first, 2, date)});
  seed(storage, work, office, {envelope(second, 1, date)});
  const ProfileScope scope{personal.profileId, personal.bindingReceipt, 7};
  const auto local = storage.readMessage(scope, home, first);
  QVERIFY(storage.cacheMessageText(scope, local.source, u"March workshop",
                                   u"<p>markup only</p>").ok());
  EmailEngineService service(storage, nullptr, [&](const QString &owner) {
    return owner == app.baseService();
  });
  QVERIFY(engine.registerObject(emailObjectPath, &service, QDBusConnection::ExportAllSlots));
  const auto search = [&](const QVariantMap &filters, uint limit = 100, const QVariantMap &after = {}) {
    return call("SearchMessages", {filters, after.value("receivedAtUtcMs", 0LL),
                                    after.value("messageId", QString{}), limit});
  };
  const QVariantMap query{{"sender", "AVERY"}, {"recipient", "user@"}, {"subject", "Fixture"},
                          {"fromDate", "2026-11-01"}, {"toDate", "2026-11-01"},
                          {"starred", true}, {"unread", true}};
  const auto page = search(query, 1);
  QCOMPARE(page.value("state").toString(), QStringLiteral("ready"));
  QVERIFY(page.value("hasMore").toBool());
  const auto row = page.value("messages").toList().value(0).toMap();
  QCOMPARE(row.value("messageId").toString(), qMin(first, second));
  const auto last = search(query, 1, row);
  QVERIFY(!last.value("hasMore").toBool());
  const auto next = last.value("messages").toList().value(0).toMap();
  QCOMPARE(next.value("messageId").toString(), qMax(first, second));
  QVERIFY(row.value("accountName") != next.value("accountName"));
  auto narrowed = query;
  narrowed["exclude"] = "WORKSHOP";
  const auto remaining = search(narrowed, 1);
  QCOMPARE(remaining.value("messages").toList().size(), 1);
  QCOMPARE(remaining.value("messages").toList().first().toMap().value("messageId"), second);
  QVERIFY(!remaining.value("hasMore").toBool());
  narrowed["includeBody"] = false;
  QCOMPARE(search(narrowed).value("messages").toList().size(), 2);
  const auto hidden = search({{"exclude", "fixture"}});
  QCOMPARE(hidden.value("state").toString(), QStringLiteral("ready"));
  QVERIFY(hidden.value("messages").toList().isEmpty());
  QVERIFY(search({{"exclude", false}}).contains("error"));
  const auto body = search({{"text", "WORKSHOP"}}).value("messages").toList();
  QCOMPARE(body.size(), 1);
  const auto match = body.first().toMap();
  QCOMPARE(match.value("profileId"), personal.profileId);
  QCOMPARE(match.value("folderId"), home);
  QCOMPARE(match.value("searchSnippet"), QStringLiteral("March workshop"));
  QVERIFY(!match.contains("bindingReceipt") && !match.contains("plainText") &&
          !match.contains("nativeId") && !match.contains("htmlText"));
  for (const auto &filter : QList<QVariantMap>{{{"text", "workshop"}, {"includeBody", false}},
                                                {{"text", "markup only"}}, {{"attachments", true}},
                                                {{"text", "workshop"}, {"profileId", work.profileId}}}) {
    const auto none = search(filter);
    QCOMPARE(none.value("state").toString(), QStringLiteral("ready"));
    QVERIFY(none.value("messages").toList().isEmpty());
  }
  const auto scoped = search({{"text", "Fixture"}, {"profileId", work.profileId}, {"folderId", office}});
  QCOMPARE(scoped.value("messages").toList().size(), 1);
  QVERIFY(search({{"text", "Fixture"}, {"profileId", work.profileId}, {"folderId", home}}).contains("error"));
  for (const auto &bad : QList<QVariantMap>{{}, {{"text", "  "}}, {{"text", "x\ny"}},
             {{"text", QString(257, 'x')}}, {{"toDate", "2026-02-29"}},
             {{"fromDate", "2026-12-02"}, {"toDate", "2026-12-01"}},
             {{"unread", 1}}, {{"unread", true}, {"folderId", home}},
             {{"text", "x"}, {"bcc", "hidden"}}}) {
    QCOMPARE(search(bad).value("error").toString(),
             QStringLiteral("org.hyprshelld.Email1.Error.InvalidRequest"));
  }
  QVERIFY(search(query, 201).contains("error"));
  QVERIFY(search(query, 1, {{"receivedAtUtcMs", date}}).contains("error"));
  QVERIFY(storage.prepareProfilePause(work.profileId, work.bindingReceipt, 8).ok());
  QCOMPARE(search(query).value("messages").toList().size(), 1);
  QVERIFY(search({{"text", "Fixture"}, {"profileId", work.profileId}}).contains("error"));
  service.setAuthorityAvailable(false);
  QVERIFY(search(query).contains("error"));
}

void EmaildMailboxServiceTest::conversationsKeepRealFoldersAndPageCursors() {
  using namespace Qt::StringLiterals;
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath("emaild"));
  QVERIFY(storage.open().ok());
  const auto home = binding(u"Home"_s);
  const auto work = binding(u"Work"_s);
  const auto folder = id();
  QVector<ImapMessageEnvelope> mail;
  for (int i = 1; i <= 101; ++i)
    mail.append(envelope(id(), i, i + 100));
  for (auto &item : mail)
    item.modSequence = 42;
  const auto anchor = mail.last();
  seed(storage, home, folder, mail);
  auto sent = inbox(id(), 1, 0);
  sent.serverIdentity = u"Sent"_s;
  sent.specialUse = u"sent"_s;
  auto reply = envelope(id(), 1, 9000, true);
  reply.rfcMessageId = u"<reply@example.test>"_s;
  reply.replyHeaders = ReplyHeaders{.to = reply.recipients, .references = {anchor.rfcMessageId}};
  const auto write = storage.applyImapSync(home.profileId, home.bindingReceipt, 7,
      {inbox(folder, 101), sent}, {.folderId = sent.folderId, .uidValidity = 41,
        .uidNext = 2, .highestModSequence = 100, .cursor = u"2"_s, .messages = {reply},
        .firstUid = 1, .endUid = 2});
  QVERIFY2(write.ok(), qPrintable(write.detail));
  const ProfileScope homeScope{home.profileId, home.bindingReceipt, home.bindingGeneration};
  const auto child = storage.readMessage(homeScope, sent.folderId, reply.messageId);
  QVERIFY(child.ok());
  QVERIFY(storage.cacheMessageText(homeScope, child.source, u"Sent response\n  Quick update.").ok());
  // Same Message-ID and subject in another account cannot join this thread.
  auto other = envelope(id(), 1, 202);
  other.rfcMessageId = anchor.rfcMessageId;
  other.subject = anchor.subject;
  seed(storage, work, id(), {other});

  EmailEngineService service(storage, nullptr, [&](const QString &owner) {
    return owner == app.baseService();
  });
  QMap<QString, QStringList> flags;
  service.setSyncRuntime([&](auto account, MailboxTarget target, auto done) {
    if (account.profileId != home.profileId)
      return false;
    if (!target.flags)
      return false;
    flags[target.id] += target.flags->ids;
    EmailSyncOutcome changed{u"complete"_s, {}};
    changed.confirmedMessages = target.flags->ids;
    done(changed);
    return true;
  }, {});
  QVERIFY(engine.registerObject(emailObjectPath, &service,
      QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals));
  QVERIFY(!call("GetUnifiedInbox", {100u}).contains("conversations"));
  const auto page = call("GetUnifiedPage", {u"inbox"_s, 0LL, QString{}, 100u});
  QCOMPARE(page.value("messages").toList().size(), 100);
  QVERIFY(page.contains("conversations"));
  HyprShelld::EmailClient client(app, nullptr, [&](const auto &, const auto &owner) {
    return owner == engine.baseService();
  });
  client.start();
  QTRY_VERIFY(!client.busy() && client.messages().size() == 101);
  const auto first = client.messages();
  QVERIFY(!first.first().toMap().contains("conversationId"));
  QCOMPARE(first.at(1).toMap().value("conversationId"), anchor.messageId);
  QCOMPARE(first.at(1).toMap().value("conversationPreview"), u"Sent response Quick update."_s);
  const auto related = first.last().toMap();
  QCOMPARE(related.value("messageId"), reply.messageId);
  QCOMPARE(related.value("conversationId"), anchor.messageId);
  QCOMPARE(related.value("folderName"), sent.serverIdentity);
  QVERIFY(related.value("conversationContext").toBool() && related.value("conversationSent").toBool());
  QVERIFY(!related.contains("threadId") && !related.contains("references"));
  client.olderMessages();
  QTRY_VERIFY(!client.busy() && client.messages().size() == 2);
  QCOMPARE(client.messages().first().toMap().value("messageId"), mail[1].messageId);
  client.newerMessages();
  QTRY_VERIFY(!client.busy() && client.messages() == first);
  client.selectMessage(reply.messageId);
  QTRY_COMPARE(client.reading().value("state").toString(), u"cached"_s);
  QSignalSpy completed(&client, &HyprShelld::EmailClient::messageFlagsFinished);
  client.setMessageFlag({anchor.messageId, reply.messageId}, u"star"_s);
  QTRY_COMPARE(completed.size(), 1);
  QCOMPARE(flags.size(), 2);
  QCOMPARE(flags.value(folder), QStringList{anchor.messageId});
  QCOMPARE(flags.value(sent.folderId), QStringList{reply.messageId});

  client.selectProfile(home.profileId);
  QTRY_VERIFY(!client.busy() && client.messages().size() == 101);
  QCOMPARE(client.messages().last().toMap().value("folderId"), folder);
  QString scope;
  for (const auto &item : client.profiles())
    if (item.toMap().value("profileId") == home.profileId)
      scope = item.toMap().value("draftScope").toString();
  QVERIFY(!scope.isEmpty());
  QSignalSpy saved(&client, &HyprShelld::EmailClient::saved);
  client.save(client.density(), client.readingPane(), {{scope, false}});
  QTRY_COMPARE(saved.size(), 1);
  QTRY_VERIFY(!client.busy() && client.messages().size() == 100);
  QVERIFY(!client.messages().first().toMap().contains("conversationId"));
  QVERIFY(storage.snapshot().profiles.last().conversationView);
  client.save(u"compact"_s, client.readingPane(), {{scope, true}});
  QTRY_VERIFY(!client.busy() && client.messages().size() == 101);
  QVERIFY(client.messages().first().toMap().value("conversationPreview").toString().isEmpty());
  client.searchMessages({{"text", "fixture"}});
  QTRY_VERIFY(!client.searching() && !client.messages().isEmpty());
  for (const auto &item : client.messages())
    QVERIFY(!item.toMap().contains("conversationId"));
}

void EmaildMailboxServiceTest::loadOlderReopensFirstChangedPage_data() {
  QTest::addColumn<QString>("adapter");
  QTest::addColumn<QString>("role");
  QTest::addColumn<bool>("snooze");
  QTest::addColumn<bool>("reconnect");
  QTest::addColumn<bool>("failLast");
  QTest::newRow("hidden") << "imap-smtp" << "inbox" << true << false << false;
  QTest::newRow("retained") << "gmail-api" << "inbox" << true << true << false;
  QTest::newRow("late-failure") << "imap-smtp" << "inbox" << true << false << true;
  QTest::newRow("single") << "imap-smtp" << "" << false << false << false;
  QTest::newRow("sent") << "microsoft-graph-mail" << "sent" << false << false << false;
  QTest::newRow("trash") << "fastmail-jmap-mail" << "trash" << false << false << false;
  QTest::newRow("junk") << "imap-smtp" << "junk" << false << false << false;
}

void EmaildMailboxServiceTest::loadOlderReopensFirstChangedPage() {
  using namespace Qt::StringLiterals;
  QFETCH(QString, adapter);
  QFETCH(QString, role);
  QFETCH(bool, snooze);
  QFETCH(bool, reconnect);
  QFETCH(bool, failLast);
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath("emaild"));
  QVERIFY(storage.open().ok());
  auto first = binding(u"First"_s);
  first.adapterKind = adapter;
  const auto second = binding(u"Second"_s);
  const bool combined = !role.isEmpty();
  const auto makeFolder = [&] {
    auto folder = inbox(id(), 300);
    if (combined)
      folder.specialUse = role;
    return folder;
  };
  const auto a = makeFolder(), b = makeFolder();
  const QString proof(64, 'a');
  const auto store = [&](const EmailProfileBinding &account, const ImapFolderInventoryEntry &folder,
                         quint64 start, QVector<ImapMessageEnvelope> items, bool older) {
    ImapEnvelopeBatch batch{.folderId = folder.folderId, .uidValidity = 41, .uidNext = 301,
                            .highestModSequence = 400, .cursor = u"301"_s,
                            .messages = std::move(items), .older = older};
    if (account.adapterKind == u"imap-smtp") {
      batch.firstUid = start;
      batch.endUid = older ? 41 : 301;
    } else {
      for (auto &item : batch.messages)
        item.nativeId = item.messageId;
      batch.apiPage = older ? ImapEnvelopeBatch::ApiPage::Older : ImapEnvelopeBatch::ApiPage::First;
      batch.cursor = older ? u"api:"_s : u"api:more"_s;
    }
    return storage.applyImapSync(account.profileId, account.bindingReceipt, account.bindingGeneration,
                                 {folder}, batch, {}, proof).ok();
  };

  // The 251 visible rows span three pages. The newest UID has a much
  // earlier date than page three, even when the row itself is hidden.
  QVector<ImapMessageEnvelope> left, right;
  QList<QPair<qint64, QString>> order;
  for (int i = 0; i < 251; ++i) {
    auto &rows = combined && i % 2 ? right : left;
    const auto row = envelope(id(), 41 + rows.size(), 10000 - i);
    order.append({-row.internalDateUtcMs, row.messageId});
    rows.append(row);
  }
  const auto stray = envelope(id(), 300, 1);
  left.append(stray);
  QVERIFY(storage.reconcileProfile(first).ok());
  QVERIFY(store(first, a, 41, left, false));
  if (snooze) {
    const auto until = (QDateTime::currentMSecsSinceEpoch() / 60000 + 60) * 60000;
    QVERIFY(storage.setSnooze({first.profileId, first.bindingReceipt, first.bindingGeneration},
                              a.folderId, stray.messageId, 0, until).ok());
    if (reconnect) {
      ++first.bindingGeneration;
      first.bindingReceipt = id();
      QVERIFY(storage.reconcileProfile(first).ok());
      // Sign-in retains the older snooze but requires a fresh head page.
      left.removeLast();
      QVERIFY(store(first, a, 41, left, false));
      QVERIFY(storage.reconcileSnoozes({first.profileId, first.bindingReceipt,
          first.bindingGeneration}).nextUtcMs == until);
    }
  } else {
    order.append({-stray.internalDateUtcMs, stray.messageId});
  }
  if (combined) {
    QVERIFY(storage.reconcileProfile(second).ok());
    QVERIFY(store(second, b, 41, right, false));
  }
  EmailEngineService service(storage, nullptr, [&](const QString &owner) {
    return owner == app.baseService();
  });
  QMap<QString, EmailEngineService::SyncCompletion> waiting;
  service.setSyncRuntime([&](auto account, MailboxTarget target, auto done) {
    if (!target.older || target.id != (combined ? role : a.folderId))
      return false;
    waiting.insert(account.profileId, std::move(done));
    return true;
  }, {});
  QVERIFY(engine.registerObject(emailObjectPath, &service,
      QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals));
  HyprShelld::EmailClient client(app, nullptr, [&](const auto &, const auto &owner) {
    return owner == engine.baseService();
  });
  client.start();
  QTRY_VERIFY(!client.busy() && !client.activeFolder().isEmpty());
  client.selectProfile(combined ? u"unified-"_s + role : first.profileId);
  const auto matches = [&](int offset) {
    const auto rows = client.messages();
    if (rows.size() != std::min<qsizetype>(100, order.size() - offset))
      return false;
    for (const auto &row : rows)
      if (row.toMap().value("messageId") != order.at(offset++).second)
        return false;
    return true;
  };
  for (int offset : {0, 100, 200}) {
    QTRY_VERIFY(!client.busy());
    QVERIFY(matches(offset));
    client.olderMessages();
  }
  // Checks share a worker. The second account must keep the list pinned
  // even when its older page is still waiting for the first to finish.
  QTRY_COMPARE(waiting.size(), 1);
  QVector<ImapMessageEnvelope> extra;
  for (int i = 1; i <= 40; ++i) {
    // New rows tie existing timestamps in page two.
    const auto row = envelope(id(), i, 9850 - i);
    extra.append(row);
    order.append({-row.internalDateUtcMs, row.messageId});
  }
  QVERIFY(store(first, a, 1, extra, true));
  std::sort(order.begin(), order.end());
  const auto current = client.messages();
  const auto finish = [&](const QString &key) {
    if (key == second.profileId && failLast) {
      waiting.take(key)({u"degraded"_s, u"offline"_s});
      return;
    }
    if (key == second.profileId)
      QVERIFY(store(second, b, 1, {}, true));
    waiting.take(key)({u"metadata-ready"_s, {}});
  };
  const auto initial = waiting.firstKey();
  finish(initial);
  if (combined) {
    QTRY_VERIFY(waiting.contains(initial == first.profileId ? second.profileId : first.profileId));
    QTRY_VERIFY(!client.busy() && client.profiles().first().toMap().value("syncing").toBool());
    QVERIFY(client.messages() == current);
    finish(waiting.firstKey());
  }
  QTRY_VERIFY(!client.busy() && !client.profiles().first().toMap().value("syncing").toBool());
  QVERIFY(matches(100));
  QVERIFY(client.hasNewer() && client.hasOlder());
  for (int pass = 0; pass < 2; ++pass) {
    client.newerMessages();
    QTRY_VERIFY(!client.busy());
    QVERIFY(matches(0));
    for (int offset : {100, 200}) {
      client.olderMessages();
      QTRY_VERIFY(!client.busy());
      QVERIFY(matches(offset));
    }
    QVERIFY(!client.hasOlder());
    QCOMPARE(client.canFetchOlder(), failLast);
    client.newerMessages();
    QTRY_VERIFY(!client.busy());
    QVERIFY(matches(100));
  }
}

void EmaildMailboxServiceTest::windowSearchesAndPagesThroughTheEngine() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath("emaild"));
  QVERIFY(storage.open().ok());
  const auto home = binding(QStringLiteral("Personal"));
  const auto work = binding(QStringLiteral("Work"));
  const auto inboxId = id(), officeId = id();
  QVector<ImapMessageEnvelope> personal, business;
  for (int i = 1; i <= 60; ++i) {
    personal.append(envelope(id(), i, 2 * i));
    business.append(envelope(id(), i, 2 * i + 1));
  }
  seed(storage, home, inboxId, personal);
  seed(storage, work, officeId, business);
  EmailEngineService service(storage, nullptr, [&](const QString &owner) {
    return owner == app.baseService();
  });
  QVERIFY(engine.registerObject(emailObjectPath, &service,
      QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals));
  HyprShelld::EmailClient client(app, nullptr, [&](const auto &, const auto &owner) {
    return owner == engine.baseService();
  });
  client.start();
  QTRY_VERIFY(!client.busy() && client.messages().size() == 100);
  client.olderMessages();
  QTRY_VERIFY(!client.busy() && client.messages().size() == 20);
  const auto previous = client.messages();
  client.loadSearchFolders(home.profileId);
  client.loadSearchFolders(work.profileId);
  QTRY_VERIFY(!client.loadingSearchFolders());
  QVERIFY(client.searchFoldersError().isEmpty());
  QCOMPARE(client.searchFolders().size(), 1);
  const auto folder = client.searchFolders().first().toMap();
  QCOMPARE(folder.value("profileId"), work.profileId);
  QCOMPARE(folder.value("folderId"), officeId);
  QCOMPARE(folder.value("name"), QStringLiteral("INBOX"));
  client.searchMessages({{"text", "fixture"}});
  QTRY_VERIFY(!client.searching());
  QVERIFY2(client.searchError().isEmpty(), qPrintable(client.searchError()));
  QCOMPARE(client.messages().size(), 100);
  QVERIFY(!client.hasNewer() && client.hasOlder() && !client.canFetchOlder());
  QCOMPARE(client.messages().first().toMap().value("accountName"), work.displayName);
  client.olderMessages();
  QTRY_VERIFY(!client.searching());
  QVERIFY(client.hasNewer() && !client.hasOlder());
  QCOMPARE(client.messages().size(), 20);
  QCOMPARE(client.messages().last().toMap().value("messageId"), personal.first().messageId);
  client.newerMessages();
  QTRY_VERIFY(!client.searching() && client.messages().size() == 100);
  client.searchMessages({{"text", "fixture"}, {"profileId", work.profileId}, {"folderId", officeId}});
  QTRY_VERIFY(!client.searching());
  QCOMPARE(client.messages().size(), 60);
  client.clearSearch();
  QTRY_VERIFY(!client.busy() && client.messages() == previous);
  QVERIFY(client.hasNewer() && !client.searchActive());
  QVERIFY(call("ListSearchFolders", {home.profileId, work.bindingReceipt, 7ULL}).contains("error"));
  client.searchMessages({{"text", "fixture"}});
  client.clearSearch();
  QTRY_VERIFY(!client.busy() && client.messages() == previous);
}

void EmaildMailboxServiceTest::rejectsLateSearchAfterPeerLoss() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath("emaild"));
  QVERIFY(storage.open().ok());
  seed(storage, binding(QStringLiteral("Work")), id(), {envelope(id(), 1, 1000)});
  int checks = 0;
  EmailEngineService service(storage, nullptr, [&](const QString &) { return ++checks == 1; });
  QVERIFY(engine.registerObject(emailObjectPath, &service, QDBusConnection::ExportAllSlots));
  const auto result = call("SearchMessages", {QVariantMap{{"text", "fixture"}}, 0LL, QString{}, 100u});
  QCOMPARE(checks, 2);
  QVERIFY(result.contains("error") && !result.contains("messages"));
}

void EmaildMailboxServiceTest::organizationRequiresBoundOneUseUndo() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath("emaild"));
  QVERIFY(storage.open().ok());
  const auto profile = binding(QStringLiteral("Personal"));
  const auto folder = id(), destination = id(), original = id(), newId = id();
  seed(storage, profile, folder, {envelope(original, 1, 1000)});
  bool trusted = false;
  EmailEngineService service(storage, nullptr, [&](const QString &owner) {
    return trusted && owner == app.baseService();
  });
  QVERIFY(engine.registerObject(emailObjectPath, &service, QDBusConnection::ExportAllSlots));
  int requests = 0;
  bool refuseUndo = true;
  MailboxTarget observed;
  service.setSyncRuntime([&](auto, MailboxTarget target, auto done) {
    observed = target;
    ++requests;
    EmailSyncOutcome result{QStringLiteral("complete"), {}};
    result.confirmedMessages = {original};
    if (target.organization && target.organization->action == u"undo" && refuseUndo) {
      refuseUndo = false;
      result.state = QStringLiteral("access");
      result.confirmedMessages.clear();
    }
    if (target.organization && target.organization->action != u"undo")
      result.moves.append(MovedMessage{
          {original, folder, QStringLiteral("Private source"), 41, 1, 2049, {}},
          {newId, destination, QStringLiteral("Private destination"), 72, 7, 2049, {}}});
    done(result);
    return true;
  }, {});
  const auto send = [&](QString action, QString dest = {}, QString token = {},
                        QStringList selection = {}, quint64 generation = 7) {
    if (selection.isEmpty())
      selection << original;
    return call("OrganizeMessages", {profile.profileId, profile.bindingReceipt,
        generation, folder, selection, action, dest, token});
  };
  QVERIFY(send("archive").contains("error"));
  QVERIFY(send("junk").contains("error"));
  trusted = true;
  QVERIFY(send("delete").contains("error"));
  QVERIFY(send("move").contains("error"));
  QVERIFY(send("move", folder).contains("error"));
  QVERIFY(send("trash", destination).contains("error"));
  QVERIFY(send("junk", destination).contains("error"));
  QVERIFY(send("not-junk", {}, id()).contains("error"));
  QVERIFY(send("archive", {}, id()).contains("error"));
  QVERIFY(send("trash", {}, {}, {original, original}).contains("error"));
  QVERIFY(send("trash", {}, {}, {original}, 8).contains("error"));
  QVERIFY(send("undo", {}, id()).contains("error"));
  QCOMPARE(requests, 0);
  const auto filed = send("move", destination);
  QCOMPARE(filed.size(), 3);
  QVERIFY(observed.organization);
  QCOMPARE(observed.organization->destination, destination);
  QCOMPARE(filed.value("confirmed").toStringList(), QStringList{original});
  const auto wire = QJsonDocument::fromVariant(filed).toJson();
  QVERIFY(!wire.contains("Private") && !wire.contains(newId.toUtf8()));
  const auto token = filed.value("undoToken").toString();
  QVERIFY(EmailStorage::validOpaqueId(token));
  QVERIFY(send("undo", destination, token).contains("error"));
  QVERIFY(send("undo", {}, token, {id()}).contains("error"));
  QVERIFY(send("undo", {}, token, {original}, 8).contains("error"));
  QCOMPARE(requests, 1);
  const auto refused = send("undo", {}, token);
  QCOMPARE(refused.value("state").toString(), QStringLiteral("access"));
  const auto retry = refused.value("undoToken").toString();
  QVERIFY(EmailStorage::validOpaqueId(retry) && token != retry);
  QVERIFY(send("undo", {}, token).contains("error"));
  const auto undone = send("undo", {}, retry);
  QCOMPARE(undone.value("state").toString(), QStringLiteral("complete"));
  QVERIFY(undone.value("undoToken").toString().isEmpty());
  QCOMPARE(observed.organization->inverse.size(), 1);
  QCOMPARE(observed.organization->inverse.first().to.messageId, newId);
  QVERIFY(send("undo", {}, retry).contains("error"));
  QCOMPARE(requests, 3);
  const auto another = send("trash").value("undoToken").toString();
  service.setAuthorityAvailable(false);
  service.setAuthorityAvailable(true);
  QVERIFY(send("undo", {}, another).contains("error"));
  QCOMPARE(requests, 4);
  for (const auto &action : {QStringLiteral("junk"), QStringLiteral("not-junk")}) {
    const auto report = send(action);
    QCOMPARE(report.value("state").toString(), QStringLiteral("complete"));
    QCOMPARE(report.value("confirmed").toStringList(), QStringList{original});
    QVERIFY(report.value("undoToken").toString().isEmpty());
    QCOMPARE(observed.organization->action, action);
  }
}

void EmaildMailboxServiceTest::organizationPreservesOfflineCopiesAndLabels() {
  QTemporaryDir temporary;
  const auto path = temporary.filePath("emaild");
  EmailStorage storage(path);
  QVERIFY(storage.open().ok());
  auto profile = binding(QStringLiteral("Gmail"));
  profile.adapterKind = QStringLiteral("gmail-api");
  QVERIFY(storage.reconcileProfile(profile).ok());
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 7};
  QVector<ImapFolderInventoryEntry> inventory;
  for (const auto &name : {QStringLiteral("INBOX"), QStringLiteral("Label_1"), QStringLiteral("TRASH")}) {
    auto box = inbox(id(), name == u"TRASH" ? 0 : 1, name == u"TRASH" ? 0 : 1);
    box.serverIdentity = name;
    box.specialUse = name == u"INBOX" ? "inbox" : name == u"TRASH" ? "trash" : "none";
    box.uidValidity = 1;
    inventory.append(box);
  }
  for (const auto &box : inventory) {
    auto header = envelope(EmailStorage::messageIdFor(scope.profileId, box.folderId, 1, 1), 1, 1000);
    header.nativeId = QStringLiteral("fixture123");
    ImapEnvelopeBatch batch{.folderId = box.folderId, .uidValidity = 1, .uidNext = 2,
                            .cursor = QStringLiteral("api:next"),
                            .apiPage = ImapEnvelopeBatch::ApiPage::First};
    if (box.specialUse != u"trash")
      batch.messages.append(header);
    const auto written = storage.applyImapSync(scope.profileId, scope.bindingReceipt, 7, inventory, batch);
    QVERIFY2(written.ok(), qPrintable(written.detail));
  }
  auto member = [&](int index) {
    const auto &folder = inventory[index];
    return MessageSource{EmailStorage::messageIdFor(scope.profileId, folder.folderId, 1, 1),
                          folder.folderId, folder.serverIdentity, 1, 1, 2049, QStringLiteral("fixture123")};
  };
  const auto source = member(0), label = member(1), trash = member(2);
  const auto text = QStringLiteral("Offline message");
  QVERIFY(storage.cacheMessageText(scope, source, text).ok());
  auto verify = [&](bool trashed) {
    const auto folders = storage.queryImapFolders(scope.profileId, scope.bindingReceipt, 7);
    QVERIFY(folders.ok());
    QCOMPARE(folders.folders.size(), 3);
    for (const auto &entry : folders.folders) {
      const auto &box = entry.folder;
      const bool present = (box.specialUse == u"trash") == trashed;
      const auto rows = storage.queryImapMessages(scope.profileId, scope.bindingReceipt, 7,
                                                  box.folderId, 2);
      QVERIFY(rows.ok());
      QCOMPARE(rows.messages.size(), present ? 1 : 0);
      QCOMPARE(box.totalMessages.value_or(99), present ? 1ULL : 0ULL);
      QCOMPARE(box.unreadMessages.value_or(99), present ? 1ULL : 0ULL);
      if (present) {
        const auto &row = rows.messages.first();
        QCOMPARE(row.keywords, QStringList{"fixture"});
        QCOMPARE(row.systemFlags, imapMessageFlagFlagged);
        const auto saved = storage.readMessage(scope, box.folderId, row.messageId);
        QVERIFY(saved.ok());
        QCOMPARE(saved.cachedText.value_or(QString{}), text);
      }
    }
  };
  const QStringList before{source.serverIdentity, label.serverIdentity};
  const QStringList after{label.serverIdentity, trash.serverIdentity};
  QVector<MovedMessage> forward{{source, trash, before, after}};
  QVERIFY(storage.applyMoves(scope, forward).ok());
  verify(true);
  QVERIFY(!storage.applyMoves(scope, forward).ok());
  QVector<MovedMessage> reverse{{trash, source, after, before}};
  QVERIFY(storage.applyMoves(scope, reverse).ok());
  storage.close();
  QVERIFY(storage.open().ok());
  verify(false);
}

void EmaildMailboxServiceTest::flagChangesRequireAnActivePrivatePeer() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath("emaild"));
  QVERIFY(storage.open().ok());
  auto profile = binding(QStringLiteral("Work"));
  const auto folder = id();
  const QStringList ids{id(), id()};
  seed(storage, profile, folder, {envelope(ids[0], 1, 1000), envelope(ids[1], 2, 2000, true)});

  bool trusted = false;
  EmailEngineService service(storage, nullptr, [&](const QString &owner) {
    return trusted && owner == app.baseService();
  });
  QVERIFY(engine.registerObject(emailObjectPath, &service, QDBusConnection::ExportAllSlots));
  int requests = 0;
  bool revoke = false;
  MailboxTarget observed;
  service.setSyncRuntime([&](auto, MailboxTarget target, auto done) {
    ++requests;
    observed = target;
    trusted = !revoke;
    EmailSyncOutcome result{QStringLiteral("complete"), QStringLiteral("private-diagnostic")};
    result.confirmedMessages = ids;
    done(result);
    return true;
  }, {});
  const auto change = [&](QStringList selection, QString action = QStringLiteral("read"),
                          quint64 generation = 7) {
    return call("SetMessageFlags", {profile.profileId, profile.bindingReceipt, generation,
                                     folder, selection, action});
  };
  const auto refused = [](const QVariantMap &reply, const QString &reason) {
    return reply.size() == 1 &&
           reply.value("error").toString() == QStringLiteral("org.hyprshelld.Email1.Error.") + reason;
  };
  QVERIFY(refused(change(ids), "NotAuthorized"));
  trusted = true;
  QVERIFY(refused(change({}), "InvalidRequest"));
  QVERIFY(refused(change({ids[0], ids[0]}), "InvalidRequest"));
  QVERIFY(refused(change({QStringLiteral("1:*")}), "InvalidRequest"));
  QStringList oversized;
  for (int i = 0; i < 51; ++i)
    oversized << id();
  QVERIFY(refused(change(oversized), "InvalidRequest"));
  QVERIFY(refused(change(ids, "delete"), "InvalidRequest"));
  QVERIFY(refused(change(ids, "star", 8), "ProfileUnavailable"));
  const auto receipt = profile.bindingReceipt;
  profile.bindingReceipt = id();
  QVERIFY(refused(change(ids), "ProfileUnavailable"));
  profile.bindingReceipt = receipt;
  QCOMPARE(requests, 0);

  const auto response = change(ids);
  QCOMPARE(response.size(), 2);
  QCOMPARE(response.value("state").toString(), "complete");
  QCOMPARE(response.value("confirmed").toStringList(), ids);
  QCOMPARE(observed.id, folder);
  QVERIFY(observed.flags);
  QCOMPARE(observed.flags->ids, ids);
  QVERIFY(observed.flags->change.seen && observed.flags->change.value);
  revoke = true;
  QVERIFY(refused(change(ids, "unstar"), "ProfileUnavailable"));
  QCOMPARE(requests, 2);
  trusted = true;
  QVERIFY(storage.prepareProfilePause(profile.profileId, profile.bindingReceipt,
                                      profile.bindingGeneration + 1).safeToStop);
  QVERIFY(refused(change(ids), "ProfileUnavailable"));
  QCOMPARE(requests, 2);
}

void EmaildMailboxServiceTest::flagChangesPreserveFolderScopeAndCounts_data() {
  QTest::addColumn<bool>("native");
  QTest::newRow("shared-provider-id") << true;
  QTest::newRow("same-imap-uid") << false;
}

void EmaildMailboxServiceTest::flagChangesPreserveFolderScopeAndCounts() {
  QFETCH(bool, native);
  QTemporaryDir temporary;
  const auto path = temporary.filePath("emaild");
  auto profile = binding(QStringLiteral("Personal"));
  if (native)
    profile.adapterKind = QStringLiteral("gmail-api");
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, profile.bindingGeneration};
  const auto primary = inbox(id(), 1, 1);
  auto second = inbox(id(), 1, 1);
  second.serverIdentity = QStringLiteral("Projects");
  second.specialUse = QStringLiteral("none");
  auto first = envelope(id(), 1, 1000);
  if (native)
    first.nativeId = QStringLiteral("provider123");
  auto other = first;
  other.messageId = id();
  const auto verify = [&](EmailStorage &storage, bool seen, bool starred) {
    const auto folders = storage.queryImapFolders(scope.profileId, scope.bindingReceipt, scope.generation);
    QVERIFY(folders.ok());
    QCOMPARE(folders.folders.size(), 2);
    for (const auto &snapshot : folders.folders) {
      const auto &folder = snapshot.folder;
      const bool affected = native || folder.folderId == primary.folderId;
      const auto rows = storage.queryImapMessages(scope.profileId, scope.bindingReceipt,
                                                  scope.generation, folder.folderId, 2);
      QVERIFY(rows.ok());
      QCOMPARE(rows.messages.size(), 1);
      const auto &row = rows.messages.first();
      QCOMPARE(row.keywords, first.keywords);
      QCOMPARE(row.modSequence, first.modSequence);
      QCOMPARE(bool(row.systemFlags & imapMessageFlagSeen), affected && seen);
      QCOMPARE(bool(row.systemFlags & imapMessageFlagFlagged), !affected || starred);
      QVERIFY(folder.unreadMessages);
      QCOMPARE(*folder.unreadMessages, affected && seen ? 0ULL : 1ULL);
    }
  };
  {
    bool fail = true;
    EmailStorage storage(path, [&](QStringView point) { return fail && point == u"flags-before-commit"; });
    QVERIFY(storage.open().ok());
    QVERIFY(storage.reconcileProfile(profile).ok());
    for (const auto &box : {primary, second}) {
      ImapEnvelopeBatch batch{
          .folderId = box.folderId, .uidValidity = 41, .uidNext = 2,
          .highestModSequence = 100, .cursor = QStringLiteral("2"),
          .messages = {box.folderId == primary.folderId ? first : other},
          .firstUid = 1, .endUid = 2};
      QVERIFY(storage.applyImapSync(scope.profileId, scope.bindingReceipt, scope.generation,
                                    {primary, second}, batch).ok());
    }
    QVERIFY(!storage.messageSources(scope, primary.folderId, {first.messageId, other.messageId}).ok());
    const auto source = storage.messageSources(scope, primary.folderId, {first.messageId});
    QVERIFY(source.ok());
    QCOMPARE(source.messages.size(), 1);
    QVERIFY(!storage.applyMessageFlags(scope, source.messages, {true, true}).ok());
    verify(storage, false, true);
    fail = false;
    auto stale = source.messages;
    ++stale.first().uidValidity;
    QVERIFY(!storage.applyMessageFlags(scope, stale, {true, true}).ok());
    verify(storage, false, true);
    for (int repeat = 0; repeat < 2; ++repeat)
      QVERIFY(storage.applyMessageFlags(scope, source.messages, {true, true}).ok());
    verify(storage, true, true);
    QVERIFY(storage.applyMessageFlags(scope, source.messages, {false, false}).ok());
    verify(storage, true, false);
    for (int repeat = 0; repeat < 2; ++repeat)
      QVERIFY(storage.applyMessageFlags(scope, source.messages, {true, false}).ok());
  }
  EmailStorage reopened(path);
  QVERIFY(reopened.open().ok());
  verify(reopened, false, false);
}

void EmaildMailboxServiceTest::readsArePrivateScopedAndCached() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath("emaild"));
  QVERIFY(storage.open().ok());
  auto profile = binding(QStringLiteral("Work"));
  profile.adapterKind = QStringLiteral("gmail-api");
  const auto folder = id();
  auto header = envelope(id(), 1, 2000);
  header.nativeId = QStringLiteral("private-native-identifier");
  const ReplyHeaders addresses{
      .to = header.recipients, .cc = {QStringLiteral("Colleague <copy@example.test>")},
      .replyTo = {QStringLiteral("author@example.test")},
      .references = {QStringLiteral("<root@example.test>")}};
  header.replyHeaders = addresses;
  const auto legacy = envelope(id(), 2, 1000);
  seed(storage, profile, folder, {header, legacy});
  EmailEngineService service(storage, nullptr, [&](const QString &owner) {
    return owner == app.baseService();
  });
  QVERIFY(engine.registerObject(emailObjectPath, &service, QDBusConnection::ExportAllSlots));
  const auto read = [&](const QString &message, quint64 generation = 7) {
    return call("ReadMessage", {profile.profileId, profile.bindingReceipt,
                                generation, folder, message});
  };
  int requests = 0;
  const auto links = QStringLiteral("[{\"label\":\"Details\",\"url\":\"https://example.test/private-link\"}]");
  const auto text = QStringLiteral("Private body <img src='https://example.test/image'>");
  QSignalSpy changed(&service, &EmailEngineService::MailboxChanged);
  service.setSyncRuntime([&](auto, MailboxTarget target, auto done) {
    ++requests;
    if (!target.read || target.read->nativeId != header.nativeId ||
        target.read->messageId != header.messageId || target.id != folder)
      return false;
    EmailSyncOutcome result{QStringLiteral("loaded"), {}, text, QStringLiteral("<p>Private markup</p>")};
    result.linksJson = links;
    done(result);
    return true;
  }, {});
  QVERIFY(read(header.messageId, 8).contains("error"));
  QVERIFY(call("ReadMessage", {profile.profileId, id(), 7ULL, folder, header.messageId})
              .contains("error"));
  QVERIFY(read(id()).contains("error"));
  QCOMPARE(read(legacy.messageId).value("state").toString(), QStringLiteral("needs-sync"));
  QCOMPARE(requests, 0);
  const auto loaded = read(header.messageId);
  QCOMPARE(loaded.value("state").toString(), QStringLiteral("loaded"));
  QCOMPARE(loaded.value("plainText").toString(), text);
  QCOMPARE(loaded.value("htmlText").toString(), QStringLiteral("<p>Private markup</p>"));
  QCOMPARE(loaded.value("linksJson").toString(), links);
  QCOMPARE(loaded.size(), 9);
  const auto details = qdbus_cast<QVariantMap>(loaded.value("replyHeaders"));
  QCOMPARE(details.size(), 9);
  QCOMPARE(details.value("sender").toString(), header.sender);
  QCOMPARE(details.value("to").toStringList(), addresses.to);
  QCOMPARE(details.value("cc").toStringList(), addresses.cc);
  QCOMPARE(details.value("replyTo").toStringList(), addresses.replyTo);
  QCOMPARE(details.value("references").toStringList(), addresses.references);
  QCOMPARE(details.value("messageId").toString(), header.rfcMessageId);
  QCOMPARE(details.value("receivedAtUtcMs").toLongLong(), header.internalDateUtcMs);
  QCOMPARE(details.value("subject").toString(), header.subject);
  QCOMPARE(details.value("sent"), QVariant(false));
  QCOMPARE(requests, 1);
  storage.close();
  QVERIFY(storage.open().ok());
  service.setSyncRuntime({}, {});
  const auto offline = read(header.messageId);
  QCOMPARE(offline.value("state").toString(), QStringLiteral("cached"));
  QCOMPARE(offline.value("plainText").toString(), text);
  QCOMPARE(offline.value("htmlText"), loaded.value("htmlText"));
  QCOMPARE(offline.value("linksJson").toString(), links);
  QCOMPARE(qdbus_cast<QVariantMap>(offline.value("replyHeaders")), details);
  QCOMPARE(changed.size(), 0);
  const auto list = call("GetMailboxPage", {profile.profileId, folder, 0LL, QString{}, 10u});
  QVERIFY(list.value("messages").toList().first().toMap().value("unread").toBool());
  const auto projection = QJsonDocument::fromVariant(list).toJson();
  QVERIFY(!projection.contains("Private body"));
  QVERIFY(!projection.contains("Private markup"));
  QVERIFY(!projection.contains(header.nativeId.toUtf8()));
  const auto snapshot = QJsonDocument::fromVariant(service.GetSnapshot()).toJson();
  for (const auto &token : {QByteArray("Private body"), QByteArray("private-link"), QByteArray("replyHeaders"),
                            header.rfcMessageId.toUtf8(), addresses.replyTo.first().toUtf8(),
                            addresses.references.first().toUtf8()}) {
    QVERIFY(!projection.contains(token));
    QVERIFY(!snapshot.contains(token));
  }
}

void EmaildMailboxServiceTest::recipientHistoryIsPrivateAndScoped() {
  using namespace Qt::StringLiterals;
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath("emaild"));
  QVERIFY(storage.open().ok());
  auto account = binding(u"Studio"_s);
  account.adapterKind = u"gmail-api"_s;
  QVERIFY(storage.reconcileProfile(account).ok());
  const ProfileScope scope{account.profileId, account.bindingReceipt, account.bindingGeneration};
  const auto sender = HyprShelld::EmailIdentity::make(u"gmail", u"studio@example.test");
  QVERIFY(sender && storage.replaceIdentities(scope, {*sender}, true).ok());
  const LocalDraft message{.draftId = id(), .to = u"Avery <avery@example.test>"_s,
      .cc = u"blair@example.test"_s, .bcc = u"blind@example.test"_s,
      .identityId = sender->id, .identitySpecified = true};
  QVERIFY(storage.saveDraft(scope, message).ok());
  const auto entry = storage.queueDraft(scope, {message.draftId, 1}).entry.outboxId;
  const auto attempt = storage.beginSubmission(scope, entry, true);
  QVERIFY(attempt.ok());
  QVERIFY(storage.checkpointSubmission(scope, entry, attempt.attemptId).ok());
  QVERIFY(storage.finishSubmission(scope, entry, attempt.attemptId,
                                    SubmissionOutcome::Accepted, false, u"1abc").ok());
  QVERIFY(storage.completeSubmission(scope, entry, attempt.attemptId).ok());

  bool trusted = true;
  EmailEngineService service(storage, nullptr, [&](const QString &owner) {
    return trusted && owner == app.baseService();
  });
  QVERIFY(engine.registerObject(emailObjectPath, &service,
      QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals));
  const QVariantList args{scope.profileId, scope.bindingReceipt, scope.generation};
  auto stale = args;
  stale[1] = id();
  QVERIFY(call("GetRecipientHistory", stale).contains("error"));
  QVERIFY(call("UpdateRecipientHistory", stale + QVariantList{"clear", QString{}}).contains("error"));
  QVERIFY(call("UpdateRecipientHistory", args + QVariantList{"add", message.bcc}).contains("error"));
  trusted = false;
  QVERIFY(call("GetRecipientHistory", args).contains("error"));
  QVERIFY(call("UpdateRecipientHistory", args + QVariantList{"clear", QString{}}).contains("error"));
  trusted = true;
  const auto snapshot = QJsonDocument::fromVariant(service.GetSnapshot()).toJson();
  for (const auto &address : {"avery@example.test", "blair@example.test", "blind@example.test"})
    QVERIFY(!snapshot.contains(address));

  HyprShelld::EmailClient client(app, nullptr, [&](const auto &, const auto &owner) {
    return owner == engine.baseService();
  });
  client.start();
  QTRY_VERIFY(client.ready() && !client.busy());
  QVERIFY(client.recipientHistory().isEmpty());
  const auto token = client.profiles().first().toMap().value("draftScope").toString();
  QVERIFY(!token.isEmpty());
  const auto change = [&](const QString &action, const QString &address = {}) {
    client.requestRecipientHistory(token, action, address);
    QTRY_VERIFY(!client.recipientHistory().value("busy").toBool());
    QCOMPARE(client.recipientHistory().value("scope").toString(), token);
    QCOMPARE(client.recipientHistory().value("error").toString(), QString{});
  };
  const auto rows = [&] { return client.recipientHistory().value("recipients").toStringList(); };
  change("load");
  QCOMPARE(rows(), (QStringList{message.to, message.cc}));
  QVERIFY(!QJsonDocument::fromVariant(client.profiles()).toJson().contains("avery@example.test"));
  change("forget", "AVERY@example.test");
  QCOMPARE(rows(), QStringList{message.cc});
  change("disable");
  QVERIFY(rows().isEmpty() && !client.recipientHistory().value("enabled").toBool());
  change("enable");
  QCOMPARE(rows(), QStringList{message.cc});
  change("clear");
  QVERIFY(rows().isEmpty());
  service.setAuthorityAvailable(false);
  QTRY_VERIFY(client.recipientHistory().isEmpty());
  QVERIFY(call("GetRecipientHistory", args).contains("error"));
}

void EmaildMailboxServiceTest::sendingIdentitiesStayPrivateAndAccountBound() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath("emaild"));
  QVERIFY(storage.open().ok());
  auto account = binding(QStringLiteral("Personal"));
  account.adapterKind = QStringLiteral("fastmail-jmap-mail");
  QVERIFY(storage.reconcileProfile(account).ok());
  const ProfileScope scope{account.profileId, account.bindingReceipt, account.bindingGeneration};
  const auto sender = HyprShelld::EmailIdentity::make(u"work", u"private-alias@example.test", u"Private alias");
  QVERIFY(sender && storage.replaceIdentities(scope, {*sender}, true).ok());
  EmailEngineService service(storage, nullptr, [&](const QString &owner) {
    return owner == app.baseService();
  });
  QVERIFY(engine.registerObject(emailObjectPath, &service, QDBusConnection::ExportAllSlots));
  const QVariantList args{scope.profileId, scope.bindingReceipt, scope.generation};
  auto stale = args;
  stale[1] = id();
  QVERIFY(call("GetIdentities", stale).contains("error"));
  QVERIFY(call("SetDefaultIdentity", stale + QVariantList{sender->id}).contains("error"));
  QVERIFY(call("SetDefaultIdentity", args + QVariantList{id()}).contains("error"));
  const auto directory = call("GetIdentities", args);
  const auto entries = qdbus_cast<QVariantList>(directory.value("identities"));
  QCOMPARE(entries.size(), 1);
  QCOMPARE(qdbus_cast<QVariantMap>(entries.first()).value("address").toString(), sender->address);
  const auto chosen = call("SetDefaultIdentity", args + QVariantList{sender->id});
  QCOMPARE(chosen.value("defaultId").toString(), sender->id);
  const auto signatureText = QStringLiteral("Private sign-off\n☕ Work");
  QVariantMap signature{{"text", signatureText}, {"newMessages", true},
                        {"replies", false}, {"placement", QStringLiteral("afterQuote")}};
  QVERIFY(call("SetSignature", stale + QVariantList{sender->id, signature}).contains("error"));
  QVERIFY(call("SetSignature", args + QVariantList{id(), signature}).contains("error"));
  auto invalid = signature;
  invalid["newMessages"] = 1;
  QVERIFY(call("SetSignature", args + QVariantList{sender->id, invalid}).contains("error"));
  const auto saved = call("SetSignature", args + QVariantList{sender->id, signature});
  QCOMPARE(saved.value("defaultId"), sender->id);
  const auto signatures = qdbus_cast<QVariantList>(saved.value("identities"));
  QCOMPARE(signatures.size(), 1);
  const auto row = qdbus_cast<QVariantMap>(signatures.first());
  QCOMPARE(qdbus_cast<QVariantMap>(row.value("signature")), signature);
  const auto draft = args + QVariantList{id()};
  QVariantMap fields{{"to", QString{}}, {"cc", QString{}}, {"bcc", QString{}},
                     {"subject", QStringLiteral("Meeting")}, {"plainBody", QStringLiteral("Original")},
                     {"interrupted", true}, {"identityId", id()}};
  QVERIFY(call("SaveDraft", draft + QVariantList{0ULL, fields}).contains("error"));
  fields["identityId"] = sender->id;
  fields["identityAddress"] = QStringLiteral("forged@example.test");
  QVERIFY(call("SaveDraft", draft + QVariantList{0ULL, fields}).contains("error"));
  fields.remove("identityAddress");
  fields["signatureRange"] = QStringLiteral("not a map");
  QVERIFY(call("SaveDraft", draft + QVariantList{0ULL, fields}).contains("error"));
  fields["signatureRange"] = QVariantMap{{"start", 0}, {"length", 7}, {"quote", -1}};
  QVERIFY(call("SaveDraft", draft + QVariantList{0ULL, fields}).contains("error"));
  fields.remove("signatureRange");
  fields["to"] = QStringLiteral("recipient@example.test");
  for (const auto &bad : QVariantList{true, QString{}, QStringLiteral("[[0,100,1]]")}) {
    fields["formatting"] = bad;
    QVERIFY(call("SaveDraft", draft + QVariantList{0ULL, fields}).contains("error"));
  }
  fields["formatting"] = QStringLiteral("[[0,8,1]]");
  QCOMPARE(call("SaveDraft", draft + QVariantList{0ULL, fields}).value("revision").toULongLong(), 1ULL);
  QCOMPARE(call("GetDraft", draft).value("formatting"), fields.value("formatting"));
  QCOMPARE(call("ReviewDraft", draft + QVariantList{1ULL}).value("formatting"), fields.value("formatting"));
  const auto snapshot = QJsonDocument::fromVariant(service.GetSnapshot()).toJson();
  const auto summaries = qdbus_cast<QVariantList>(
      call("ListDrafts", args + QVariantList{0u}).value("items"));
  QCOMPARE(summaries.size(), 1);
  const auto summary = qdbus_cast<QVariantMap>(summaries.first());
  for (const auto &token : {sender->address, sender->name, sender->id, QStringLiteral("Private sign-off"),
                            QStringLiteral("signatureRange"), QStringLiteral("formatting")}) {
    QVERIFY(!snapshot.contains(token.toUtf8()));
    QVERIFY(!QJsonDocument::fromVariant(summary).toJson().contains(token.toUtf8()));
  }
  signature["text"] = QString{};
  const auto cleared = call("SetSignature", args + QVariantList{sender->id, signature});
  const auto refreshed = qdbus_cast<QVariantList>(cleared.value("identities"));
  QCOMPARE(refreshed.size(), 1);
  QVERIFY(!qdbus_cast<QVariantMap>(refreshed.first()).contains("signature"));
  QVERIFY(storage.replaceIdentities(scope, {}, true).ok());
  QVERIFY(call("GetIdentities", args).value("defaultId").toString().isEmpty());
  fields["plainBody"] = QStringLiteral("After withdrawal");
  fields.remove("formatting");
  QCOMPARE(call("SaveDraft", draft + QVariantList{1ULL, fields}).value("revision").toULongLong(), 2ULL);
  const auto reopened = call("GetDraft", draft);
  QVERIFY(!reopened.contains("formatting"));
  QCOMPARE(reopened.value("identityAddress").toString(), sender->address);
  QCOMPARE(reopened.value("identityId").toString(), sender->id);
  QCOMPARE(reopened.value("plainBody"), fields.value("plainBody"));
}

void EmaildMailboxServiceTest::replyDraftThreadSurvivesEditing() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath("emaild"));
  QVERIFY(storage.open().ok());
  const auto profile = binding(QStringLiteral("Personal"));
  QVERIFY(storage.reconcileProfile(profile).ok());
  EmailEngineService service(storage, nullptr, [&](const QString &owner) {
    return owner == app.baseService();
  });
  QVERIFY(engine.registerObject(emailObjectPath, &service, QDBusConnection::ExportAllSlots));
  const QVariantList scope{profile.profileId, profile.bindingReceipt, profile.bindingGeneration};
  const auto draft = scope + QVariantList{id()};
  const auto parent = QStringLiteral("<parent@example.test>");
  const auto refs = QStringLiteral("<root@example.test> <parent@example.test>");
  QVariantMap fields{{"to", QStringLiteral("author@example.test")}, {"cc", QString{}},
                     {"bcc", QString{}}, {"subject", QStringLiteral("Re: Meeting")},
                     {"plainBody", QStringLiteral("\n\n> Original")}, {"interrupted", true},
                     {"inReplyTo", parent}, {"references", refs}};
  const auto save = [&](quint64 revision, const QVariantMap &values) {
    return call("SaveDraft", draft + QVariantList{revision, values});
  };
  auto invalid = fields;
  invalid.remove("references");
  QVERIFY(save(0, invalid).contains("error"));
  invalid.insert("references", refs + QStringLiteral("\r\nBcc: hidden@example.test"));
  QVERIFY(save(0, invalid).contains("error"));
  QCOMPARE(save(0, fields).value("revision").toULongLong(), 1ULL);
  const auto page = call("ListDrafts", scope + QVariantList{0u});
  const auto items = qdbus_cast<QVariantList>(page.value("items"));
  QCOMPARE(items.size(), 1);
  const auto summary = qdbus_cast<QVariantMap>(items.first());
  QVERIFY(!summary.contains("inReplyTo") && !summary.contains("references"));
  storage.close();
  QVERIFY(storage.open().ok());
  const auto recovered = call("GetDraft", draft);
  for (auto it = fields.cbegin(); it != fields.cend(); ++it)
    QCOMPARE(recovered.value(it.key()), it.value());

  // A malformed or different conversation cannot overwrite the saved one.
  invalid.insert("references", parent);
  QVERIFY(save(1, invalid).contains("error"));
  fields.remove("inReplyTo");
  fields.remove("references");
  fields.insert("plainBody", QStringLiteral("Yes\n\n> Original"));
  QCOMPARE(save(1, fields).value("revision").toULongLong(), 2ULL);
  const auto edited = call("GetDraft", draft);
  QCOMPARE(edited.value("plainBody"), fields.value("plainBody"));
  QCOMPARE(edited.value("inReplyTo").toString(), parent);
  QCOMPARE(edited.value("references").toString(), refs);
}

void EmaildMailboxServiceTest::checkingOlderCopiesPreservesTheBody() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath("emaild"));
  QVERIFY(storage.open().ok());
  const auto profile = binding(QStringLiteral("Work"));
  const auto folder = id(), key = id();
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 7};
  seed(storage, profile, folder, {envelope(key, 1, 1000)});
  const auto local = storage.readMessage(scope, folder, key);
  QVERIFY(storage.cacheMessageText(scope, local.source, u"Saved", u"<p>Saved</p>").ok());
  const auto path = storage.rootPath() + QStringLiteral("/profiles/") + profile.profileId +
                    QStringLiteral("/mail.sqlite");
  storage.close();
  sqlite3 *db = nullptr;
  QCOMPARE(sqlite3_open_v2(path.toUtf8().constData(), &db, SQLITE_OPEN_READWRITE, nullptr), SQLITE_OK);
  const auto status = sqlite3_exec(db, "ALTER TABLE message_text DROP COLUMN attachment_info;"
                                     "PRAGMA user_version=9;", nullptr, nullptr, nullptr);
  sqlite3_close(db);
  QCOMPARE(status, SQLITE_OK);
  QVERIFY(storage.open().ok());

  EmailEngineService service(storage, nullptr, [&](const QString &owner) {
    return owner == app.baseService();
  });
  QVERIFY(engine.registerObject(emailObjectPath, &service, QDBusConnection::ExportAllSlots));
  int requests = 0;
  const auto part = receivedPart(u"key", u"file.pdf", u"application/pdf", 3);
  service.setSyncRuntime([&](auto, auto, auto done) {
    ++requests;
    done({QStringLiteral("too-large"), {}, {}, {}, {part}});
    return true;
  }, {});
  const QVariantList args{profile.profileId, profile.bindingReceipt, 7ULL, folder, key};
  QVERIFY(call("ReadMessage", args).value("checkAttachments").toBool());
  QCOMPARE(requests, 0);
  QVERIFY(call("CheckAttachments", args).contains("attachments"));
  const auto saved = call("ReadMessage", args);
  QCOMPARE(saved.value("plainText").toString(), "Saved");
  QCOMPARE(saved.value("htmlText").toString(), "<p>Saved</p>");
  QVERIFY(saved.contains("attachments") && !saved.contains("checkAttachments"));
  QCOMPARE(requests, 1);
}

void EmaildMailboxServiceTest::downloadsRequireAnActiveListedAttachment() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath("emaild"));
  QVERIFY(storage.open().ok());
  const auto profile = binding(QStringLiteral("Personal"));
  const auto folder = id(), key = id();
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 7};
  seed(storage, profile, folder, {envelope(key, 1, 1000)});
  EmailEngineService service(storage, nullptr, [&](const QString &owner) {
    return owner == app.baseService();
  });
  QVERIFY(engine.registerObject(emailObjectPath, &service, QDBusConnection::ExportAllSlots));
  const auto part = receivedPart(u"provider-id", u"private.txt", u"text/plain", 3);
  const auto blocked = receivedPart(u"bad", u"large.txt", u"text/plain", 12000000);
  const QVariantList source{profile.profileId, profile.bindingReceipt, 7ULL, folder, key};
  const auto args = [&](const QString &request, const QString &attachment) {
    return QVariantList{request} + source + QVariantList{attachment};
  };
  const auto local = storage.readMessage(scope, folder, key);
  QVERIFY(local.ok());
  QVERIFY(call("DownloadAttachment", args(id(), part.id)).contains("error"));
  QVERIFY(storage.cacheMessageText(scope, local.source, {}, {}, {part, blocked}, false, u"no-plain-text").ok());
  const auto cached = call("ReadMessage", source);
  QCOMPARE(cached.value("state").toString(), "no-plain-text");
  QCOMPARE(qdbus_cast<QVariantList>(cached.value("attachments")).size(), 2);
  QVERIFY(call("DownloadAttachment", args(id(), blocked.id)).contains("error"));
  QVERIFY(call("DownloadAttachment", args(id(), id())).contains("error"));
  const auto list = call("GetMailboxPage", {profile.profileId, folder, 0LL, QString{}, 10u});
  QVERIFY(!QJsonDocument::fromVariant(list).toJson().contains("private.txt"));

  int cancellations = 0;
  QList<EmailEngineService::SyncCompletion> pending;
  service.setSyncRuntime([&](auto, MailboxTarget target, auto done) {
    if (target.attachmentId != part.id || !target.progress || target.read != local.source)
      return false;
    target.progress(30);
    pending.append(std::move(done));
    return true;
  }, [&](auto) { ++cancellations; });
  const auto start = [&](const QString &requestId) {
    auto request = QDBusMessage::createMethodCall(emailBusName, emailObjectPath,
                                                  emailBusName, "DownloadAttachment");
    request.setArguments(args(requestId, part.id));
    return app.asyncCall(request, 5000);
  };
  const auto cancel = [&](const QString &request) {
    return call("CancelAttachment", {request}).value("accepted").toBool();
  };
  const auto finish = [&](QDBusPendingCallWatcher &watcher, const QString &state) {
    pending.takeFirst()({QStringLiteral("ready"), {}, {}, {}, {part}, false, QByteArray("abc")});
    QTRY_VERIFY(watcher.isFinished());
    const auto reply = qdbus_cast<QVariantMap>(watcher.reply().arguments().value(0));
    QCOMPARE(reply.value("state").toString(), state);
    if (state == u"ready")
      QCOMPARE(reply.value("data").toByteArray(), QByteArray("abc"));
    else
      QVERIFY(!reply.contains("data"));
  };
  QVERIFY(app.connect(emailBusName, emailObjectPath, emailBusName, "AttachmentProgress",
                      this, SLOT(deliveredProgress(QString,int))));
  auto observer = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "mailbox-observer");
  QVERIFY(observer.connect(emailBusName, emailObjectPath, emailBusName, "AttachmentProgress",
                           this, SLOT(unrelatedProgress(QString,int))));
  const auto active = id(), queued = id();
  QDBusPendingCallWatcher a(start(active));
  QTRY_COMPARE(pending.size(), 1);
  QTRY_COMPARE(delivered, (QVariantList{active, 30}));
  QVERIFY(!cancel(id()));
  QVERIFY(cancel(active));
  QCOMPARE(cancellations, 1);
  QDBusPendingCallWatcher b(start(queued));
  QVERIFY(cancel(queued));
  QTRY_VERIFY(b.isFinished());
  QVERIFY(!qdbus_cast<QVariantMap>(b.reply().arguments().value(0)).contains("data"));
  finish(a, QStringLiteral("cancelled"));
  QDBusPendingCallWatcher retry(start(id()));
  QTRY_COMPARE(pending.size(), 1);
  finish(retry, QStringLiteral("ready"));
  QDBusPendingCallWatcher stale(start(id()));
  QTRY_COMPARE(pending.size(), 1);
  QVERIFY(storage.cacheMessageText(scope, local.source, u"new inventory").ok());
  finish(stale, QStringLiteral("failed"));
  QVERIFY(storage.cacheMessageText(scope, local.source, u"body", {}, {part}).ok());
  QDBusPendingCallWatcher lost(start(id()));
  QTRY_COMPARE(pending.size(), 1);
  service.setAuthorityAvailable(false);
  finish(lost, QStringLiteral("cancelled"));
  QCOMPARE(unrelated, 0);
  QDBusConnection::disconnectFromBus("mailbox-observer");
}

void EmaildMailboxServiceTest::lateReadCannotOutliveSelectionOrAuthority() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath("emaild"));
  QVERIFY(storage.open().ok());
  const auto profile = binding(QStringLiteral("Personal"));
  const auto folder = id(), first = id(), second = id();
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 7};
  auto initial = envelope(first, 1, 1000);
  auto next = envelope(second, 2, 2000);
  initial.replyHeaders = next.replyHeaders = ReplyHeaders{.to = initial.recipients};
  seed(storage, profile, folder, {initial, next});
  EmailEngineService service(storage, nullptr, [&](const QString &owner) {
    return owner == app.baseService();
  });
  QVERIFY(engine.registerObject(emailObjectPath, &service, QDBusConnection::ExportAllSlots));
  QList<EmailEngineService::SyncCompletion> pending;
  int cancelled = 0;
  service.setSyncRuntime([&](auto, auto, auto done) {
    pending.append(std::move(done));
    return true;
  }, [&](auto) { ++cancelled; });
  const auto start = [&](const QString &messageId) {
    auto request = QDBusMessage::createMethodCall(emailBusName, emailObjectPath,
                                                  emailBusName, "ReadMessage");
    request.setArguments({profile.profileId, profile.bindingReceipt, 7ULL, folder, messageId});
    return app.asyncCall(request, 5000);
  };
  QDBusPendingCallWatcher a(start(first));
  QTRY_COMPARE(pending.size(), 1);
  QDBusPendingCallWatcher b(start(second));
  QTRY_COMPARE(cancelled, 1);
  pending.takeFirst()({QStringLiteral("loaded"), {}, QStringLiteral("late first")});
  QTRY_VERIFY(a.isFinished());
  QTRY_COMPARE(pending.size(), 1);
  service.setAuthorityAvailable(false);
  service.setAuthorityAvailable(true);
  pending.takeFirst()({QStringLiteral("loaded"), {}, QStringLiteral("late second")});
  QTRY_VERIFY(b.isFinished());
  for (auto *reply : {&a, &b}) {
    const auto body = qdbus_cast<QVariantMap>(reply->reply().arguments().value(0));
    QCOMPARE(body.value("state").toString(), QStringLiteral("cancelled"));
    QVERIFY(body.value("plainText").toString().isEmpty());
    QVERIFY(!body.contains("replyHeaders"));
  }
  for (const auto &key : {first, second}) {
    const auto local = storage.readMessage(scope, folder, key);
    QVERIFY(local.ok() && !local.cachedText);
  }
}

void EmaildMailboxServiceTest::yieldToForegroundChange() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath("mail"));
  QVERIFY(storage.open().ok());
  const auto profile = binding(QStringLiteral("fixture"));
  const auto folder = id(), row = id();
  seed(storage, profile, folder, {envelope(row, 1, 1000)});
  EmailEngineService service(storage, nullptr, [&](const QString &owner) {
    return owner == app.baseService();
  });
  QVERIFY(engine.registerObject(emailObjectPath, &service, QDBusConnection::ExportAllSlots));
  EmailEngineService::SyncCompletion refresh;
  std::shared_ptr<CheckControl> check;
  int changes = 0;
  service.setSyncRuntime([&](auto, MailboxTarget target, auto done) {
    if (target.flags) {
      ++changes;
      EmailSyncOutcome result{QStringLiteral("complete"), {}};
      result.confirmedMessages = target.flags->ids;
      done(result);
    } else {
      check = target.check;
      refresh = std::move(done);
    }
    return true;
  }, {});
  QCOMPARE(requestSync(profile).value("state").toString(), u"queued");
  QVERIFY(check && check->interactive);
  check->interactive();
  QTRY_VERIFY(check->ready);
  auto request = QDBusMessage::createMethodCall(emailBusName, emailObjectPath,
                                                emailBusName, "SetMessageFlags");
  request.setArguments({profile.profileId, profile.bindingReceipt, 7ULL, folder,
                        QStringList{row}, QStringLiteral("star")});
  QDBusPendingCallWatcher update(app.asyncCall(request, 5000));
  QTRY_VERIFY(check->yieldRequested);
  QCOMPARE(changes, 0);
  QVERIFY(!update.isFinished());
  refresh({QStringLiteral("cancelled"), QStringLiteral("more-mail")});
  QTRY_VERIFY(update.isFinished());
  QCOMPARE(changes, 1);
  QCOMPARE(qdbus_cast<QVariantMap>(update.reply().arguments().value(0)).value("state").toString(),
           u"complete");
}

void EmaildMailboxServiceTest::newestReadWaitsForInFlightRefresh() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath("emaild"));
  QVERIFY(storage.open().ok());
  const auto profile = binding(QStringLiteral("Work"));
  const auto folder = id(), first = id(), second = id();
  seed(storage, profile, folder, {envelope(first, 1, 1000), envelope(second, 2, 2000)});
  EmailEngineService service(storage, nullptr, [&](const QString &owner) {
    return owner == app.baseService();
  });
  QVERIFY(engine.registerObject(emailObjectPath, &service, QDBusConnection::ExportAllSlots));
  EmailEngineService::SyncCompletion refresh;
  QStringList requested;
  service.setSyncRuntime([&](auto, MailboxTarget target, auto done) {
    if (target.read) {
      requested.append(target.read->messageId);
      done({QStringLiteral("loaded"), {}, QStringLiteral("Only the second message")});
    } else {
      refresh = std::move(done);
    }
    return true;
  }, {});
  QCOMPARE(requestSync(profile).value("state").toString(), QStringLiteral("queued"));
  const auto read = [&](const QString &messageId) {
    auto request = QDBusMessage::createMethodCall(emailBusName, emailObjectPath,
                                                  emailBusName, "ReadMessage");
    request.setArguments({profile.profileId, profile.bindingReceipt, 7ULL, folder, messageId});
    return app.asyncCall(request, 5000);
  };
  QDBusPendingCallWatcher a(read(first)), b(read(second));
  QTRY_VERIFY(a.isFinished());
  QCOMPARE(qdbus_cast<QVariantMap>(a.reply().arguments().value(0)).value("state").toString(),
           QStringLiteral("cancelled"));
  QVERIFY(!b.isFinished() && requested.isEmpty());
  refresh({QStringLiteral("metadata-ready"), {}});
  QTRY_VERIFY(b.isFinished());
  QCOMPARE(requested, QStringList{second});
  const auto body = qdbus_cast<QVariantMap>(b.reply().arguments().value(0));
  QCOMPARE(body.value("state").toString(), QStringLiteral("loaded"));
  QCOMPARE(body.value("plainText").toString(), QStringLiteral("Only the second message"));
}

void EmaildMailboxServiceTest::synchronizationIsBoundedAndLifecycleCancellable() {
  QTemporaryDir temporary;
  QVERIFY(temporary.isValid());
  EmailStorage storage(temporary.filePath(QStringLiteral("emaild")));
  QVERIFY(storage.open().ok());
  const auto profile = binding(QStringLiteral("Personal"));
  QVERIFY(storage.reconcileProfile(profile).ok());
  EmailEngineService service(storage, nullptr, [&](const QString &owner) {
    return owner == app.baseService();
  });
  QVERIFY(engine.registerObject(emailObjectPath, &service,
      QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals));

  EmailEngineService::SyncCompletion completion;
  bool admittedWrongProfile = false;
  QVector<std::optional<QString>> cancellations;
  service.setSyncRuntime(
      [&](EmailProfileBinding admitted, MailboxTarget,
          EmailEngineService::SyncCompletion done) {
        admittedWrongProfile = admitted.profileId != profile.profileId;
        completion = std::move(done);
        return true;
      },
      [&](std::optional<QString> profileId) {
        cancellations.push_back(std::move(profileId));
      });
  QSignalSpy mailboxChanged(&service, &EmailEngineService::MailboxChanged);
  auto stale = profile;
  ++stale.bindingGeneration;
  QCOMPARE(requestSync(stale).value("error").toString(),
           QStringLiteral("org.hyprshelld.Email1.Error.ProfileUnavailable"));
  QVERIFY(!completion);
  const auto queued = requestSync(profile);
  QVERIFY(!admittedWrongProfile);
  QCOMPARE(queued.value(QStringLiteral("state")).toString(),
           QStringLiteral("queued"));
  QCOMPARE(requestSync(profile)
               .value(QStringLiteral("state"))
               .toString(),
           QStringLiteral("already-running"));
  QVERIFY(completion);
  completion({QStringLiteral("metadata-ready"), {}});
  QTRY_COMPARE(mailboxChanged.size(), 2);
  QCOMPARE(mailboxChanged.at(1).at(1).toString(),
           QStringLiteral("metadata-ready"));

  QCOMPARE(requestSync(profile).value("state").toString(), QStringLiteral("queued"));
  const auto pause = service.PrepareProfilePause(
      id(), profile.profileId, profile.bindingReceipt, 8);
  QCOMPARE(pause.value(QStringLiteral("state")).toString(),
           QStringLiteral("prepared"));
  QCOMPARE(cancellations.size(), 1);
  QVERIFY(cancellations.constFirst().has_value());
  QCOMPARE(*cancellations.constFirst(), profile.profileId);
}

void EmaildMailboxServiceTest::replacingAccountDuringRefreshDoesNotInheritOldWork() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath("emaild"));
  QVERIFY(storage.open().ok());
  auto profile = binding(QStringLiteral("Personal"));
  QVERIFY(storage.reconcileProfile(profile).ok());
  EmailEngineService service(storage, nullptr, [&](const QString &owner) {
    return owner == app.baseService();
  });
  QVERIFY(engine.registerObject(emailObjectPath, &service, QDBusConnection::ExportAllSlots));
  EmailEngineService::SyncCompletion finish;
  service.setSyncRuntime([&](auto, auto, auto done) {
    finish = std::move(done);
    return true;
  }, [](auto) {});
  QSignalSpy changed(&service, &EmailEngineService::SnapshotChanged);
  const auto mailbox = [&] {
    return call("GetMailbox", {profile.profileId, QString{}, 10u});
  };
  QCOMPARE(requestSync(profile).value("state").toString(), QStringLiteral("queued"));
  profile.bindingReceipt = id();
  ++profile.bindingGeneration;
  QVERIFY(storage.reconcileProfile(profile).ok());
  QCOMPARE(mailbox().value("state").toString(), QStringLiteral("not-synchronized"));
  QCOMPARE(requestSync(profile).value("error").toString(),
           QStringLiteral("org.hyprshelld.Email1.Error.ProfileUnavailable"));
  finish({QStringLiteral("degraded"), QStringLiteral("offline")});
  QTRY_COMPARE(changed.size(), 1);
  QCOMPARE(mailbox().value("state").toString(), QStringLiteral("not-synchronized"));
  QCOMPARE(requestSync(profile).value("state").toString(), QStringLiteral("queued"));
  finish({QStringLiteral("cancelled"), QStringLiteral("cancelled")});
  QTRY_COMPARE(changed.size(), 2);
  QCOMPARE(mailbox().value("state").toString(), QStringLiteral("not-synchronized"));
  QVERIFY(mailbox().value("errorCode").toString().isEmpty());
}

void EmaildMailboxServiceTest::coveredAutomaticCheckFinishes_data() {
  QTest::addColumn<bool>("manual");
  QTest::addColumn<bool>("refused");
  QTest::newRow("superseded") << true << false;
  QTest::newRow("offline") << false << false;
  QTest::newRow("failed-then-offline") << true << true;
}

void EmaildMailboxServiceTest::coveredAutomaticCheckFinishes() {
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

void EmaildMailboxServiceTest::interruptedCheckKeepsItsPlace() {
  QTemporaryDir temp;
  EmailStorage storage(temp.filePath("mail"));
  QVERIFY(storage.open().ok());
  const auto profile = binding(QStringLiteral("fixture"));
  QVERIFY(storage.reconcileProfile(profile).ok());
  EmailEngineService service(storage, nullptr, [&](const QString &owner) { return owner == app.baseService(); });
  QVERIFY(engine.registerObject(emailObjectPath, &service, QDBusConnection::ExportAllSlots));
  QSignalSpy changes(&service, &EmailEngineService::MailboxChanged);
  QList<MailboxTarget> jobs;
  EmailEngineService::SyncCompletion finish;
  service.setSyncRuntime([&](auto, MailboxTarget target, auto done) {
    jobs.append(target);
    finish = std::move(done);
    return true;
  }, {});
  const auto request = [&](bool older) {
    return call("RequestFolderSync", {id(), profile.profileId, profile.bindingReceipt, 7ULL,
                                      QStringLiteral("inbox"), older})["state"].toString();
  };
  QCOMPARE(request(false), u"queued");
  auto first = jobs.first().check;
  QVERIFY(first && first->interactive);
  first->interactive();
  QTRY_VERIFY(first->ready);
  changes.clear();
  QCOMPARE(request(false), u"already-running");
  QCOMPARE(changes.size(), 1);
  QCOMPARE(changes.last().last().toString(), u"catching-up");
  QCOMPARE(request(true), u"queued");
  QCOMPARE(request(true), u"already-running");
  changes.clear();
  EmailSyncOutcome resume;
  resume.nextTurn = CheckTurn::NewMail;
  finish(resume);
  QTRY_COMPARE(jobs.size(), 2);
  QVERIFY(jobs.last().older);
  QVERIFY(changes.isEmpty());
  finish({QStringLiteral("metadata-ready"), {}});
  QTRY_COMPARE(jobs.size(), 3);
  QCOMPARE(jobs.last().check, first);
  QCOMPARE(changes.size(), 1);
  QCOMPARE(changes.last().last().toString(), u"catching-up");
  QCOMPARE(request(true), u"queued");
  changes.clear();
  finish(resume);
  QTRY_COMPARE(jobs.size(), 4);
  QVERIFY(jobs.last().older);
  finish({QStringLiteral("degraded"), QStringLiteral("offline")});
  QTRY_COMPARE(jobs.size(), 5);
  QCOMPARE(changes.size(), 1);
  QCOMPARE(changes.last().at(1).toString(), u"degraded");
  QCOMPARE(request(false), u"already-running");
  QCOMPARE(changes.size(), 2);
  QCOMPARE(changes.takeLast()[2].toString(), u"offline");
  QSignalSpy snapshots(&service, &EmailEngineService::SnapshotChanged);
  finish({QStringLiteral("metadata-ready"), {}});
  QTRY_COMPARE(snapshots.size(), 1);
  QCOMPARE(changes.size(), 1);
  const auto result = call("GetMailbox", {profile.profileId, QString{}, 10u});
  QCOMPARE(result["state"].toString(), u"degraded");
  QCOMPARE(result["errorCode"].toString(), u"offline");
}

void EmaildMailboxServiceTest::mixedOperations_data() {
  QTest::addColumn<uint>("seedValue");
  for (uint i = 0; i < 16; ++i)
    QTest::addRow("run-%u", i) << (0xa561177u + i);
}

void EmaildMailboxServiceTest::mixedOperations() {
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

void EmaildMailboxServiceTest::overlappingResults_data() {
  QTest::addColumn<bool>("older");
  QTest::addColumn<QString>("problem");
  QTest::newRow("folder") << false << QStringLiteral("offline");
  QTest::newRow("older") << true << QStringLiteral("offline");
  QTest::newRow("incomplete") << false << QStringLiteral("more-mail");
}

void EmaildMailboxServiceTest::overlappingResults() {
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

void EmaildMailboxServiceTest::interruptedLifecycle_data() {
  QTest::addColumn<QString>("operation");
  for (const auto *name : {"cancel", "late-cancel", "disable", "wrong-pause", "wrong-retire",
                           "pause", "lost-authority", "late-authority", "refused"})
    QTest::newRow(name) << QString::fromLatin1(name);
}

void EmaildMailboxServiceTest::interruptedLifecycle() {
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

void EmaildMailboxServiceTest::sendAndCheckResults_data() {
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

void EmaildMailboxServiceTest::sendAndCheckResults() {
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

void EmaildMailboxServiceTest::scheduledSendBypassesWaitingCheck() {
  QTemporaryDir temp;
  qint64 now = 1'800'000'000'000LL;
  EmailStorage storage(temp.filePath("mail"), {}, [&] { return now; });
  QVERIFY(storage.open().ok());
  const auto profile = binding(QStringLiteral("scheduled"));
  const auto other = binding(QStringLiteral("other"));
  QVERIFY(storage.reconcileProfile(profile).ok());
  QVERIFY(storage.reconcileProfile(other).ok());
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 7};
  const auto identity = HyprShelld::EmailIdentity::make(u"smtp", u"test@example.test");
  QVERIFY(identity && storage.replaceIdentities(scope, {*identity}, true).ok());
  LocalDraft draft{.draftId = id(), .to = QStringLiteral("test@example.test"),
                   .identityId = identity->id, .identitySpecified = true};
  QVERIFY(storage.saveDraft(scope, draft).ok());
  const auto entry = storage.queueDraft(scope, {draft.draftId, 1}).entry.outboxId;
  QVERIFY(storage.scheduleOutbox(scope, entry, {}, now + 60000, "UTC").ok());
  EmailEngineService service(storage, nullptr, [&](const auto &owner) { return owner == app.baseService(); });
  QVERIFY(engine.registerObject(emailObjectPath, &service, QDBusConnection::ExportAllSlots));
  QStringList order;
  EmailEngineService::SyncCompletion finish;
  service.setSyncRuntime([&](auto current, MailboxTarget target, auto done) {
    order.append(target.submission ? target.submission->outboxId : current.profileId);
    finish = std::move(done);
    return true;
  }, {});
  service.setSyncConditions({.online = true, .meteringKnown = true});
  QCOMPARE(requestSync(profile).value("state").toString(), u"queued");
  QCOMPARE(requestSync(other).value("state").toString(), u"queued");
  EmailSyncOutcome resume;
  resume.nextTurn = CheckTurn::NewMail;
  finish(resume);
  QTRY_COMPARE(order.size(), 2);
  QCOMPARE(order.last(), other.profileId);
  now += 60000;
  emit service.SnapshotChanged(storage.snapshot().revision);
  QTRY_COMPARE(order.size(), 3);
  QCOMPARE(order.last(), entry);
}

void EmaildMailboxServiceTest::waitingChecksRespectWindowLifetime() {
  QTemporaryDir temp;
  EmailStorage storage(temp.filePath("mail"));
  QVERIFY(storage.open().ok());
  auto foreground = binding(QStringLiteral("foreground"));
  foreground.backgroundEnabled = false;
  const auto running = binding(QStringLiteral("running"));
  const auto background = binding(QStringLiteral("background"));
  EmailEngineService service(storage, nullptr, [&](const auto &owner) { return owner == app.baseService(); });
  QVERIFY(engine.registerObject(emailObjectPath, &service, QDBusConnection::ExportAllSlots));
  QStringList started;
  EmailEngineService::SyncCompletion finish;
  service.setSyncRuntime([&](auto profile, MailboxTarget, auto done) {
    started.append(profile.profileId);
    finish = std::move(done);
    return true;
  }, {});
  for (const auto &profile : {running, foreground, background}) {
    QVERIFY(storage.reconcileProfile(profile).ok());
    QCOMPARE(requestSync(profile).value("state").toString(), u"queued");
  }
  QCOMPARE(started.size(), 1);
  QVERIFY(app.unregisterService("org.hyprshelld.EmailApp1"));
  QTest::qWait(50);
  QVERIFY(app.registerService("org.hyprshelld.EmailApp1"));
  finish({QStringLiteral("metadata-ready"), {}});
  QTRY_COMPARE(started.size(), 2);
  QCOMPARE(started.last(), background.profileId);
  finish({QStringLiteral("metadata-ready"), {}});
  QTest::qWait(50);
  QCOMPARE(started.size(), 2);
}

void EmaildMailboxServiceTest::foregroundOnlySyncStopsWithApplication() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath("emaild"));
  QVERIFY(storage.open().ok());
  auto profile = binding(QStringLiteral("Personal"));
  profile.backgroundEnabled = false;
  QVERIFY(storage.reconcileProfile(profile).ok());
  auto background = binding(QStringLiteral("Work"));
  QVERIFY(storage.reconcileProfile(background).ok());
  EmailEngineService service(storage, nullptr, [&](const QString &owner) {
    return owner == app.baseService();
  });
  QVERIFY(engine.registerObject(emailObjectPath, &service, QDBusConnection::ExportAllSlots));
  QStringList stopped;
  service.setSyncRuntime([](auto, auto, auto) { return true; },
                         [&](auto id) { stopped.append(id.value_or(QString{})); });
  QCOMPARE(requestSync(profile).value("state").toString(), QStringLiteral("queued"));
  QCOMPARE(requestSync(background).value("state").toString(), QStringLiteral("queued"));
  QVERIFY(app.unregisterService("org.hyprshelld.EmailApp1"));
  QTRY_COMPARE(stopped, QStringList{profile.profileId});
  QVERIFY(app.registerService("org.hyprshelld.EmailApp1"));
}

void EmaildMailboxServiceTest::readWaitingForSendDoesNotBlockChecks_data() {
  QTest::addColumn<bool>("automatic");
  QTest::addColumn<bool>("older");
  QTest::newRow("manual") << false << false;
  QTest::newRow("older") << false << true;
  QTest::newRow("automatic-with-attachment") << true << false;
}

void EmaildMailboxServiceTest::readWaitingForSendDoesNotBlockChecks() {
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

QTEST_GUILESS_MAIN(EmaildMailboxServiceTest)
#include "emaild_mailbox_service_test.moc"
