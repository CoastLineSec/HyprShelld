#include "email/email_client.h"
#include "emaild/email_engine_service.h"
#include "notificationd/banner_protocol.h"

#include <QDBusConnectionInterface>
#include <QDBusPendingCallWatcher>
#include <QProcess>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

using namespace HyprShelld::Emaild;
using namespace Qt::StringLiterals;
namespace Protocol = HyprShelld::BannerProtocol;

namespace {
QString id() {
  return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

struct Inbox {
  EmailProfileBinding profile{.profileId = id(), .accountId = id(), .serviceConnectionId = id(),
                              .providerId = u"fixture"_s, .displayName = u"Mail"_s,
                              .adapterKind = u"imap-smtp"_s, .bindingReceipt = id(),
                              .bindingGeneration = 1, .activationState = u"active"_s,
                              .backgroundEnabled = true};
  ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  QString folder = id();
  QStringList arrivals;

  void seed(EmailStorage &storage, const QString &subject, const QString &preview,
            bool trashOnly = false) {
    QVERIFY(storage.reconcileProfile(profile).ok());
    QVERIFY(storage.setSyncSettings(scope, {5, false, false, true, preview}).ok());
    ImapFolderInventoryEntry inbox{.folderId = folder, .serverIdentity = u"INBOX"_s,
        .delimiter = u"/"_s, .selectable = true, .subscribed = true,
        .specialUse = u"inbox"_s, .uidValidity = 41, .uidNext = 10};
    auto archive = inbox;
    archive.folderId = id();
    archive.serverIdentity = trashOnly ? u"Trash"_s : u"Archive"_s;
    archive.specialUse = trashOnly ? u"trash"_s : u"archive"_s;
    QVERIFY(storage.replaceImapFolderInventory(scope.profileId, scope.bindingReceipt, 1,
                                               {inbox, archive}).ok());
    for (quint64 uid = 1; uid <= 3; ++uid) {
      ImapMessageEnvelope message{.messageId = id(), .uid = uid,
          .internalDateUtcMs = 1'700'000'000'000LL + qint64(uid), .rfcSize = 100,
          .rfcMessageId = u"<%1@example.test>"_s.arg(uid), .sender = u"Sender"_s,
          .recipients = {u"reader@example.test"_s}, .subject = subject};
      ImapEnvelopeBatch batch{.folderId = folder, .uidValidity = 41, .uidNext = 10,
                              .cursor = u"cursor"_s, .messages = {message}};
      const auto saved = storage.applyImapEnvelopeBatch(scope.profileId, scope.bindingReceipt, 1, batch);
      QVERIFY(saved.ok());
      if (uid == 1)
        QVERIFY(saved.newMessageIds.isEmpty());
      else
        QCOMPARE(saved.newMessageIds, QStringList{message.messageId});
      arrivals += saved.newMessageIds;
      QVERIFY(storage.applyImapEnvelopeBatch(scope.profileId, scope.bindingReceipt, 1, batch)
                  .newMessageIds.isEmpty());
    }
  }
};

struct Alert {
  uint number = 0;
  QString title, text, token;
  QStringList labels;
};
} // namespace

class EmaildNotificationsTest final : public QObject {
  Q_OBJECT
  QDBusConnection engine = QDBusConnection::connectToBus(QDBusConnection::SessionBus, u"engine"_s);
  QDBusConnection app = QDBusConnection::connectToBus(QDBusConnection::SessionBus, u"app"_s);
  QDBusConnection bard = QDBusConnection::connectToBus(QDBusConnection::SessionBus, u"bard"_s);
  QProcess daemon;
  QVector<Alert> items;
  QStringList plainTitles;
  QStringList plainBodies;
  int senderClosures = 0;
  int observerClosures = 0;
  MailNotifications::PeerCheck verified = [this](const auto &bus, const auto &owner) {
    return bus.interface()->servicePid(owner).value() == daemon.processId();
  };

