#include "emaild/email_engine_service.h"
#include "emaild/email_storage.h"
#include "email_attachment.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QEventLoop>
#include <QFileInfo>
#include <QScopeGuard>
#include <QSet>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

#include <algorithm>
#include <limits>

using namespace HyprShelld::Emaild;

namespace {

QString uuid() {
  return QUuid::createUuid().toString(QUuid::WithoutBraces).toLower();
}

QVariantMap bindingMap(const QString &profileId, const QString &accountId,
                       const QString &connectionId,
                       const QString &bindingReceipt) {
  return {
      {QStringLiteral("version"), QVariant::fromValue<quint32>(1)},
      {QStringLiteral("profileId"), profileId},
      {QStringLiteral("accountId"), accountId},
      {QStringLiteral("serviceConnectionId"), connectionId},
      {QStringLiteral("providerId"), QStringLiteral("fixture")},
      {QStringLiteral("displayName"), QStringLiteral("Fixture account")},
      {QStringLiteral("adapterKind"), QStringLiteral("imap-smtp")},
      {QStringLiteral("bindingReceipt"), bindingReceipt},
      {QStringLiteral("generation"), QVariant::fromValue<qulonglong>(1)},
      {QStringLiteral("activationState"), QStringLiteral("active")},
      {QStringLiteral("backgroundEnabled"), true},
      {QStringLiteral("allowedResourceIds"), QStringList{}},
      {QStringLiteral("sendingIdentityIds"), QStringList{}},
  };
}

QDBusMessage invoke(const QDBusConnection &connection, const QString &method,
                    const QVariantList &arguments) {
  auto call = QDBusMessage::createMethodCall(
      QString::fromLatin1(emailBusName), QString::fromLatin1(emailObjectPath),
      QString::fromLatin1(emailBusName), method);
  call.setArguments(arguments);
  QDBusPendingCallWatcher watcher(connection.asyncCall(call, 5000));
  if (!watcher.isFinished()) {
    QEventLoop loop;
    QObject::connect(&watcher, &QDBusPendingCallWatcher::finished, &loop,
                     &QEventLoop::quit);
    loop.exec();
  }
  return watcher.reply();
}

void checkTemplates(const QDBusConnection &editor, const QVariantList &scope,
                    const QVariantMap &entry, EmailEngineService &service) {
  const auto profile = scope.first().toString();
  const auto id = entry.value("templateId").toString();
  const auto save = [&](const QVariantMap &value) {
    return invoke(editor, "SaveTemplate", scope + QVariantList{value});
  };
  const auto remove = [&](qulonglong revision) {
    return invoke(editor, "DeleteTemplate", scope + QVariantList{id, revision});
  };
  const auto checkList = [&](const QDBusMessage &reply, const QVariantMap &expected) {
    QCOMPARE(reply.type(), QDBusMessage::ReplyMessage);
    const auto result = qdbus_cast<QVariantMap>(reply.arguments().value(0));
    QCOMPARE(result.size(), 3);
    QCOMPARE(result.value("version"), QVariant(1u));
    QCOMPARE(result.value("profileId").toString(), profile);
    QVERIFY(result.contains("templates"));
    const auto items = qdbus_cast<QVariantList>(result.value("templates"));
    QCOMPARE(items.size(), expected.isEmpty() ? 0 : 1);
    if (!items.isEmpty()) {
      const auto saved = qdbus_cast<QVariantMap>(items.first());
      QCOMPARE(saved.value("revision").metaType().id(), QMetaType::ULongLong);
      QCOMPARE(saved, expected);
    }
  };
  const auto invalid = QStringLiteral("org.hyprshelld.Email1.Error.InvalidRequest");
  const auto conflict = QStringLiteral("org.hyprshelld.Email1.Error.RevisionConflict");
  const auto unavailable = QStringLiteral("org.hyprshelld.Email1.Error.ProfileUnavailable");
  for (const auto &key : {"to", "cc", "bcc", "attachments", "identityId", "signatureRange"}) {
    auto extra = entry;
    extra.insert(QString::fromLatin1(key), "private@example.test");
    const auto reply = save(extra);
    QCOMPARE(reply.errorName(), invalid);
    QVERIFY(!reply.errorMessage().contains("private@example.test"));
  }
  for (const auto &key : entry.keys()) {
    auto broken = entry;
    broken.remove(key);
    QCOMPARE(save(broken).errorName(), invalid);
    broken.insert(key, 0u);
    QCOMPARE(save(broken).errorName(), invalid);
  }
  checkList(invoke(editor, "ListTemplates", scope), {});
  auto first = entry;
  first["revision"] = 1ULL;
  checkList(save(entry), first);
  QCOMPARE(save(entry).errorName(), conflict);
  auto duplicate = entry;
  duplicate["templateId"] = uuid();
  QCOMPARE(save(duplicate).errorName(),
           QStringLiteral("org.hyprshelld.Email1.Error.DuplicateTemplateName"));
  const auto snapshot = QDebug::toString(service.GetSnapshot());
  QVERIFY(!snapshot.contains(id) && !snapshot.contains(entry.value("name").toString()) &&
          !snapshot.contains(entry.value("subject").toString()));
  for (const auto &stale : {QVariantList{profile, uuid(), 1ULL},
                            QVariantList{profile, scope.at(1), 2ULL}}) {
    QCOMPARE(invoke(editor, "ListTemplates", stale).errorName(), unavailable);
    QCOMPARE(invoke(editor, "SaveTemplate", stale + QVariantList{first}).errorName(),
             unavailable);
    QCOMPARE(invoke(editor, "DeleteTemplate", stale + QVariantList{id, 1ULL}).errorName(),
             unavailable);
  }
  checkList(invoke(editor, "ListTemplates", scope), first);
  auto edited = first;
  edited["name"] = "Revised invitation";
  edited["plainBody"] = "Please confirm.";
  const auto updated = save(edited);
  edited["revision"] = 2ULL;
  checkList(updated, edited);
  QCOMPARE(save(first).errorName(), conflict);
  QCOMPARE(remove(1).errorName(), conflict);
  checkList(invoke(editor, "ListTemplates", scope), edited);
  checkList(remove(2), {});
  QCOMPARE(save(edited).errorName(), conflict);
  checkList(invoke(editor, "ListTemplates", scope), {});
}

} // namespace

class EmaildAuthorizationTest final : public QObject {
  Q_OBJECT

private slots:
  void exactOwnersAndBootstrapGateAreEnforced();
  void draftsRequireCurrentVerifiedApplication();
  void scheduledDelivery_data();
  void scheduledDelivery();
};

