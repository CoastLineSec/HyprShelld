#include "accountsd/email_consumer_bridge.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusReply>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QTimer>
#include <QtTest>

using namespace HyprShelld::Accounts;

namespace {
constexpr auto serviceName = "org.hyprshelld.Email1";
constexpr auto objectPath = "/org/hyprshelld/Email1";
constexpr auto interfaceName = "org.hyprshelld.Email1";
const QString driftRequest = QStringLiteral(
    "dddddddd-dddd-4ddd-8ddd-dddddddddddd");

EmailConsumerBinding binding()
{
    EmailConsumerBinding value;
    value.profileId = QStringLiteral("aaaaaaaa-aaaa-4aaa-8aaa-aaaaaaaaaaaa");
    value.accountId = QStringLiteral("bbbbbbbb-bbbb-4bbb-8bbb-bbbbbbbbbbbb");
    value.serviceConnectionId = QStringLiteral(
        "cccccccc-cccc-4ccc-8ccc-cccccccccccc");
    value.adapterKind = QStringLiteral("imap-smtp");
    value.bindingReceipt = QStringLiteral(
        "eeeeeeee-eeee-4eee-8eee-eeeeeeeeeeee");
    value.generation = 4;
    value.activationState = QStringLiteral("active");
    return value;
}

class FakeEmailEndpoint final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.Email1")
public:
    explicit FakeEmailEndpoint(QDBusConnection connection)
        : connection_(std::move(connection)) {}

public slots:
    QVariantMap ReconcileProfile(const QString &requestId,
                                 const QVariantMap &value)
    {
        const auto response = QVariantMap{
            {QStringLiteral("version"), QVariant::fromValue<quint32>(1)},
            {QStringLiteral("requestId"), requestId},
            {QStringLiteral("profileId"), value.value(QStringLiteral("profileId"))},
            {QStringLiteral("bindingReceipt"),
             value.value(QStringLiteral("bindingReceipt"))},
            {QStringLiteral("generation"), value.value(QStringLiteral("generation"))},
            {QStringLiteral("state"), QStringLiteral("reconciled")},
        };
        if (requestId == driftRequest) {
            // The reply still comes from this unique connection, but the
            // well-known authority is gone before the caller accepts it.
            connection_.unregisterService(QString::fromLatin1(serviceName));
            QTimer::singleShot(25, QCoreApplication::instance(),
                               &QCoreApplication::quit);
        }
        return response;
    }

    QVariantMap PrepareProfilePause(const QString &requestId,
                                    const QString &profileId,
                                    const QString &receipt,
                                    qulonglong generation)
    {
        return {
            {QStringLiteral("version"), QVariant::fromValue<quint32>(1)},
            {QStringLiteral("requestId"), requestId},
            {QStringLiteral("profileId"), profileId},
            {QStringLiteral("bindingReceipt"), receipt},
            {QStringLiteral("pauseGeneration"),
             QVariant::fromValue<qulonglong>(generation)},
            {QStringLiteral("state"), QStringLiteral("prepared")},
            {QStringLiteral("safeToPause"), true},
            {QStringLiteral("draftsRetained"), true},
            {QStringLiteral("outboxRetained"), true},
            {QStringLiteral("dirtyDraftCount"), QVariant::fromValue<qulonglong>(0)},
            {QStringLiteral("queuedOutboxCount"), QVariant::fromValue<qulonglong>(0)},
            {QStringLiteral("unknownSubmissionCount"), QVariant::fromValue<qulonglong>(0)},
            {QStringLiteral("pendingMutationCount"), QVariant::fromValue<qulonglong>(0)},
        };
    }

    QVariantMap RetireProfile(const QString &requestId,
                              const QString &profileId,
                              const QString &receipt,
                              qulonglong generation,
                              const QString &disposition)
    {
        return {
            {QStringLiteral("version"), QVariant::fromValue<quint32>(1)},
            {QStringLiteral("requestId"), requestId},
            {QStringLiteral("profileId"), profileId},
            {QStringLiteral("bindingReceipt"), receipt},
            {QStringLiteral("pauseGeneration"),
             QVariant::fromValue<qulonglong>(generation)},
            {QStringLiteral("disposition"), disposition},
            {QStringLiteral("state"), QStringLiteral("removed")},
            {QStringLiteral("removed"), true},
            {QStringLiteral("dirtyDraftCount"), QVariant::fromValue<qulonglong>(0)},
            {QStringLiteral("queuedOutboxCount"), QVariant::fromValue<qulonglong>(0)},
            {QStringLiteral("unknownSubmissionCount"), QVariant::fromValue<qulonglong>(0)},
            {QStringLiteral("pendingMutationCount"), QVariant::fromValue<qulonglong>(0)},
            {QStringLiteral("storedItemCount"), QVariant::fromValue<qulonglong>(0)},
            {QStringLiteral("cacheObjectCount"), QVariant::fromValue<qulonglong>(0)},
        };
    }

    bool Stop()
    {
        const bool stopped = connection_.unregisterService(
            QString::fromLatin1(serviceName));
        QTimer::singleShot(0, QCoreApplication::instance(),
                           &QCoreApplication::quit);
        return stopped;
    }

signals:
    void AuthorityChanged(bool available);

private:
    QDBusConnection connection_;
};