  QDBusMessage control(const QString &method) {
    return QDBusMessage::createMethodCall(Protocol::shellServer, Protocol::controlPath,
                                          Protocol::control, method);
  }
  bool invoke(const Alert &alert, uint index) {
    auto call = control(Protocol::invokeAction);
    call << alert.number << alert.token << index;
    return bard.call(call).type() == QDBusMessage::ReplyMessage;
  }

public slots:
  void receive(uint number, QString name, QString title, QString text, QString token, QStringList labels) {
    QCOMPARE(name, u"Emaild"_s);
    items.append(Alert{number, title, text, token, labels});
  }
  void plain(uint, QString, QString title, QString body) {
    plainTitles << title;
    plainBodies << body;
  }
  void senderClosed(uint, uint) { ++senderClosures; }
  void observerClosed(uint, uint) { ++observerClosures; }

private slots:
  void initTestCase() {
    QVERIFY(engine.registerService(emailBusName));
    QVERIFY(app.registerService(u"org.hyprshelld.EmailApp1"_s));
    QVERIFY(bard.registerService(Protocol::renderer));
    auto env = QProcessEnvironment::systemEnvironment();
    const auto pid = QString::number(QCoreApplication::applicationPid());
    env.insert(u"HYPRSHELLD_TEST_RENDERER_PID"_s, pid);
    env.insert(u"HYPRSHELLD_TEST_EMAIL_PID"_s, pid);
    daemon.setProcessEnvironment(env);
    daemon.start(QString::fromUtf8(HYPRSHELLD_TEST_NOTIFICATIOND), {u"--shell-only"_s});
    QVERIFY(daemon.waitForStarted());
    QTRY_VERIFY(bard.interface()->isServiceRegistered(Protocol::shellServer).value());
    QVERIFY(bard.connect(Protocol::shellServer, Protocol::path, Protocol::renderer,
                         Protocol::actionableItem, this,
                         SLOT(receive(uint,QString,QString,QString,QString,QStringList))));
    QVERIFY(bard.connect(Protocol::shellServer, Protocol::path, Protocol::renderer,
                         Protocol::itemChanged, this, SLOT(plain(uint,QString,QString,QString))));
    const auto path = u"/org/freedesktop/Notifications"_s;
    QVERIFY(engine.connect(Protocol::shellServer, path, Protocol::server,
                           u"NotificationClosed"_s, this, SLOT(senderClosed(uint,uint))));
    QVERIFY(app.connect(Protocol::shellServer, path, Protocol::server,
                        u"NotificationClosed"_s, this, SLOT(observerClosed(uint,uint))));
    auto snapshot = control(Protocol::requestSnapshot);
    snapshot << id();
    QCOMPARE(bard.call(snapshot).type(), QDBusMessage::ReplyMessage);
  }
  void cleanup() {
    engine.unregisterObject(emailObjectPath);
    items.clear();
    plainTitles.clear();
    plainBodies.clear();
  }
  void cleanupTestCase() {
    daemon.terminate();
    daemon.waitForFinished(3000);
  }

  void privacyReplacementAndWithdrawal() {
    QTemporaryDir temporary;
    EmailStorage storage(temporary.filePath(u"emaild"_s));
    QVERIFY(storage.open().ok());
    Inbox inbox;
    inbox.seed(storage, u"Private subject"_s, u"count"_s);
    const auto &profile = inbox.profile;
    SyncSchedule schedule{profile, {5, false, false, true, u"count"_s}};
    const QMap<QString, SyncSchedule> active{{profile.profileId, schedule}};
    MailNotifications untrusted(storage, engine, Protocol::shellServer,
                                [](const auto &, const auto &) { return false; });
    untrusted.reconcile(active, true);
    QVERIFY(!untrusted.available());
    MailNotifications delivery(storage, engine, Protocol::shellServer, verified);
    delivery.reconcile(active, false);
    QVERIFY(!delivery.available());
    delivery.reconcile(active, true);
    QVERIFY(delivery.available());
    int actions = 0;
    connect(&delivery, &MailNotifications::activated, this, [&] { ++actions; });
    const auto &ids = inbox.arrivals;
    delivery.post(inbox.scope, {ids.first()}, ids.first(), u"Private text"_s);
    QTRY_COMPARE(items.size(), 1);
    const auto first = items.first();
    QCOMPARE(first.title, u"1 new message"_s);
    QVERIFY(first.text.isEmpty());
    delivery.post(inbox.scope, ids);
    QTRY_COMPARE(items.size(), 2);
    const auto last = items.last();
    QCOMPARE(last.title, u"2 new messages"_s);
    QCOMPARE(last.number, first.number);
    QVERIFY(first.token != last.token);
    QVERIFY(!invoke(first, 1));
    auto dismiss = control(Protocol::dismiss);
    dismiss << last.number;
    QCOMPARE(bard.call(dismiss).type(), QDBusMessage::ReplyMessage);
    QTRY_COMPARE(senderClosures, 1);
    delivery.post(inbox.scope, ids);
    QTest::qWait(60);
    QCOMPARE(items.size(), 2);
    QCOMPARE(actions, 0);
    QCOMPARE(observerClosures, 0);

    Inbox next;
    next.seed(storage, u"Private"_s, u"sender"_s);
    delivery.reconcile({{next.scope.profileId, {next.profile, {5, false, false, true, u"sender"_s}}}}, true);
    delivery.post(next.scope, next.arrivals);
    QTRY_COMPARE(items.size(), 3);
    QCOMPARE(items.last().text, u"Sender"_s);
    delivery.reconcile({}, false);
    QTRY_VERIFY(!invoke(items.last(), 0));
    QCOMPARE(actions, 0);
  }