void EmaildAuthorizationTest::exactOwnersAndBootstrapGateAreEnforced() {
  QTemporaryDir temporary;
  QVERIFY(temporary.isValid());
  bool failProfileRead = false;
  EmailStorage storage(temporary.filePath(QStringLiteral("emaild")),
                       [&](QStringView point) {
                         return failProfileRead &&
                                point == u"read-bindings-after-row";
                       });
  QVERIFY(storage.open().ok());
  EmailEngineService service(storage);
  service.setAuthorityAvailable(false);

  const QString serviceConnectionName = QStringLiteral("emaild-auth-service");
  const QString accountsConnectionName = QStringLiteral("emaild-auth-accounts");
  const QString configConnectionName = QStringLiteral("emaild-auth-config");
  const QString strangerConnectionName = QStringLiteral("emaild-auth-stranger");
  auto serviceConnection = QDBusConnection::connectToBus(
      QDBusConnection::SessionBus, serviceConnectionName);
  auto accountsConnection = QDBusConnection::connectToBus(
      QDBusConnection::SessionBus, accountsConnectionName);
  auto configConnection = QDBusConnection::connectToBus(
      QDBusConnection::SessionBus, configConnectionName);
  auto strangerConnection = QDBusConnection::connectToBus(
      QDBusConnection::SessionBus, strangerConnectionName);
  QVERIFY(serviceConnection.isConnected());
  QVERIFY(accountsConnection.isConnected());
  QVERIFY(configConnection.isConnected());
  QVERIFY(strangerConnection.isConnected());
  QVERIFY(serviceConnection.registerObject(
      QString::fromLatin1(emailObjectPath), &service,
      QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals));
  QVERIFY(serviceConnection.registerService(QString::fromLatin1(emailBusName)));
  QVERIFY(accountsConnection.registerService(
      QStringLiteral("org.hyprshelld.Accounts1")));
  QVERIFY(configConnection.registerService(QStringLiteral("org.hyprshelld.Config1")));

  const auto profileId = uuid();
  const auto accountId = uuid();
  const auto connectionId = uuid();
  const auto receipt = uuid();
  const QVariantList reconcileArguments{
      uuid(), bindingMap(profileId, accountId, connectionId, receipt)};

  auto reply = invoke(strangerConnection, QStringLiteral("ReconcileProfile"),
                      reconcileArguments);
  QCOMPARE(reply.type(), QDBusMessage::ErrorMessage);
  QCOMPARE(reply.errorName(),
           QStringLiteral("org.hyprshelld.Email1.Error.NotAuthorized"));
  reply = invoke(accountsConnection, QStringLiteral("ReconcileProfile"),
                 reconcileArguments);
  QCOMPARE(reply.type(), QDBusMessage::ErrorMessage);
  QCOMPARE(reply.errorName(),
           QStringLiteral("org.hyprshelld.Email1.Error.AuthorityUnavailable"));

  const auto disableRequest = uuid();
  reply = invoke(strangerConnection, QStringLiteral("PrepareDisable"),
                 {disableRequest, QVariant::fromValue<qulonglong>(81)});
  QCOMPARE(reply.type(), QDBusMessage::ErrorMessage);
  QCOMPARE(reply.errorName(),
           QStringLiteral("org.hyprshelld.Email1.Error.NotAuthorized"));
  reply = invoke(configConnection, QStringLiteral("PrepareDisable"),
                 {disableRequest, QVariant::fromValue<qulonglong>(81)});
  QCOMPARE(reply.type(), QDBusMessage::ReplyMessage);
  QCOMPARE(qdbus_cast<QVariantMap>(reply.arguments().value(0))
               .value(QStringLiteral("state"))
               .toString(),
           QStringLiteral("prepared"));
  reply = invoke(configConnection, QStringLiteral("CancelDisable"),
                 {disableRequest, QVariant::fromValue<qulonglong>(81)});
  QCOMPARE(reply.type(), QDBusMessage::ReplyMessage);

  service.setAuthorityAvailable(true);
  reply = invoke(strangerConnection, QStringLiteral("ReconcileProfile"),
                 reconcileArguments);
  QCOMPARE(reply.type(), QDBusMessage::ErrorMessage);
  QCOMPARE(reply.errorName(),
           QStringLiteral("org.hyprshelld.Email1.Error.NotAuthorized"));
  reply = invoke(accountsConnection, QStringLiteral("ReconcileProfile"),
                 reconcileArguments);
  QCOMPARE(reply.type(), QDBusMessage::ReplyMessage);
  QCOMPARE(qdbus_cast<QVariantMap>(reply.arguments().value(0))
               .value(QStringLiteral("state"))
               .toString(),
           QStringLiteral("reconciled"));

  failProfileRead = true;
  reply = invoke(accountsConnection, QStringLiteral("GetSnapshot"), {});
  QCOMPARE(reply.type(), QDBusMessage::ErrorMessage);
  QCOMPARE(reply.errorName(),
           QStringLiteral("org.hyprshelld.Email1.Error.StorageUnavailable"));
  failProfileRead = false;
  reply = invoke(accountsConnection, QStringLiteral("GetSnapshot"), {});
  QCOMPARE(reply.type(), QDBusMessage::ReplyMessage);

  // Acquiring the name outside the installed application's service is
  // insufficient, even with the exact public profile projection.
  const auto appName = QStringLiteral("org.hyprshelld.EmailApp1");
  QVERIFY(strangerConnection.registerService(appName));
  const auto snapshot = storage.snapshot();
  auto preferences = preferencesToVariantMap(snapshot.preferences);
  preferences[QStringLiteral("undoSendSeconds")] = 0;
  preferences[QStringLiteral("attachmentReminders")] = false;
  reply = invoke(strangerConnection, QStringLiteral("SetPreferences"),
                 {uuid(), snapshot.revision, preferences});
  QCOMPARE(reply.errorName(), QStringLiteral("org.hyprshelld.Email1.Error.NotAuthorized"));
  QCOMPARE(storage.snapshot().preferences.undoSendSeconds, 10);
  QVERIFY(storage.snapshot().preferences.attachmentReminders);
  reply = invoke(strangerConnection, QStringLiteral("ListDrafts"),
                 {profileId, receipt, 1ULL, 0U});
  QCOMPARE(reply.errorName(),
           QStringLiteral("org.hyprshelld.Email1.Error.NotAuthorized"));
  for (const auto &query : {
           std::pair<QString, QVariantList>{"GetMailbox", {profileId, QString{}, 50u}},
           {"GetSyncStatus", {}},
           {"GetInboxPreferences", {}},
           {"SetInboxPreferences", {profileId, receipt, 1ULL, 5u, true, false, true, QStringLiteral("message")}},
           {"SetSyncSettings", {profileId, receipt, 1ULL, 5u, true, false}},
           {"GetUnifiedInbox", {50u}},
           {"GetMailboxPage", {profileId, QString{}, 0LL, QString{}, 50u}},
           {"GetUnifiedPage", {QStringLiteral("sent"), 0LL, QString{}, 50u}},
           {"ListSearchFolders", {profileId, receipt, 1ULL}},
           {"SearchMessages", {QVariantMap{{"text", "private"}}, 0LL, QString{}, 50u}},
           {"CancelSearch", {}},
           {"SetVisibleMessage", {profileId, receipt, 1ULL, profileId, profileId}},
           {"GetMailboxOptions", {profileId, receipt, 1ULL}},
           {"SetMailboxOptions", {profileId, receipt, 1ULL, 1ULL, QVariantMap{}}},
           {"ListSmartMailboxes", {}},
           {"SaveSmartMailbox", {QString{}, 0ULL, "Personal", QVariantMap{{"text", "private"}}}},
           {"DeleteSmartMailbox", {profileId, 1ULL}},
           {"ReadMessage", {profileId, receipt, 1ULL, uuid(), uuid()}},
           {"CheckAttachments", {profileId, receipt, 1ULL, uuid(), uuid()}},
           {"DownloadAttachment", {uuid(), profileId, receipt, 1ULL, uuid(), uuid(), uuid()}},
           {"CancelAttachment", {uuid()}},
           {"RequestFolderSync", {uuid(), profileId, receipt, 1ULL, QStringLiteral("trash"), false}},
           {"GetRecipientHistory", {profileId, receipt, 1ULL}},
           {"UpdateRecipientHistory", {profileId, receipt, 1ULL, "clear", QString{}}},
           {"ListTemplates", {profileId, receipt, 1ULL}},
           {"SaveTemplate", {profileId, receipt, 1ULL, QVariantMap{}}},
           {"DeleteTemplate", {profileId, receipt, 1ULL, uuid(), 1ULL}},
           {"GetIdentities", {profileId, receipt, 1ULL}},
           {"SetDefaultIdentity", {profileId, receipt, 1ULL, uuid()}},
           {"SetSignature", {profileId, receipt, 1ULL, uuid(), QVariantMap{}}},
           {"SetInboxFolder", {profileId, receipt, 1ULL, uuid(), true}},
           {"SetSnooze", {profileId, receipt, 1ULL, uuid(), uuid(), 0LL, 2000000040000LL}},
           {"RequestSync", {uuid(), profileId, receipt, 1ULL}}}) {
    reply = invoke(strangerConnection, query.first, query.second);
    QCOMPARE(reply.errorName(),
             QStringLiteral("org.hyprshelld.Email1.Error.NotAuthorized"));
  }
  QVERIFY(strangerConnection.unregisterService(appName));

  QVERIFY(accountsConnection.unregisterService(
      QStringLiteral("org.hyprshelld.Accounts1")));
  reply = invoke(accountsConnection, QStringLiteral("PrepareProfilePause"),
                 {uuid(), profileId, receipt,
                  QVariant::fromValue<qulonglong>(2)});
  QCOMPARE(reply.type(), QDBusMessage::ErrorMessage);
  QCOMPARE(reply.errorName(),
           QStringLiteral("org.hyprshelld.Email1.Error.NotAuthorized"));

  serviceConnection.unregisterService(QString::fromLatin1(emailBusName));
  serviceConnection.unregisterObject(QString::fromLatin1(emailObjectPath));
  configConnection.unregisterService(QStringLiteral("org.hyprshelld.Config1"));
  QDBusConnection::disconnectFromBus(serviceConnectionName);
  QDBusConnection::disconnectFromBus(accountsConnectionName);
  QDBusConnection::disconnectFromBus(configConnectionName);
  QDBusConnection::disconnectFromBus(strangerConnectionName);
}