template<typename Result, typename Start>
Result waitFor(Start start)
{
    Result result;
    bool completed = false;
    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    start([&](Result value) {
        result = std::move(value);
        completed = true;
        loop.quit();
    });
    timeout.start(7000);
    loop.exec();
    if (!completed)
        result.errorCode = QStringLiteral("test-timeout");
    return result;
}

QString owner(const QDBusConnection &connection)
{
    if (!connection.interface()) return {};
    const QDBusReply<QString> result = connection.interface()->serviceOwner(
        QString::fromLatin1(serviceName));
    return result.isValid() ? result.value() : QString();
}

bool stopEndpoint(const QDBusConnection &connection)
{
    auto call = QDBusMessage::createMethodCall(
        QString::fromLatin1(serviceName), QString::fromLatin1(objectPath),
        QString::fromLatin1(interfaceName), QStringLiteral("Stop"));
    const auto reply = connection.call(call, QDBus::Block, 3000);
    if (reply.type() != QDBusMessage::ReplyMessage
        || reply.arguments().size() != 1 || !reply.arguments().at(0).toBool())
        return false;
    QElapsedTimer timer;
    timer.start();
    while (!owner(connection).isEmpty() && timer.elapsed() < 3000)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    return owner(connection).isEmpty();
}
} // namespace

class EmailConsumerBridgeActivationTest final : public QObject {
    Q_OBJECT
private slots:
    void fixedServiceActivationAndOwnerPinning()
    {
        const bool expected = qEnvironmentVariable(
            "HYPRSHELLD_EMAIL_CONSUMER_ACTIVATION") == QStringLiteral("success");
        auto connection = QDBusConnection::sessionBus();
        QVERIFY(connection.isConnected());
        QVERIFY(owner(connection).isEmpty());
        DbusEmailConsumerBridge bridge(connection);
        const auto value = binding();
        auto saved = value;
        const auto current = [&](const EmailConsumerBinding &queued) { return saved == queued; };

        auto reconciled = waitFor<EmailReconcileResult>([&](auto done) {
            bridge.reconcile(QStringLiteral(
                "11111111-1111-4111-8111-111111111111"), value,
                QStringLiteral("mailbox"), QStringLiteral("Sample mailbox"),
                current, std::move(done));
        });
        QCOMPARE(reconciled.acknowledged, expected);
        QCOMPARE(reconciled.errorCode,
                 expected ? QString() : QStringLiteral("emaild-unavailable"));
        if (!expected) return;

        QVERIFY(!owner(connection).isEmpty());
        // Owner resolution is asynchronous even with an already running engine.
        const auto superseded = waitFor<EmailReconcileResult>([&](auto done) {
            bridge.reconcile(QStringLiteral(
                "44444444-4444-4444-8444-444444444444"), value,
                QStringLiteral("mailbox"), QStringLiteral("Sample mailbox"), current,
                std::move(done));
            saved.backgroundEnabled = !value.backgroundEnabled;
        });
        QVERIFY(stopEndpoint(connection));
        QVERIFY(!superseded.acknowledged);
        QCOMPARE(superseded.errorCode, QStringLiteral("binding-changed"));
        saved = value;
        auto paused = waitFor<EmailPauseResult>([&](auto done) {
            bridge.preparePause(QStringLiteral(
                "22222222-2222-4222-8222-222222222222"), value, 5,
                std::move(done));
        });
        QVERIFY(paused.acknowledged);
        QVERIFY(paused.safeToPause);

        QVERIFY(stopEndpoint(connection));
        auto retired = waitFor<EmailRetireResult>([&](auto done) {
            bridge.retire(QStringLiteral(
                "33333333-3333-4333-8333-333333333333"), value, 5,
                QStringLiteral("remove-empty"), std::move(done));
        });
        QVERIFY(retired.acknowledged);
        QVERIFY(retired.removed);

        // Even a structurally valid reply from the original unique sender is
        // rejected when the well-known owner changes before completion.
        const auto drifted = waitFor<EmailReconcileResult>([&](auto done) {
            bridge.reconcile(driftRequest, value, QStringLiteral("mailbox"),
                             QStringLiteral("Sample mailbox"), current, std::move(done));
        });
        QVERIFY(!drifted.acknowledged);
        QCOMPARE(drifted.errorCode, QStringLiteral("emaild-unavailable"));
    }
};

int main(int argc, char **argv)
{
    QCoreApplication application(argc, argv);
    if (application.arguments().contains(QStringLiteral("--engine-endpoint"))) {
        auto connection = QDBusConnection::sessionBus();
        if (!connection.isConnected()) return 2;
        FakeEmailEndpoint endpoint(connection);
        if (!connection.registerObject(QString::fromLatin1(objectPath), &endpoint,
                QDBusConnection::ExportAllSlots
                    | QDBusConnection::ExportAllSignals)
            || !connection.registerService(QString::fromLatin1(serviceName)))
            return 3;
        return application.exec();
    }
    EmailConsumerBridgeActivationTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "email_consumer_bridge_activation_test.moc"