  void junkRetractsVisiblePreviewWithoutReplayingOtherMail() {
    QTemporaryDir temporary;
    EmailStorage storage(temporary.filePath(u"emaild"_s));
    QVERIFY(storage.open().ok());
    Inbox inbox;
    inbox.seed(storage, u"Subject"_s, u"message"_s);
    const auto &ids = inbox.arrivals;
    MailNotifications delivery(storage, engine, Protocol::shellServer, verified);
    delivery.reconcile({{inbox.scope.profileId,
        {inbox.profile, {5, false, false, true, u"message"_s}}}}, true);
    delivery.post(inbox.scope, ids, ids.last(), u"Remove this"_s);
    QTRY_COMPARE(items.size(), 1);
    const auto first = items.first();
    QVERIFY(first.text.contains(u"Remove this"));
    delivery.refresh(inbox.scope, {ids.last()});
    QTRY_COMPARE(items.size(), 2);
    QCOMPARE(items.last().number, first.number);
    QCOMPARE(items.last().title, u"1 new message"_s);
    QVERIFY(!items.last().text.contains(u"Remove this"));
    QVERIFY(!invoke(first, 1));

    // A sync can independently classify the other message as junk.
    ImapMessageEnvelope spam{.messageId = ids.first(), .uid = 2,
        .internalDateUtcMs = 1'700'000'000'002LL, .rfcSize = 100,
        .rfcMessageId = u"<2@example.test>"_s, .sender = u"Sender"_s,
        .recipients = {u"reader@example.test"_s}, .subject = u"Subject"_s,
        .systemFlags = imapMessageFlagJunk};
    ImapEnvelopeBatch batch{.folderId = inbox.folder, .uidValidity = 41, .uidNext = 10,
                            .cursor = u"cursor"_s, .messages = {spam}};
    const auto update = storage.applyImapEnvelopeBatch(inbox.scope.profileId,
        inbox.scope.bindingReceipt, 1, batch);
    QVERIFY(update.ok() && update.newMessageIds.isEmpty());
    const int closed = senderClosures;
    delivery.refresh(inbox.scope);
    QTRY_COMPARE(senderClosures, closed + 1);
    QVERIFY(!invoke(items.last(), 0));
    delivery.post(inbox.scope, ids);
    QTest::qWait(60);
    QCOMPARE(items.size(), 2);
  }