void EmaildAuthorizationTest::draftsRequireCurrentVerifiedApplication() {
  QTemporaryDir temporary;
  QVERIFY(temporary.isValid());
  EmailStorage storage(temporary.filePath(QStringLiteral("emaild")));
  QVERIFY(storage.open().ok());
  const QString appName = QStringLiteral("org.hyprshelld.EmailApp1");
  const QString engineName = QStringLiteral("draft-engine");
  const QString editorName = QStringLiteral("draft-editor");
  const QString otherName = QStringLiteral("draft-other");
  auto engine =
      QDBusConnection::connectToBus(QDBusConnection::SessionBus, engineName);
  auto editor =
      QDBusConnection::connectToBus(QDBusConnection::SessionBus, editorName);
  auto other =
      QDBusConnection::connectToBus(QDBusConnection::SessionBus, otherName);
  QVERIFY(engine.isConnected() && editor.isConnected() && other.isConnected());
  EmailEngineService service(storage, nullptr, [&](const QString &peer) {
    return peer == editor.baseService();
  });
  QVERIFY(engine.registerObject(QString::fromLatin1(emailObjectPath), &service,
                                QDBusConnection::ExportAllSlots |
                                    QDBusConnection::ExportAllSignals));
  QVERIFY(engine.registerService(QString::fromLatin1(emailBusName)));
  const auto profileId = uuid();
  const auto receipt = uuid();
  const auto draftId = uuid();
  const auto binding = bindingMap(profileId, uuid(), uuid(), receipt);
  QVERIFY(!service.ReconcileProfile(uuid(), binding).isEmpty());
  QSignalSpy changed(&service, &EmailEngineService::SnapshotChanged);

  const QVariantMap fields{
      {QStringLiteral("to"), QStringLiteral("Pat <pat@example.test>")},
      {QStringLiteral("cc"), QStringLiteral("cc@example.test")},
      {QStringLiteral("bcc"), QStringLiteral("private@example.test")},
      {QStringLiteral("subject"), QStringLiteral("Private subject")},
      {QStringLiteral("plainBody"), QStringLiteral("First line\n<plain> café")},
      {QStringLiteral("interrupted"), true}};
  const auto attachments = QStringLiteral("attachments");
  const auto count = QStringLiteral("attachmentCount");
  const auto fileId = uuid();
  const QVariantMap file{
      {QStringLiteral("id"), fileId},
      {QStringLiteral("name"), QStringLiteral("Private café.bin")},
      {QStringLiteral("data"), QByteArray("payload\0bytes", 13)}};
  const QVariantMap emptyFile{
      {QStringLiteral("id"), uuid()},
      {QStringLiteral("name"), QStringLiteral("Blank.txt")},
      {QStringLiteral("data"), QByteArray()}};
  auto initial = fields;
  initial.insert(attachments, QVariantList{file, emptyFile});
  const QVariantList scope{profileId, receipt, 1ULL};
  const QVariantList page = scope + QVariantList{0U};
  const QVariantList draft = scope + QVariantList{draftId};
  const QVariantList create = draft + QVariantList{0ULL, initial};
  const QVariantList discard = draft + QVariantList{1ULL};
  const QString save = QStringLiteral("SaveDraft");
  const QString list = QStringLiteral("ListDrafts");
  const QString query = QStringLiteral("QueryDrafts");
  const QString get = QStringLiteral("GetDraft");
  const QString remove = QStringLiteral("DiscardDraft");
  const QString removeMany = QStringLiteral("DiscardDrafts");
  const QString review = QStringLiteral("ReviewDraft");
  const QString queue = QStringLiteral("QueueDraft");
  const QString outbox = QStringLiteral("ListOutbox");
  const QString retry = QStringLiteral("RetryOutbox");
  const QString cancel = QStringLiteral("CancelOutbox");
  const QVariantMap filters{{QStringLiteral("search"), QStringLiteral("Private")},
                            {QStringLiteral("recovered"), true},
                            {attachments, true},
                            {QStringLiteral("created"), true}};
  const QVariantMap selection{{draftId, 1ULL}};
  const auto denied =
      QStringLiteral("org.hyprshelld.Email1.Error.NotAuthorized");
  const auto conflict =
      QStringLiteral("org.hyprshelld.Email1.Error.RevisionConflict");
  const auto invalid =
      QStringLiteral("org.hyprshelld.Email1.Error.InvalidRequest");
  const auto unavailable =
      QStringLiteral("org.hyprshelld.Email1.Error.ProfileUnavailable");
  const auto templateId = uuid();
  const QVariantMap invitation{{"templateId", templateId}, {"revision", 0ULL},
                               {"name", "Café invitation"}, {"subject", "Workshop details"},
                               {"plainBody", "Hello,\n<plain text>"}};
  const auto blocked = [&](const QDBusConnection &bus, const QString &error) {
    QCOMPARE(invoke(bus, "ScheduleOutbox",
                    draft + QVariantList{uuid(), QString{}, 2000000040000LL, QStringLiteral("UTC")}).errorName(),
             error == unavailable ? invalid : error);
    QCOMPARE(invoke(bus, "CancelScheduledOutbox", draft + QVariantList{uuid()}).errorName(), error);
    QCOMPARE(invoke(bus, "ListTemplates", scope).errorName(), error);
    QCOMPARE(invoke(bus, "SaveTemplate", scope + QVariantList{invitation}).errorName(), error);
    QCOMPARE(invoke(bus, "DeleteTemplate", scope + QVariantList{templateId, 1ULL}).errorName(),
             error);
    QCOMPARE(invoke(bus, list, page).errorName(), error);
    QCOMPARE(invoke(bus, query, page + QVariantList{filters}).errorName(), error);
    QCOMPARE(invoke(bus, get, draft).errorName(), error);
    QCOMPARE(invoke(bus, review, discard).errorName(), error);
    QCOMPARE(invoke(bus, queue, discard).errorName(), error);
    QCOMPARE(invoke(bus, outbox, page).errorName(), error);
    QCOMPARE(invoke(bus, retry, draft).errorName(), error);
    QCOMPARE(invoke(bus, QStringLiteral("ReviewOutbox"), draft).errorName(), error);
    if (error != unavailable) {
      QCOMPARE(invoke(bus, QStringLiteral("SendOutbox"), draft + QVariantList{uuid()}).errorName(), error);
      QCOMPARE(invoke(bus, QStringLiteral("CheckSubmission"), draft).errorName(), error);
    }
    QCOMPARE(invoke(bus, cancel, draft).errorName(), error);
    QCOMPARE(invoke(bus, save, create).errorName(), error);
    QCOMPARE(invoke(bus, remove, discard).errorName(), error);
    QCOMPARE(invoke(bus, removeMany, scope + QVariantList{selection}).errorName(),
             error);
  };
  blocked(editor, denied);
  QVERIFY(editor.registerService(appName));
  service.setAuthorityAvailable(false);
  blocked(editor,
          QStringLiteral("org.hyprshelld.Email1.Error.AuthorityUnavailable"));
  service.setAuthorityAvailable(true);

  const auto afterAuthorityRestore = changed.count();
  checkTemplates(editor, scope, invitation, service);
  QCOMPARE(changed.count(), afterAuthorityRestore);
  const auto before = storage.snapshot();
  auto layout = preferencesToVariantMap(before.preferences);
  const auto set = [&](const QDBusConnection &caller, qulonglong revision) {
    return invoke(caller, QStringLiteral("SetPreferences"), {uuid(), revision, layout});
  };
  const auto undo = QStringLiteral("undoSendSeconds");
  for (const auto &bad : QVariantList{false, QStringLiteral("5"), 5u, 10.0, -1, 15, 45}) {
    layout[undo] = bad;
    QCOMPARE(set(editor, before.revision).errorName(), invalid);
  }
  layout[undo] = 20;
  const auto reminders = QStringLiteral("attachmentReminders");
  for (const auto &bad : QVariantList{0, 1u, 1.0, QStringLiteral("false")}) {
    layout[reminders] = bad;
    QCOMPARE(set(editor, before.revision).errorName(), invalid);
  }
  layout[reminders] = false;
  layout.remove(undo);
  QCOMPARE(set(other, before.revision).errorName(), denied);
  QCOMPARE(set(editor, before.revision).errorName(), invalid);
  QCOMPARE(storage.snapshot().revision, before.revision);
  QVERIFY(storage.snapshot().preferences.attachmentReminders);
  layout[undo] = 20;
  QCOMPARE(set(other, before.revision).errorName(), denied);
  QCOMPARE(set(editor, before.revision).type(), QDBusMessage::ReplyMessage);
  QCOMPARE(storage.snapshot().preferences.undoSendSeconds, 20);
  QVERIFY(!storage.snapshot().preferences.attachmentReminders);

  // Earlier layout versions must preserve each setting they do not know.
  layout.remove(reminders);
  layout[undo] = 5;
  QCOMPARE(set(other, before.revision + 1).errorName(), denied);
  QCOMPARE(set(editor, before.revision + 1).type(), QDBusMessage::ReplyMessage);
  QCOMPARE(storage.snapshot().preferences.undoSendSeconds, 5);
  QVERIFY(!storage.snapshot().preferences.attachmentReminders);
  layout.remove(undo);
  layout[QStringLiteral("readingPane")] = QStringLiteral("hidden");
  QCOMPARE(set(editor, before.revision + 2).type(), QDBusMessage::ReplyMessage);
  QCOMPARE(storage.snapshot().preferences.readingPane, QStringLiteral("hidden"));
  QCOMPARE(storage.snapshot().preferences.undoSendSeconds, 5);
  QVERIFY(!storage.snapshot().preferences.attachmentReminders);
  changed.clear();

  auto malformed = fields;
  malformed[QStringLiteral("interrupted")] = QStringLiteral("true");
  QCOMPARE(
      invoke(editor, save, draft + QVariantList{0ULL, malformed}).errorName(),
      invalid);
  malformed = fields;
  malformed.insert(QStringLiteral("extra"), QStringLiteral("unexpected"));
  QCOMPARE(
      invoke(editor, save, draft + QVariantList{0ULL, malformed}).errorName(),
      invalid);
  malformed = fields;
  malformed[QStringLiteral("to")] = QStringLiteral("bad\nrecipient");
  QCOMPARE(
      invoke(editor, save, draft + QVariantList{0ULL, malformed}).errorName(),
      invalid);
  auto reply = invoke(editor, save, create);
  QCOMPARE(reply.type(), QDBusMessage::ReplyMessage);
  QCOMPARE(reply.signature(), QStringLiteral("t"));
  QCOMPARE(reply.arguments().value(0).toULongLong(), 1ULL);
  // Neither the unique name alone nor ownership of the well-known name
  // alone is sufficient, including after an ownership change.
  QVERIFY(editor.unregisterService(appName));
  QVERIFY(other.registerService(appName));
  blocked(editor, denied);
  blocked(other, denied);
  QVERIFY(other.unregisterService(appName));
  QVERIFY(editor.registerService(appName));
  reply = invoke(editor, list, page);
  QCOMPARE(reply.type(), QDBusMessage::ReplyMessage);
  const auto result = qdbus_cast<QVariantMap>(reply.arguments().value(0));
  QCOMPARE(result.size(), 2);
  QCOMPARE(result.value(QStringLiteral("hasMore")), QVariant(false));
  const auto items =
      qdbus_cast<QVariantList>(result.value(QStringLiteral("items")));
  QCOMPARE(items.size(), 1);
  const auto summary = qdbus_cast<QVariantMap>(items.first());
  QCOMPARE(summary.size(), 7);
  QCOMPARE(summary.value(count).metaType().id(), QMetaType::UInt);
  QCOMPARE(summary.value(count).toUInt(), 2U);
  QVERIFY(!summary.contains(attachments));
  QCOMPARE(summary.value(QStringLiteral("draftId")), QVariant(draftId));
  QCOMPARE(summary.value(QStringLiteral("revision")), QVariant(1ULL));
  QCOMPARE(summary.value(QStringLiteral("updatedUtcMs")).metaType().id(),
           QMetaType::LongLong);
  QCOMPARE(summary.value(QStringLiteral("subject")),
           fields.value(QStringLiteral("subject")));
  QCOMPARE(summary.value(QStringLiteral("to")),
           fields.value(QStringLiteral("to")));
  QCOMPARE(summary.value(QStringLiteral("interrupted")), QVariant(true));
  reply = invoke(editor, query, page + QVariantList{filters});
  QCOMPARE(reply.type(), QDBusMessage::ReplyMessage);
  const auto matches = qdbus_cast<QVariantMap>(reply.arguments().value(0));
  QCOMPARE(matches.size(), 2);
  QCOMPARE(matches.value(QStringLiteral("hasMore")), QVariant(false));
  const auto rows =
      qdbus_cast<QVariantList>(matches.value(QStringLiteral("items")));
  QCOMPARE(rows.size(), 1);
  auto match = qdbus_cast<QVariantMap>(rows.first());
  const auto created = match.take(QStringLiteral("createdUtcMs"));
  QCOMPARE(created.metaType().id(), QMetaType::LongLong);
  QVERIFY(created.toLongLong() > 0);
  QCOMPARE(match, summary);
  QCOMPARE(invoke(editor, query, {profileId, uuid(), 1ULL, 0U, filters})
               .errorName(),
           unavailable);
  QCOMPARE(invoke(editor, removeMany, {profileId, receipt, 2ULL, selection})
               .errorName(),
           unavailable);

  const auto rejectQuery = [&](const QVariantMap &values) {
    const auto rejection = invoke(editor, query, page + QVariantList{values});
    QCOMPARE(rejection.errorName(), invalid);
    QVERIFY(!rejection.errorMessage().contains(QStringLiteral("Private")));
  };
  auto badQuery = filters;
  badQuery.insert(QStringLiteral("extra"), true);
  rejectQuery(badQuery);
  badQuery.remove(QStringLiteral("recovered"));
  rejectQuery(badQuery);
  for (auto it = filters.cbegin(); it != filters.cend(); ++it) {
    badQuery = filters;
    badQuery[it.key()] = 1U;
    rejectQuery(badQuery);
  }
  for (const auto &text : {QStringLiteral("Private\nquery"),
                           QStringLiteral("Private\u2028query"),
                           QString(257, QChar('x'))}) {
    badQuery = filters;
    badQuery[QStringLiteral("search")] = text;
    rejectQuery(badQuery);
  }
  const auto rejectSelection = [&](const QVariantMap &values) {
    const auto rejection =
        invoke(editor, removeMany, scope + QVariantList{values});
    QCOMPARE(rejection.errorName(), invalid);
    QVERIFY(!rejection.errorMessage().contains(draftId));
  };
  rejectSelection({});
  rejectSelection({{QStringLiteral("invalid"), 1ULL}});
  rejectSelection({{draftId, 1U}});
  rejectSelection({{draftId, 1LL}});
  rejectSelection({{draftId, QStringLiteral("1")}});
  rejectSelection({{draftId, 0ULL}});
  rejectSelection({{draftId, std::numeric_limits<qulonglong>::max()}});
  auto tooManyDrafts = selection;
  for (int i = 0; i < 50; ++i)
    tooManyDrafts.insert(uuid(), 1ULL);
  rejectSelection(tooManyDrafts);

  reply = invoke(editor, get, draft);
  QCOMPARE(reply.type(), QDBusMessage::ReplyMessage);
  auto opened = qdbus_cast<QVariantMap>(reply.arguments().value(0));
  const auto checkFiles = [&](const QVariant &wire, const QVariantList &files) {
    const auto received = qdbus_cast<QVariantList>(wire);
    QCOMPARE(received.size(), files.size());
    for (qsizetype i = 0; i < received.size(); ++i) {
      const auto entry = qdbus_cast<QVariantMap>(received[i]);
      QCOMPARE(entry.value(QStringLiteral("data")).metaType().id(),
               QMetaType::QByteArray);
      QVERIFY(entry == files[i].toMap());
    }
  };
  checkFiles(opened.take(attachments), {file, emptyFile});
  auto expected = summary;
  expected.insert(fields);
  QCOMPARE(opened, expected);
  QCOMPARE(changed.count(), 0);
  const auto snapshot = service.GetSnapshot();
  const auto profiles = snapshot.value(QStringLiteral("profiles")).toList();
  QCOMPARE(profiles.size(), 1);
  QCOMPARE(profiles.first().toMap().value(QStringLiteral("dirtyDraftCount")),
           QVariant(1ULL));
  const auto rendered = QDebug::toString(snapshot);
  QVERIFY(!rendered.contains(draftId));
  QVERIFY(!rendered.contains(fileId));
  QVERIFY(!rendered.contains(file.value(QStringLiteral("name")).toString()));
  QVERIFY(!rendered.contains(QStringLiteral("payload")));
  QVERIFY(!rendered.contains(QStringLiteral("First line")));
  for (const auto &field : fields) {
    if (field.metaType().id() == QMetaType::QString)
      QVERIFY(!rendered.contains(field.toString()));
  }

  QCOMPARE(invoke(editor, get, {profileId, uuid(), 1ULL, draftId}).errorName(),
           unavailable);
  QCOMPARE(invoke(editor, get, {profileId, receipt, 2ULL, draftId}).errorName(),
           unavailable);
  QCOMPARE(invoke(editor, save, create).errorName(), conflict);
  // Invalid arrays and malformed references must never be interpreted as a
  // request to remove the saved files.
  const auto rejectAttachments = [&](const QVariant &value) {
    auto bad = fields;
    bad.insert(attachments, value);
    const auto rejection = invoke(editor, save, draft + QVariantList{1ULL, bad});
    QCOMPARE(rejection.errorName(), invalid);
    QVERIFY(!rejection.errorMessage().contains(fileId));
    QVERIFY(!rejection.errorMessage().contains(QStringLiteral("Private")));
    QVERIFY(!rejection.errorMessage().contains(QStringLiteral("payload")));
  };
  const QVariantMap retain{{QStringLiteral("id"), fileId}};
  rejectAttachments(QStringList{});
  rejectAttachments(QVariantList{fileId});
  rejectAttachments(QVariantList{retain, retain});
  rejectAttachments(QVariantList{QVariantMap{{"id", "not-a-uuid"}}});
  rejectAttachments(QVariantList{QVariantMap{{"id", fileId}, {"name", "Private"}}});
  auto badFile = file;
  badFile[QStringLiteral("data")] = QStringLiteral("payload");
  rejectAttachments(QVariantList{badFile});
  badFile = file;
  badFile[QStringLiteral("name")] = QStringLiteral("../Private");
  rejectAttachments(QVariantList{badFile});
  badFile = file;
  badFile.insert(QStringLiteral("path"), QStringLiteral("Private"));
  rejectAttachments(QVariantList{badFile});
  QVariantList tooMany;
  for (int i = 0; i <= HyprShelld::EmailAttachment::maxFiles; ++i)
    tooMany.append(QVariantMap{{QStringLiteral("id"), uuid()}});
  rejectAttachments(tooMany);

  // A text-only save by an earlier editor must preserve all files.
  auto finished = fields;
  finished[QStringLiteral("interrupted")] = false;
  finished[QStringLiteral("plainBody")] = QStringLiteral("Final version.");
  reply = invoke(editor, save, draft + QVariantList{1ULL, finished});
  QCOMPARE(reply.arguments().value(0).toULongLong(), 2ULL);
  QCOMPARE(invoke(editor, remove, discard).errorName(), conflict);
  reply = invoke(editor, get, draft);
  const auto current = qdbus_cast<QVariantMap>(reply.arguments().value(0));
  QCOMPARE(current.value(QStringLiteral("interrupted")), QVariant(false));
  QCOMPARE(current.value(QStringLiteral("plainBody")),
           finished.value(QStringLiteral("plainBody")));
  checkFiles(current.value(attachments), {file, emptyFile});
  finished.insert(attachments, QVariantList{retain});
  reply = invoke(editor, save, draft + QVariantList{2ULL, finished});
  QCOMPARE(reply.arguments().value(0).toULongLong(), 3ULL);
  reply = invoke(editor, get, draft);
  checkFiles(qdbus_cast<QVariantMap>(reply.arguments().value(0)).value(attachments),
             {file});
  finished.insert(attachments, QVariantList{});
  reply = invoke(editor, save, draft + QVariantList{3ULL, finished});
  QCOMPARE(reply.arguments().value(0).toULongLong(), 4ULL);
  reply = invoke(editor, get, draft);
  const auto cleared = qdbus_cast<QVariantMap>(reply.arguments().value(0));
  QCOMPARE(cleared.value(count), QVariant(0U));
  QVERIFY(cleared.contains(attachments));
  checkFiles(cleared.value(attachments), {});
  reply = invoke(editor, remove, draft + QVariantList{4ULL});
  QCOMPARE(reply.arguments().value(0), QVariant(true));
  QCOMPARE(invoke(editor, get, draft).errorName(),
           QStringLiteral("org.hyprshelld.Email1.Error.NotFound"));
  // Only discard the reviewed revisions, even if one of them has since changed.
  const auto secondId = uuid();
  const auto second = scope + QVariantList{secondId};
  QCOMPARE(invoke(editor, save, create).arguments().value(0), QVariant(1ULL));
  QCOMPARE(invoke(editor, save, second + QVariantList{0ULL, fields})
               .arguments().value(0),
           QVariant(1ULL));
  auto batch = selection;
  batch.insert(secondId, 1ULL);
  QCOMPARE(invoke(editor, save, second + QVariantList{1ULL, finished})
               .arguments().value(0),
           QVariant(2ULL));
  reply = invoke(editor, removeMany, scope + QVariantList{batch});
  QCOMPARE(reply.errorName(), conflict);
  QVERIFY(!reply.errorMessage().contains(secondId));
  reply = invoke(editor, get, draft);
  checkFiles(qdbus_cast<QVariantMap>(reply.arguments().value(0)).value(attachments),
             {file, emptyFile});
  batch[secondId] = 2ULL;
  reply = invoke(editor, removeMany, scope + QVariantList{batch});
  QCOMPARE(reply.arguments().value(0), QVariant(true));
  for (const auto &removed : {draft, second})
    QCOMPARE(invoke(editor, get, removed).errorName(),
             QStringLiteral("org.hyprshelld.Email1.Error.NotFound"));
  // Neither the queue acknowledgement nor the list copies the reviewed
  // Bcc, body or attachment payload. Replaying a lost reply is idempotent.
  const auto sender = HyprShelld::EmailIdentity::make(u"smtp", u"sender@example.test", {}, true);
  QVERIFY(sender);
  QVERIFY(storage.replaceIdentities({profileId, receipt, 1}, {*sender}, true).ok());
  initial.insert(QStringLiteral("identityId"), sender->id);
  QCOMPARE(invoke(editor, save, draft + QVariantList{0ULL, initial}).arguments().value(0),
           QVariant(1ULL));
  const auto checked = qdbus_cast<QVariantMap>(
      invoke(editor, review, discard).arguments().value(0));
  QCOMPARE(checked.value(QStringLiteral("bcc")), fields.value(QStringLiteral("bcc")));
  const auto reviewedFiles = qdbus_cast<QVariantList>(checked.value(attachments));
  QCOMPARE(reviewedFiles.size(), 2);
  const auto metadata = qdbus_cast<QVariantMap>(reviewedFiles.first());
  QCOMPARE(metadata.size(), 2);
  QCOMPARE(metadata.value(QStringLiteral("name")), file.value(QStringLiteral("name")));
  QCOMPARE(metadata.value(QStringLiteral("size")), QVariant(13U));
  QCOMPARE(invoke(editor, queue, draft + QVariantList{2ULL}).errorName(), conflict);
  const auto queued = qdbus_cast<QVariantMap>(
      invoke(editor, queue, discard).arguments().value(0));
  QCOMPARE(queued.size(), 3);
  QCOMPARE(queued.value(QStringLiteral("state")).toString(), QStringLiteral("queued"));
  QCOMPARE(qdbus_cast<QVariantMap>(invoke(editor, queue, discard).arguments().value(0)), queued);
  const auto key = queued.value(QStringLiteral("outboxId")).toString();
  QVERIFY(!QUuid(key).isNull());
  const auto action = scope + QVariantList{key};
  for (const auto &method : {retry, cancel}) {
    QCOMPARE(invoke(other, method, action).errorName(), denied);
    QCOMPARE(invoke(editor, method, {profileId, receipt, 2ULL, key}).errorName(), unavailable);
    QCOMPARE(invoke(editor, method, {profileId, uuid(), 1ULL, key}).errorName(), unavailable);
  }
  QCOMPARE(qdbus_cast<QVariantMap>(invoke(editor, retry, action).arguments().value(0)), queued);
  const auto pending = qdbus_cast<QVariantMap>(invoke(editor, outbox, page).arguments().value(0));
  const auto outboxRows = qdbus_cast<QVariantList>(pending.value(QStringLiteral("items")));
  QCOMPARE(outboxRows.size(), 1);
  const auto entry = qdbus_cast<QVariantMap>(outboxRows.first());
  QCOMPARE(entry.value(QStringLiteral("outboxId")).toString(), key);
  QCOMPARE(entry.value(count), QVariant(2U));
  for (const auto &name : {"cc", "bcc", "plainBody", "identityAddress", "attachments"})
    QVERIFY(!entry.contains(QString::fromLatin1(name)));
  const auto publicState = QDebug::toString(service.GetSnapshot());
  QVERIFY(!publicState.contains(key) && !publicState.contains(draftId) &&
          !publicState.contains(fields.value(QStringLiteral("bcc")).toString()));
  QCOMPARE(invoke(editor, cancel, action).arguments().value(0), QVariant(2ULL));
  QCOMPARE(invoke(editor, queue, discard).errorName(), conflict);
  reply = invoke(editor, get, draft);
  auto returned = qdbus_cast<QVariantMap>(reply.arguments().value(0));
  checkFiles(returned.take(attachments), {file, emptyFile});
  QCOMPARE(returned.value(QStringLiteral("bcc")), fields.value(QStringLiteral("bcc")));
  QCOMPARE(returned.value(QStringLiteral("revision")), QVariant(2ULL));
  QCOMPARE(changed.count(), 0);
  const auto request = uuid();
  QVERIFY(storage.prepareDisable(request, 1).ok());
  blocked(editor, unavailable);
  QVERIFY(storage.cancelDisable(request, 1).ok());
  QVERIFY(storage.prepareProfilePause(profileId, receipt, 2).ok());
  blocked(editor, unavailable);

  engine.unregisterObject(QString::fromLatin1(emailObjectPath));
  QDBusConnection::disconnectFromBus(engineName);
  QDBusConnection::disconnectFromBus(editorName);
  QDBusConnection::disconnectFromBus(otherName);
}

