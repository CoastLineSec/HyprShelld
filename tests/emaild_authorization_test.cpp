#include "emaild/email_engine_service.h"
#include "emaild/email_storage.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QEventLoop>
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

QTEST_GUILESS_MAIN(EmaildAuthorizationTest)
#include "emaild_authorization_test.moc"