  void snoozeReminders() {
    QTemporaryDir temporary;
    const qint64 due = 1'900'000'020'000LL;
    qint64 now = due - 60000;
    EmailStorage storage(temporary.filePath(u"emaild"_s), {}, [&] { return now; });
    QVERIFY(storage.open().ok());
    Inbox personal, work, muted;
    personal.seed(storage, u"Private subject"_s, u"message"_s);
    work.seed(storage, u"Private project"_s, u"subject"_s);
    muted.seed(storage, u"Do not display"_s, u"count"_s);
    for (const auto *inbox : {&personal, &work, &muted}) {
      for (const auto &key : inbox->arrivals)
        QVERIFY(storage.setSnooze(inbox->scope, inbox->folder, key, 0, due).ok());
      QVERIFY(storage.notificationMessages(inbox->scope, inbox->arrivals).messages.isEmpty());
    }
    QVERIFY(storage.setSyncSettings(muted.scope, {5, false, false, false, u"count"_s}).ok());
    QVERIFY(storage.setSnooze(personal.scope, personal.folder, personal.arrivals.last(), due, 0).ok());
    QVERIFY(storage.setSnooze(work.scope, work.folder, work.arrivals.first(), due, due + 60000).ok());
    storage.close();
    QVERIFY(storage.open().ok());

    EmailEngineService service(storage, nullptr, [&](const auto &peer) {
      return peer == app.baseService();
    });
    service.setNotificationRuntime(engine, Protocol::shellServer, verified, [] { return false; });
    int networkCalls = 0;
    QSignalSpy changed(&service, &EmailEngineService::SnoozedChanged);
    now = due - 200;
    service.setSyncRuntime([&](auto, auto, auto) { ++networkCalls; return false; }, {});
    QVERIFY(engine.registerObject(emailObjectPath, &service,
        QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals));
    QVERIFY(plainTitles.isEmpty() && items.isEmpty());
    now = due;
    // Let the engine timer fire on its own, even without a network.
    QTRY_COMPARE(changed.size(), 1);
    QTRY_COMPARE(plainTitles, QStringList{u"2 snoozed messages returned"_s});
    QCOMPARE(plainBodies, QStringList{QString{}});
    QVERIFY(items.isEmpty());
    // Muting suppresses the banner, not the local return.
    QVERIFY(storage.notificationMessages(muted.scope, muted.arrivals).messages.isEmpty());
    const auto page = storage.queryImapMessages(muted.scope.profileId, muted.scope.bindingReceipt,
                                                 1, muted.folder, 10);
    QVERIFY(page.ok());
    QCOMPARE(page.messages.size(), 3);
    emit service.SnapshotChanged(storage.snapshot().revision);
    QCOMPARE(changed.size(), 1);

    service.setSyncConditions({.sleeping = true});
    now += 120000;
    service.setSyncConditions({.online = false});
    QTRY_COMPARE(plainTitles.size(), 2);
    QCOMPARE(plainTitles.last(), u"1 snoozed message returned"_s);
    QVERIFY(plainBodies.last().isEmpty());
    QCOMPARE(changed.size(), 2);
    service.setAuthorityAvailable(false);
    service.setAuthorityAvailable(true);
    emit service.SnapshotChanged(storage.snapshot().revision);
    QTest::qWait(80);
    QCOMPARE(changed.size(), 2);
    QCOMPARE(plainTitles.size(), 2);
    QCOMPARE(networkCalls, 0);
    QVERIFY(items.isEmpty());
  }

  void snoozeRecoveryAfterMissedTime() {
    QTemporaryDir temporary;
    qint64 now = 1'900'000'020'000LL;
    EmailStorage storage(temporary.filePath(u"emaild"_s), {}, [&] { return now; });
    QVERIFY(storage.open().ok());
    Inbox inbox;
    inbox.seed(storage, u"Private subject"_s, u"message"_s);
    for (const auto &key : inbox.arrivals)
      QVERIFY(storage.setSnooze(inbox.scope, inbox.folder, key, 0, now + 60000).ok());
    now += 600000;
    for (int pass = 0; pass < 2; ++pass) {
      storage.close();
      QVERIFY(storage.open().ok());
      EmailEngineService service(storage, nullptr, [](const auto &) { return true; });
      service.setAuthorityAvailable(false);
      service.setNotificationRuntime(engine, Protocol::shellServer, verified, [] { return false; });
      QSignalSpy changed(&service, &EmailEngineService::SnoozedChanged);
      service.setAuthorityAvailable(true);
      QCOMPARE(changed.size(), pass ? 0 : 1);
      QTRY_COMPARE(plainTitles.size(), 1);
      QCOMPARE(plainTitles.first(), u"2 snoozed messages returned"_s);
      QVERIFY(plainBodies.first().isEmpty());
      QVERIFY(items.isEmpty());
    }
  }

  void committedArrivalsOutliveAutomaticCheck_data() {
    QTest::addColumn<QString>("reason");
    for (const auto reason : {"offline", "manual", "lease"})
      QTest::newRow(reason) << QString::fromLatin1(reason);
  }