void EmaildAuthorizationTest::scheduledDelivery_data() {
  QTest::addColumn<QString>("scenario");
  for (const auto *name : {"due", "same-minute", "reads-busy", "restart-late", "sleep", "worker-rejected",
                           "offline-expired", "offline-late", "offline-reconnect", "offline-two-accounts",
                           "offline-cancel", "offline-reschedule", "offline-sleep", "offline-revoked",
                           "offline-same-minute", "offline-next-expired",
                           "lease-failed", "cancel-race", "reschedule-race", "authority-lost"})
    QTest::newRow(name) << QString::fromLatin1(name);
}

void EmaildAuthorizationTest::scheduledDelivery() {
  QFETCH(QString, scenario);
  QTemporaryDir temporary;
  QVERIFY(temporary.isValid());
  qint64 now = 1900000020000LL;
  const auto due = now + 120000;
  int clockReads = 0;
  EmailStorage storage(temporary.filePath("emaild"), {}, [&] {
    ++clockReads;
    return now;
  });
  QVERIFY(storage.open().ok());
  const EmailProfileBinding binding{
      .profileId = uuid(), .accountId = uuid(), .serviceConnectionId = uuid(),
      .providerId = QStringLiteral("google"), .displayName = QStringLiteral("Studio"),
      .adapterKind = QStringLiteral("gmail-api"), .bindingReceipt = uuid(),
      .bindingGeneration = 1, .activationState = QStringLiteral("active"), .backgroundEnabled = true};
  QVERIFY(storage.reconcileProfile(binding).ok());
  const ProfileScope scope{binding.profileId, binding.bindingReceipt, 1};
  const auto sender = HyprShelld::EmailIdentity::make(u"gmail", u"studio@example.test", {}, true);
  QVERIFY(sender && storage.replaceIdentities(scope, {*sender}, true).ok());
  const LocalDraft draft{.draftId = uuid(), .to = QStringLiteral("recipient@example.test"),
                         .bcc = QStringLiteral("blind@example.test"), .identityId = sender->id,
                         .identitySpecified = true};
  QVERIFY(storage.saveDraft(scope, draft).ok());
  const auto key = storage.queueDraft(scope, {draft.draftId, 1}).entry.outboxId;
  QVERIFY(!key.isEmpty());
  const auto hint = storage.rootPath() + QStringLiteral("/background");
  auto engine = QDBusConnection::connectToBus(QDBusConnection::SessionBus, uuid());
  auto editor = QDBusConnection::connectToBus(QDBusConnection::SessionBus, uuid());
  const auto appName = QStringLiteral("org.hyprshelld.EmailApp1");
  const auto engineName = QString::fromLatin1(emailBusName);
  const auto path = QString::fromLatin1(emailObjectPath);
  const auto release = qScopeGuard([&] {
    editor.unregisterService(appName);
    engine.unregisterService(engineName);
    QDBusConnection::disconnectFromBus(editor.name());
    QDBusConnection::disconnectFromBus(engine.name());
  });
  QVERIFY(editor.registerService(appName));
  QVERIFY(engine.registerService(engineName));
  const QVariantList item{scope.profileId, scope.bindingReceipt, 1ULL, key};
  const auto review = [&] {
    const auto reply = invoke(editor, "ReviewOutbox", item);
    return qdbus_cast<QVariantMap>(reply.arguments().value(0));
  };
  const auto schedule = [&](const QVariantMap &checked, qint64 at) {
    return invoke(editor, "ScheduleOutbox",
                  item + QVariantList{checked.value("confirmation"), checked.value("scheduleId").toString(),
                                      at, QStringLiteral("America/New_York")});
  };
  const auto app = [&](const QString &peer) { return peer == editor.baseService(); };
  QList<MailboxTarget> jobs;
  QList<EmailEngineService::SyncCompletion> reads;
  EmailEngineService::SyncCompletion finish;
  const auto worker = [&](EmailProfileBinding, MailboxTarget target, EmailEngineService::SyncCompletion done) {
    if (target.read) {
      reads.append(std::move(done));
      return true;
    }
    jobs.append(target);
    finish = std::move(done);
    return scenario != u"worker-rejected";
  };
  QString approval;
  {
    EmailEngineService first(storage, nullptr, app);
    first.setSyncRuntime(worker, {});
    QVERIFY(engine.registerObject(path, &first, QDBusConnection::ExportAllSlots));
    const auto remove = qScopeGuard([&] { engine.unregisterObject(path); });
    const auto checked = review();
    QVERIFY(checked.contains("confirmation"));
    QCOMPARE(schedule(checked, due - 60000).type(), QDBusMessage::ReplyMessage);
    QCOMPARE(schedule(checked, due).type(), QDBusMessage::ErrorMessage);
    QVERIFY(QFileInfo::exists(hint));
    const auto earlier = review();
    QVERIFY(!earlier.value("scheduleId").toString().isEmpty());
    QCOMPARE(invoke(editor, "SendOutbox", item + QVariantList{earlier.value("confirmation")}).type(),
             QDBusMessage::ErrorMessage);
    QCOMPARE(schedule(review(), due).type(), QDBusMessage::ReplyMessage);
    approval = storage.nextScheduledSend(scope).next.value_or(ScheduledSend{}).scheduleId;
    QVERIFY(!approval.isEmpty() && approval != earlier.value("scheduleId"));
    QCOMPARE(invoke(editor, "CancelScheduledOutbox", item + QVariantList{earlier.value("scheduleId")}).type(),
             QDBusMessage::ErrorMessage);
    QCOMPARE(invoke(editor, "CancelOutbox", item).type(), QDBusMessage::ErrorMessage);
    QVERIFY(jobs.isEmpty());
  }

  QSet<QString> remaining{key};
  ProfileScope second;
  QString secondKey;
  if (scenario == u"offline-two-accounts") {
    auto other = binding;
    other.profileId = uuid();
    other.accountId = uuid();
    other.serviceConnectionId = uuid();
    other.bindingReceipt = uuid();
    second = {other.profileId, other.bindingReceipt, 1};
    QVERIFY(storage.reconcileProfile(other).ok());
    QVERIFY(storage.replaceIdentities(second, {*sender}, true).ok());
    QVERIFY(storage.saveDraft(second, draft).ok());
    secondKey = storage.queueDraft(second, {draft.draftId, 1}).entry.outboxId;
    QVERIFY(storage.scheduleOutbox(second, secondKey, {}, due, QStringLiteral("UTC")).ok());
  }
  if (scenario.endsWith(u"same-minute") || scenario == u"offline-next-expired") {
    const int extra = scenario == u"offline-next-expired" ? 1 : 4;
    for (int i = 0; i < extra; ++i) {
      auto another = draft;
      another.draftId = uuid();
      QVERIFY(storage.saveDraft(scope, another).ok());
      const auto id = storage.queueDraft(scope, {another.draftId, 1}).entry.outboxId;
      QVERIFY(storage.scheduleOutbox(scope, id, {}, due, QStringLiteral("UTC")).ok());
      remaining.insert(id);
    }
  }
  storage.close();
  QVERIFY(storage.open().ok());
  now = scenario == u"restart-late" ? due + 1 : due - 10000;
  EmailEngineService service(storage, nullptr, app);
  const bool offline = scenario.startsWith(u"offline-");
  service.setSyncConditions({.online = !offline, .sleeping = scenario == u"sleep"});
  service.setSyncRuntime(worker, {});
  QSignalSpy notifications(&service, &EmailEngineService::OutboxChanged);
  QVERIFY(engine.registerObject(path, &service, QDBusConnection::ExportAllSlots));
  const auto remove = qScopeGuard([&] { engine.unregisterObject(path); });
  if (scenario == u"authority-lost")
    service.setAuthorityAvailable(false);
  if (scenario == u"reads-busy") {
    // Four concurrent uncached reads leave no slot for a submission.
    for (int index = 0; index < 4; ++index) {
      const EmailProfileBinding other{
          .profileId = uuid(), .accountId = uuid(), .serviceConnectionId = uuid(),
          .providerId = QStringLiteral("fixture"), .displayName = QStringLiteral("Reader"),
          .adapterKind = QStringLiteral("imap-smtp"), .bindingReceipt = uuid(),
          .bindingGeneration = 1, .activationState = QStringLiteral("active")};
      QVERIFY(storage.reconcileProfile(other).ok());
      const ImapFolderInventoryEntry inbox{
          .folderId = uuid(), .serverIdentity = QStringLiteral("INBOX"), .delimiter = QStringLiteral("/"),
          .selectable = true, .subscribed = true, .specialUse = QStringLiteral("inbox"),
          .uidValidity = 41, .uidNext = 2};
      QVERIFY(storage.replaceImapFolderInventory(other.profileId, other.bindingReceipt, 1, {inbox}).ok());
      const ImapMessageEnvelope envelope{
          .messageId = uuid(), .uid = 1, .internalDateUtcMs = now, .rfcSize = 100,
          .rfcMessageId = QStringLiteral("<1@example.test>"), .sender = QStringLiteral("Studio"),
          .recipients = {QStringLiteral("reader@example.test")}, .subject = QStringLiteral("Read")};
      const ImapEnvelopeBatch batch{.folderId = inbox.folderId, .uidValidity = 41, .uidNext = 2,
                                    .cursor = QStringLiteral("cursor"), .messages = {envelope}};
      QVERIFY(storage.applyImapEnvelopeBatch(other.profileId, other.bindingReceipt, 1, batch).ok());
      auto call = QDBusMessage::createMethodCall(engineName, path, engineName, QStringLiteral("ReadMessage"));
      call.setArguments({other.profileId, other.bindingReceipt, 1ULL, inbox.folderId, envelope.messageId});
      editor.asyncCall(call);
    }
    QTRY_COMPARE(reads.size(), 4);
  }
  now = due + 500;
  if (scenario == u"sleep")
    service.setSyncConditions({.online = true});
  if (scenario == u"authority-lost")
    service.setAuthorityAvailable(true);
  // Reconcile twice, as on simultaneous account and configuration changes.
  emit service.SnapshotChanged(storage.snapshot().revision);
  emit service.SnapshotChanged(storage.snapshot().revision);
  if (offline) {
    clockReads = 0;
    QTest::qWait(60);
    QVERIFY(clockReads < 10); // A due approval must not rearm a zero-delay timer.
    QVERIFY(jobs.isEmpty() && notifications.isEmpty());
    QCOMPARE(storage.listOutbox(scope, 0).entries.size(), remaining.size());
    QVERIFY(storage.nextScheduledSend(scope).next);
    if (remaining.size() == 1)
      QCOMPARE(storage.nextScheduledSend(scope).next->scheduleId, approval);
    now = due + 5000;
    if (scenario == u"offline-reschedule" || scenario == u"offline-cancel") {
      if (scenario == u"offline-reschedule")
        QCOMPARE(schedule(review(), due + 60000).type(), QDBusMessage::ReplyMessage);
      else
        QCOMPARE(invoke(editor, "CancelScheduledOutbox", item + QVariantList{approval}).type(),
                 QDBusMessage::ReplyMessage);
      service.setSyncConditions({.online = true});
      QTest::qWait(50);
      QVERIFY(jobs.isEmpty());
      const auto next = storage.nextScheduledSend(scope).next;
      if (scenario == u"offline-reschedule")
        QVERIFY(next && next->scheduleId != approval && next->scheduledUtcMs == due + 60000);
      else
        QVERIFY(!next && storage.listDrafts(scope, 0, 50).drafts.size() == 1);
      return;
    }
    if (scenario == u"offline-expired") {
      now = due + 59900;
      emit service.SnapshotChanged(storage.snapshot().revision);
      now = due + 60000;
      QTRY_VERIFY_WITH_TIMEOUT(!notifications.isEmpty(), 1000);
    } else {
      if (scenario == u"offline-sleep")
        service.setSyncConditions({.sleeping = true});
      if (scenario == u"offline-revoked") {
        service.setAuthorityAvailable(false);
        service.setAuthorityAvailable(true);
      }
      if (scenario == u"offline-late")
        now = due + 61000;
      service.setSyncConditions({.online = true});
    }
    if (scenario == u"offline-two-accounts") {
      QTRY_COMPARE(jobs.size(), 2);
      QSet<QString> expected{key, secondKey};
      for (const auto &job : std::as_const(jobs)) {
        const auto op = job.submission;
        QVERIFY(op && expected.remove(op->outboxId));
        QVERIFY(storage.beginSubmission(op->outboxId == key ? scope : second, op->outboxId,
                                        true, op->scheduleId).ok());
      }
      return;
    }
    if (scenario == u"offline-next-expired") {
      QTRY_COMPARE(jobs.size(), 1);
      const auto op = jobs.first().submission;
      QVERIFY(op && storage.beginSubmission(scope, op->outboxId, true, op->scheduleId).ok());
      now = due + 60000;
      finish({.state = QStringLiteral("metadata-ready"), .submissionState = QStringLiteral("unknown")});
      QTRY_VERIFY(!storage.nextScheduledSend(scope).next);
      QCOMPARE(jobs.size(), 1);
      const auto entries = storage.listOutbox(scope, 0).entries;
      QVERIFY(std::any_of(entries.begin(), entries.end(), [](const auto &entry) { return entry.scheduleHeld; }));
      return;
    }
  }
  if (scenario == u"restart-late" || scenario == u"offline-expired" || scenario == u"offline-late" ||
      scenario == u"offline-sleep" || scenario == u"offline-revoked" || scenario == u"sleep" ||
      scenario == u"authority-lost" || scenario == u"worker-rejected") {
    QTRY_VERIFY(!notifications.isEmpty());
    QCOMPARE(jobs.size(), scenario == u"worker-rejected" ? 1 : 0);
    QVERIFY(storage.listOutbox(scope, 0).entries.first().scheduleHeld);
    QVERIFY(!storage.nextScheduledSend(scope).next);
    QVERIFY(!QFileInfo::exists(hint));
    return;
  }
  if (scenario.endsWith(u"same-minute")) {
    for (int count = 1; count <= 5; ++count) {
      QTRY_COMPARE(jobs.size(), count);
      const auto op = jobs.last().submission;
      QVERIFY(op && remaining.remove(op->outboxId));
      QVERIFY(storage.beginSubmission(scope, op->outboxId, true, op->scheduleId).ok());
      emit service.SnapshotChanged(storage.snapshot().revision);
      finish({.state = QStringLiteral("metadata-ready"), .submissionState = QStringLiteral("unknown")});
    }
    QTRY_COMPARE(notifications.size(), 10); // One start and end for each delivery.
    QVERIFY(!QFileInfo::exists(hint));
    QVERIFY(remaining.isEmpty());
    QVERIFY(!storage.nextScheduledSend(scope).next);
    QCOMPARE(jobs.size(), 5);
    return;
  }
  if (scenario == u"reads-busy") {
    QTest::qWait(80);
    QVERIFY(jobs.isEmpty());
    QCOMPARE(storage.nextScheduledSend(scope).next.value_or(ScheduledSend{}).scheduleId, approval);
    for (const auto &complete : std::as_const(reads))
      complete({QStringLiteral("cancelled"), {}});
  }
  QTRY_COMPARE(jobs.size(), 1);
  if (scenario == u"offline-reconnect") {
    service.setSyncConditions({.online = false});
    service.setSyncConditions({.online = true});
    QTest::qWait(50);
    QCOMPARE(jobs.size(), 1);
  }
  const auto op = jobs.first().submission;
  QVERIFY(op && op->action == OutboxOperation::Action::Send);
  QCOMPARE(op->scheduleId, approval);
  QCOMPARE(op->outboxId, key);
  emit service.SnapshotChanged(storage.snapshot().revision);
  if (scenario == u"cancel-race") {
    QCOMPARE(invoke(editor, "CancelScheduledOutbox", item + QVariantList{approval}).type(),
             QDBusMessage::ReplyMessage);
    QCOMPARE(storage.listDrafts(scope, 0, 50).drafts.size(), 1);
  } else if (scenario == u"reschedule-race") {
    QCOMPARE(schedule(review(), due + 60000).type(), QDBusMessage::ReplyMessage);
  }
  if (scenario != u"lease-failed") {
    QCOMPARE(storage.beginSubmission(scope, key, true, approval).ok(),
             scenario == u"due" || scenario == u"reads-busy" || scenario == u"offline-reconnect");
    QVERIFY(!storage.beginSubmission(scope, key, true, approval).ok());
  }
  notifications.clear();
  finish({QStringLiteral("degraded"), QStringLiteral("credential-unavailable")});
  QTRY_VERIFY(!notifications.isEmpty());
  QCOMPARE(jobs.size(), 1);
  const auto next = storage.nextScheduledSend(scope);
  QVERIFY(next.ok());
  if (scenario == u"reschedule-race") {
    QVERIFY(next.next && next.next->scheduleId != approval);
    QCOMPARE(next.next->scheduledUtcMs, due + 60000);
  } else {
    QVERIFY(!next.next);
    QVERIFY(!QFileInfo::exists(hint));
    if (scenario == u"lease-failed")
      QVERIFY(storage.listOutbox(scope, 0).entries.first().scheduleHeld);
    if (scenario == u"due" || scenario == u"reads-busy" || scenario == u"offline-reconnect")
      QCOMPARE(storage.listOutbox(scope, 0).entries.first().state, QStringLiteral("unknown"));
  }
}

QTEST_GUILESS_MAIN(EmaildAuthorizationTest)
#include "emaild_authorization_test.moc"
