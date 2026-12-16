#include "emaild/email_engine_service.h"
#include "emaild/email_storage.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QEventLoop>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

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

} // namespace

class EmaildAuthorizationTest final : public QObject {
  Q_OBJECT

private slots:
  void exactOwnersAndBootstrapGateAreEnforced();
  void draftsRequireCurrentVerifiedApplication();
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
  reply = invoke(strangerConnection, QStringLiteral("ListDrafts"),
                 {profileId, receipt, 1ULL, 0U});
  QCOMPARE(reply.errorName(),
           QStringLiteral("org.hyprshelld.Email1.Error.NotAuthorized"));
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
  const QVariantList scope{profileId, receipt, 1ULL};
  const QVariantList page = scope + QVariantList{0U};
  const QVariantList draft = scope + QVariantList{draftId};
  const QVariantList create = draft + QVariantList{0ULL, fields};
  const QVariantList discard = draft + QVariantList{1ULL};
  const QString save = QStringLiteral("SaveDraft");
  const QString list = QStringLiteral("ListDrafts");
  const QString get = QStringLiteral("GetDraft");
  const QString remove = QStringLiteral("DiscardDraft");
  const auto denied =
      QStringLiteral("org.hyprshelld.Email1.Error.NotAuthorized");
  const auto conflict =
      QStringLiteral("org.hyprshelld.Email1.Error.RevisionConflict");
  const auto invalid =
      QStringLiteral("org.hyprshelld.Email1.Error.InvalidRequest");
  const auto unavailable =
      QStringLiteral("org.hyprshelld.Email1.Error.ProfileUnavailable");
  const auto blocked = [&](const QDBusConnection &bus, const QString &error) {
    QCOMPARE(invoke(bus, list, page).errorName(), error);
    QCOMPARE(invoke(bus, get, draft).errorName(), error);
    QCOMPARE(invoke(bus, save, create).errorName(), error);
    QCOMPARE(invoke(bus, remove, discard).errorName(), error);
  };
  blocked(editor, denied);
  QVERIFY(editor.registerService(appName));
  service.setAuthorityAvailable(false);
  blocked(editor,
          QStringLiteral("org.hyprshelld.Email1.Error.AuthorityUnavailable"));
  service.setAuthorityAvailable(true);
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
  QCOMPARE(summary.size(), 6);
  QCOMPARE(summary.value(QStringLiteral("draftId")), QVariant(draftId));
  QCOMPARE(summary.value(QStringLiteral("revision")), QVariant(1ULL));
  QCOMPARE(summary.value(QStringLiteral("updatedUtcMs")).metaType().id(),
           QMetaType::LongLong);
  QCOMPARE(summary.value(QStringLiteral("subject")),
           fields.value(QStringLiteral("subject")));
  QCOMPARE(summary.value(QStringLiteral("to")),
           fields.value(QStringLiteral("to")));
  QCOMPARE(summary.value(QStringLiteral("interrupted")), QVariant(true));
  reply = invoke(editor, get, draft);
  QCOMPARE(reply.type(), QDBusMessage::ReplyMessage);
  const auto opened = qdbus_cast<QVariantMap>(reply.arguments().value(0));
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
  reply = invoke(editor, remove, draft + QVariantList{2ULL});
  QCOMPARE(reply.arguments().value(0), QVariant(true));
  QCOMPARE(invoke(editor, get, draft).errorName(),
           QStringLiteral("org.hyprshelld.Email1.Error.NotFound"));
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

QTEST_GUILESS_MAIN(EmaildAuthorizationTest)
#include "emaild_authorization_test.moc"