  void committedArrivalsOutliveAutomaticCheck() {
    QFETCH(QString, reason);
    QTemporaryDir temp;
    EmailStorage storage(temp.filePath(u"mail"_s));
    QVERIFY(storage.open().ok());
    Inbox inbox;
    inbox.seed(storage, u"Test"_s, u"count"_s);
    MailboxTarget active;
    EmailEngineService::SyncCompletion complete;
    int starts = 0;
    EmailEngineService service(storage, nullptr, [&](const auto &owner) {
      return owner == app.baseService();
    });
    service.setNotificationRuntime(engine, Protocol::shellServer, verified, [] { return false; });
    service.setSyncRuntime([&](auto, MailboxTarget target, auto done) {
      ++starts;
      active = std::move(target);
      complete = std::move(done);
      return true;
    }, [](auto) {});
    QVERIFY(engine.registerObject(emailObjectPath, &service, QDBusConnection::ExportAllSlots));
    service.setSyncConditions({.online = true, .meteringKnown = true});
    QTRY_COMPARE_WITH_TIMEOUT(starts, 1, 10000);
    QVERIFY(active.background && active.check && active.check->interactive);
    active.check->interactive();
    QTRY_VERIFY(active.check->ready);
    if (reason == u"manual") {
      auto call = QDBusMessage::createMethodCall(emailBusName, emailObjectPath, emailBusName,
                                                  u"RequestSync"_s);
      call << id() << inbox.scope.profileId << inbox.scope.bindingReceipt << 1ULL;
      QDBusPendingCallWatcher pending(app.asyncCall(call));
      QTRY_VERIFY(pending.isFinished());
      QVERIFY(!pending.isError());
    } else if (reason == u"offline") {
      // Hold the continuation long enough to take the network offline.
      active.check->yieldRequested = true;
    }
    complete({.state = u"cancelled"_s, .errorCode = u"catching-up"_s,
              .newMessageIds = inbox.arrivals, .nextTurn = CheckTurn::NewMail});
    if (reason == u"offline") {
      QTRY_COMPARE(active.check->arrivals, inbox.arrivals);
      service.setSyncConditions({});
    } else {
      QTRY_COMPARE_WITH_TIMEOUT(starts, 2, 10000);
      QCOMPARE(active.background, reason == u"lease");
      if (active.background)
        complete({u"degraded"_s, u"credential-unavailable"_s});
      else
        complete({u"metadata-ready"_s, {}});
    }
    QTRY_COMPARE(items.size(), 1);
    QCOMPARE(items.first().title, u"2 new messages"_s);
    QTest::qWait(100);
    QCOMPARE(items.size(), 1);
    QCOMPARE(starts, reason == u"offline" ? 1 : 2);
  }

  void interruptedReportWithdrawsAfterWindowCloses() {
    QTemporaryDir temporary;
    EmailStorage storage(temporary.filePath(u"emaild"_s));
    QVERIFY(storage.open().ok());
    Inbox inbox;
    inbox.seed(storage, u"Private subject"_s, u"subject"_s);
    EmailEngineService service(storage, nullptr, [&](const auto &peer) {
      return peer == app.baseService();
    });
    service.setNotificationRuntime(engine, Protocol::shellServer, verified, [] { return false; });
    EmailEngineService::SyncCompletion pending;
    service.setSyncRuntime([&](auto, MailboxTarget target, auto finish) {
      if (target.background) {
        EmailSyncOutcome response{u"metadata-ready"_s, {}};
        response.newMessageIds = inbox.arrivals;
        finish(response);
      } else if (target.organization && target.organization->action == u"junk") {
        pending = std::move(finish);
      } else {
        return false;
      }
      return true;
    }, [](auto) {});
    QVERIFY(engine.registerObject(emailObjectPath, &service, QDBusConnection::ExportAllSlots));
    service.setSyncConditions({.online = true, .meteringKnown = true});
    QTRY_COMPARE_WITH_TIMEOUT(items.size(), 1, 10000);
    const auto before = senderClosures;
    auto request = QDBusMessage::createMethodCall(emailBusName, emailObjectPath, emailBusName,
                                                  u"OrganizeMessages"_s);
    request << inbox.scope.profileId << inbox.scope.bindingReceipt << qulonglong(1)
            << inbox.folder << inbox.arrivals << u"junk"_s << QString{} << QString{};
    QDBusPendingCallWatcher watcher(app.asyncCall(request));
    QTRY_VERIFY(pending);
    QVERIFY(app.unregisterService(u"org.hyprshelld.EmailApp1"_s));
    pending({u"uncertain"_s, {}});
    QTRY_VERIFY(watcher.isFinished());
    QVERIFY(app.registerService(u"org.hyprshelld.EmailApp1"_s));
    QVERIFY(watcher.isError());
    QTRY_COMPARE(senderClosures, before + 1);
    QVERIFY(!invoke(items.last(), 0));
  }

  void focusedReaderFiltersActionsAndClearsOnExit() {
    QTemporaryDir temporary;
    EmailStorage storage(temporary.filePath(u"emaild"_s));
    QVERIFY(storage.open().ok());
    Inbox inbox;
    inbox.seed(storage, u"Private subject"_s, u"message"_s, true);
    EmailEngineService service(storage, nullptr, [&](const auto &peer) {
      return peer == app.baseService();
    });
    service.setNotificationRuntime(engine, Protocol::shellServer, verified, [] { return false; });
    QList<MailboxTarget> writes;
    service.setSyncRuntime([&](auto, MailboxTarget target, auto finish) {
      if (target.background) {
        EmailSyncOutcome response{u"metadata-ready"_s, {}};
        response.newMessageIds = inbox.arrivals;
        response.previewMessageId = inbox.arrivals.last();
        response.previewText = u"Focused content"_s;
        finish(response);
      } else if (target.organization) {
        writes.append(target);
        EmailSyncOutcome response{u"complete"_s, {}};
        response.confirmedMessages = target.organization->ids;
        finish(response);
      } else {
        return false;
      }
      return true;
    }, [](auto) {});
    QVERIFY(engine.registerObject(emailObjectPath, &service, QDBusConnection::ExportAllSlots));
    const auto focus = [&](const QString &folder, const QString &message, bool accepted) {
      auto request = QDBusMessage::createMethodCall(emailBusName, emailObjectPath, emailBusName,
                                                    u"SetVisibleMessage"_s);
      if (message.isEmpty())
        request << QString{} << QString{} << 0ULL << QString{} << QString{};
      else
        request << inbox.scope.profileId << inbox.scope.bindingReceipt << inbox.scope.generation
                << folder << message;
      QDBusPendingCallWatcher watcher(app.asyncCall(request));
      QTRY_VERIFY(watcher.isFinished());
      QVERIFY(!watcher.isError());
      QCOMPARE(watcher.reply().arguments().first().toBool(), accepted);
    };
    const auto eligible = [&] { return storage.notificationMessages(inbox.scope, inbox.arrivals).messages; };
    focus(id(), inbox.arrivals.last(), false);
    QCOMPARE(eligible().size(), 2);
    focus(inbox.folder, inbox.arrivals.last(), true);
    QCOMPARE(eligible().size(), 1);
    focus({}, {}, true);
    QCOMPARE(eligible().size(), 2);
    focus(inbox.folder, inbox.arrivals.last(), true);
    service.setSyncConditions({.online = true, .meteringKnown = true});
    QTRY_COMPARE_WITH_TIMEOUT(items.size(), 1, 10000);
    QCOMPARE(items.first().title, u"1 new message"_s);
    QVERIFY(!items.first().text.contains(u"Focused content"));
    QCOMPARE(items.first().labels, QStringList({u"Open"_s, u"Mark read"_s, u"Move to Trash"_s}));
    QVERIFY(invoke(items.first(), 2));
    QTRY_COMPARE(writes.size(), 1);
    QCOMPARE(writes.first().organization->action, u"trash"_s);
    QCOMPARE(writes.first().organization->ids, QStringList{inbox.arrivals.first()});
    QVERIFY(!invoke(items.first(), 2));
    QVERIFY(app.unregisterService(u"org.hyprshelld.EmailApp1"_s));
    QTRY_COMPARE(eligible().size(), 2);
    QVERIFY(app.registerService(u"org.hyprshelld.EmailApp1"_s));
  }

  void scheduledActions() {
    QTemporaryDir temporary;
    EmailStorage storage(temporary.filePath(u"emaild"_s));
    QVERIFY(storage.open().ok());
    Inbox open, read, archive, refused;
    open.seed(storage, u"First"_s, u"message"_s);
    read.seed(storage, u"Second"_s, u"subject"_s);
    archive.seed(storage, u"Third"_s, u"subject"_s);
    refused.seed(storage, u"Fourth"_s, u"subject"_s);
    EmailEngineService service(storage, nullptr, [&](const auto &peer) {
      return peer == app.baseService();
    });
    int launches = 0;
    service.setNotificationRuntime(engine, Protocol::shellServer, verified, [&] {
      ++launches;
      return true;
    });
    QList<MailboxTarget> writes;
    QStringList previews;
    service.setSyncRuntime([&](auto binding, MailboxTarget target, auto finish) {
      for (auto *inbox : {&open, &read, &archive, &refused}) {
        if (binding.profileId != inbox->scope.profileId)
          continue;
        if (target.background) {
          EmailSyncOutcome response{u"metadata-ready"_s, {}};
          response.newMessageIds = inbox->arrivals;
          if (target.previewNewest) {
            previews.append(binding.profileId);
            response.previewMessageId = inbox->arrivals.last();
            response.previewText = u"Some\n\u202etext"_s;
          }
          finish(response);
        } else {
          writes << target;
          EmailSyncOutcome response{u"complete"_s, {}};
          if (inbox != &refused)
            response.confirmedMessages = inbox->arrivals;
          finish(response);
        }
        return true;
      }
      return false;
    }, [](auto) {});
    QVERIFY(engine.registerObject(emailObjectPath, &service,
        QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals));
    HyprShelld::EmailClient client(app, nullptr, [&](const auto &, const auto &owner) {
      return owner == engine.baseService();
    });
    QSignalSpy opened(&client, &HyprShelld::EmailClient::notificationRequested);
    client.start();
    service.setSyncConditions({.online = true, .meteringKnown = true});
    QTRY_COMPARE_WITH_TIMEOUT(items.size(), 4, 10000);
    QCOMPARE(previews, QStringList{open.scope.profileId});
    QHash<QString, Alert> byText;
    for (const auto &item : std::as_const(items)) {
      QCOMPARE(item.labels, QStringList({u"Open newest"_s, u"Mark all read"_s, u"Archive all"_s}));
      byText.insert(item.text, item);
    }
    const auto first = byText.value(u"Sender · First · Some text"_s);
    QVERIFY(invoke(first, 0));
    QTRY_COMPARE(opened.size(), 1);
    QCOMPARE(launches, 1);
    QCOMPARE(opened.first().at(0).toString(), open.scope.profileId);
    QCOMPARE(opened.first().at(2).toString(), open.folder);
    QCOMPARE(opened.first().at(3).toString(), open.arrivals.last());
    QVERIFY(!invoke(first, 0));
    QVERIFY(invoke(byText.value(u"Sender · Second"_s), 1));
    QTRY_COMPARE(writes.size(), 1);
    QCOMPARE(writes.last().id, read.folder);
    QVERIFY(writes.last().flags && writes.last().flags->change.seen && writes.last().flags->change.value);
    QCOMPARE(writes.last().flags->ids.size(), 2);
    QVERIFY(invoke(byText.value(u"Sender · Third"_s), 2));
    QTRY_COMPARE(writes.size(), 2);
    QCOMPARE(writes.last().id, archive.folder);
    QVERIFY(writes.last().organization);
    QCOMPARE(writes.last().organization->action, u"archive"_s);
    QCOMPARE(writes.last().organization->ids.size(), 2);
    QVERIFY(invoke(byText.value(u"Sender · Fourth"_s), 1));
    QTRY_COMPARE(plainTitles, QStringList{u"Mail action incomplete"_s});
    QCOMPARE(writes.size(), 3);
    QCOMPARE(opened.size(), 1);
    QVERIFY(app.unregisterService(u"org.hyprshelld.EmailApp1"_s));
    QVERIFY(app.registerService(u"org.hyprshelld.EmailApp1"_s));
    HyprShelld::EmailClient reopened(app, nullptr, [&](const auto &, const auto &owner) {
      return owner == engine.baseService();
    });
    QSignalSpy replayed(&reopened, &HyprShelld::EmailClient::notificationRequested);
    reopened.start();
    const auto loaded = [&] {
      for (const auto &row : reopened.profiles()) {
        const auto item = row.toMap();
        if (item.value(u"profileId"_s) == open.scope.profileId)
          return item.value(u"notificationsEnabled"_s).toBool();
      }
      return false;
    };
    QTRY_VERIFY(loaded());
    QCOMPARE(replayed.size(), 0);
  }
};

QTEST_GUILESS_MAIN(EmaildNotificationsTest)
#include "emaild_notifications_test.moc"
