#include "accountsd/email_credential_lease_server.h"
#include "emaild/email_credential_lease_client.h"

#include <QDateTime>
#include <QElapsedTimer>
#include <QFile>
#include <QLocalSocket>
#include <QTemporaryDir>
#include <QUuid>
#include <QtTest>

#include <sys/stat.h>
#include <unistd.h>

using namespace HyprShelld;
using namespace HyprShelld::Accounts;
namespace Lease = HyprShelld::EmailCredentialLease;

namespace {

QString id()
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

class FakeVault final : public CredentialVault {
public:
    CredentialReference reference;
    Credential credential;
    int reads = 0;
    std::function<void()> readHook;

    VaultStatus ensureReady(bool, GCancellable *) override { return VaultStatus::Ready; }
    VaultResult read(const CredentialReference &requested, bool allowPrompt,
                     GCancellable *) override
    {
        ++reads;
        if (readHook)
            readHook();
        if (allowPrompt || requested != reference)
            return {VaultStatus::NotFound, {}};
        return {VaultStatus::Ready, credential};
    }
    VaultStatus write(const CredentialReference &, const Credential &, bool,
                      GCancellable *) override { return VaultStatus::Failed; }
    VaultStatus remove(const CredentialReference &, bool,
                       GCancellable *) override { return VaultStatus::Failed; }
    VaultStatus removeAccount(const QString &, bool,
                              GCancellable *) override { return VaultStatus::Failed; }
};

EmailCredentialPeerEvidence exactEvidence(pid_t pid = ::getpid(), uid_t uid = ::geteuid())
{
    const auto invocation = QByteArray(Lease::invocationIdSize, 'i');
    return {
        uid, pid, uid, pid,
        QStringLiteral("/usr/bin/hyprshelld-emaild"),
        QStringLiteral("/usr/bin/hyprshelld-emaild"),
        true, true, true,
        QStringLiteral("hyprshelld-emaild.service"),
        QStringLiteral("/user.slice/emaild"),
        QStringLiteral("/user.slice/emaild"),
        invocation,
    };
}

class FakeEvidenceProvider final : public EmailCredentialPeerEvidenceProvider {
public:
    int calls = 0;
    bool replaceOwnerAfterAccept = false;
    EmailCredentialPeerEvidence evidence(pid_t pid, uid_t uid) override
    {
        ++calls;
        auto result = exactEvidence(pid, uid);
        if (replaceOwnerAfterAccept && calls > 1)
            ++result.emailBusOwnerPid;
        return result;
    }
};

struct Fixture {
    AccountSnapshot snapshot;
    std::shared_ptr<FakeVault> vault = std::make_shared<FakeVault>();
    Lease::Request request;
    QByteArray secret = QByteArrayLiteral("PRIVATE_LEASE_SENTINEL");

    Fixture()
    {
        const auto accountId = id();
        const auto incomingGrantId = id();
        const auto outgoingGrantId = id();
        const auto connectionId = id();
        const auto profileId = id();
        const auto receipt = id();
        const auto incomingGeneration = id();
        const auto outgoingGeneration = id();
        const auto now = QDateTime::currentDateTimeUtc();
        const auto login = QStringLiteral("person@example.test");

        AccountRecord account;
        account.id = accountId;
        account.providerId = QStringLiteral("yahoo");
        account.identity = login;
        account.displayName = QStringLiteral("Person");
        account.primaryGrantId = incomingGrantId;
        account.lastCheckedUtc = now;
        snapshot.accounts.append(account);

        StoredMailEndpoint incoming{
            QStringLiteral("imap"), QStringLiteral("imap.mail.yahoo.com"), 993,
            QStringLiteral("tls"), QStringLiteral("PLAIN"), login};
        StoredMailEndpoint outgoing{
            QStringLiteral("smtp"), QStringLiteral("smtp.mail.yahoo.com"), 465,
            QStringLiteral("tls"), QStringLiteral("LOGIN"), login};
        AuthorizationGrant incomingGrant;
        incomingGrant.id = incomingGrantId;
        incomingGrant.accountId = accountId;
        incomingGrant.authType = QStringLiteral("mail-password");
        incomingGrant.credential = {accountId, incomingGeneration};
        incomingGrant.audiences = {canonicalMailAuthority(incoming)};
        incomingGrant.roles = {QStringLiteral("incoming")};
        snapshot.grants.append(incomingGrant);
        AuthorizationGrant outgoingGrant;
        outgoingGrant.id = outgoingGrantId;
        outgoingGrant.accountId = accountId;
        outgoingGrant.authType = QStringLiteral("mail-password");
        outgoingGrant.credential = {accountId, outgoingGeneration};
        outgoingGrant.audiences = {canonicalMailAuthority(outgoing)};
        outgoingGrant.roles = {QStringLiteral("outgoing")};
        snapshot.grants.append(outgoingGrant);

        ServiceConnection connection;
        connection.id = connectionId;
        connection.accountId = accountId;
        connection.kind = QStringLiteral("email");
        connection.adapter = QStringLiteral("imap-smtp");
        connection.grantIds = {incomingGrantId, outgoingGrantId};
        connection.lastCheckedUtc = now;
        connection.email = EmailServiceDetails{incoming, outgoing};
        snapshot.serviceConnections.append(connection);

        EmailConsumerBinding binding;
        binding.profileId = profileId;
        binding.accountId = accountId;
        binding.serviceConnectionId = connectionId;
        binding.adapterKind = connection.adapter;
        binding.credentialGenerations = {incomingGeneration, outgoingGeneration};
        binding.bindingReceipt = receipt;
        binding.generation = 7;
        binding.activationState = QStringLiteral("active");
        binding.backgroundEnabled = true;
        snapshot.emailConsumerBindings.append(binding);

        vault->reference = incomingGrant.credential;
        vault->credential.loginName = login;
        vault->credential.password = secret;
        vault->credential.providerId = QStringLiteral("mail-password");
        vault->credential.authorities = incomingGrant.audiences;

        request.requestId = id();
        request.profileId = profileId;
        request.role = QStringLiteral("incoming");
        request.bindingReceipt = receipt;
        request.bindingGeneration = 7;
        request.challenge = QByteArray(Lease::challengeSize, 'c');
        request.serviceInvocationId = QByteArray(Lease::invocationIdSize, 'i');
    }
};

bool nextFrame(QLocalSocket &socket, QByteArray &payload)
{
    QByteArray input;
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 3000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        input.append(socket.readAll());
        const auto state = Lease::takeFrame(input, payload);
        if (state == Lease::FrameState::Ready)
            return input.isEmpty();
        if (state == Lease::FrameState::Invalid)
            return false;
        QTest::qWait(5);
    }
    return false;
}

bool exchange(const QString &socketPath, Lease::Request request, QByteArray &payload)
{
    QLocalSocket socket;
    socket.connectToServer(socketPath);
    QElapsedTimer timer;
    timer.start();
    while (socket.state() != QLocalSocket::ConnectedState && timer.elapsed() < 3000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QTest::qWait(5);
    }
    if (socket.state() != QLocalSocket::ConnectedState)
        return false;
    QByteArray helloPayload;
    if (!nextFrame(socket, helloPayload)
        || !Lease::decodeHello(helloPayload, request.challenge))
        return false;
    const auto frame = Lease::framed(Lease::encodeRequest(request));
    if (frame.isEmpty() || socket.write(frame) != frame.size())
        return false;
    socket.flush();
    return nextFrame(socket, payload);
}

} // namespace

class EmailCredentialLeaseTest final : public QObject {
    Q_OBJECT
private slots:
    void peerEvidenceRejectsEveryIdentityMismatch()
    {
        const auto invocation = QByteArray(Lease::invocationIdSize, 'i');
        auto check = [&](EmailCredentialPeerEvidence evidence, const QString &code) {
            QString actual;
            QVERIFY(!validEmailCredentialPeerEvidence(evidence, invocation, &actual));
            QCOMPARE(actual, code);
        };
        QVERIFY(validEmailCredentialPeerEvidence(exactEvidence(), invocation));
        auto evidence = exactEvidence(); evidence.socketUid += 1;
        check(evidence, QStringLiteral("peer-uid-mismatch"));
        evidence = exactEvidence(); evidence.emailBusOwnerPid += 1;
        check(evidence, QStringLiteral("peer-owner-mismatch"));
        evidence = exactEvidence(); evidence.expectedExecutableOwnedByRoot = false;
        check(evidence, QStringLiteral("peer-executable-mismatch"));
        evidence = exactEvidence(); evidence.expectedExecutableImmutable = false;
        check(evidence, QStringLiteral("peer-executable-mismatch"));
        evidence = exactEvidence(); evidence.executableIdentityMatches = false;
        check(evidence, QStringLiteral("peer-executable-mismatch"));
        evidence = exactEvidence(); evidence.userUnit = QStringLiteral("other.service");
        check(evidence, QStringLiteral("peer-unit-mismatch"));
        evidence = exactEvidence(); evidence.processCgroup += QStringLiteral("/old");
        check(evidence, QStringLiteral("peer-cgroup-mismatch"));
        evidence = exactEvidence(); evidence.invocationId.fill('x');
        check(evidence, QStringLiteral("peer-generation-mismatch"));
    }

    void emaildAuthenticatesTheCurrentAccountsdGeneration()
    {
        Emaild::AccountsCredentialPeerEvidence evidence;
        evidence.socketUid = ::geteuid();
        evidence.socketPid = ::getpid();
        evidence.sessionUid = ::geteuid();
        evidence.accountsBusOwnerPid = ::getpid();
        evidence.executablePath = QStringLiteral("/usr/bin/hyprshelld-accountsd");
        evidence.expectedExecutablePath = evidence.executablePath;
        evidence.expectedExecutableOwnedByRoot = true;
        evidence.expectedExecutableImmutable = true;
        evidence.executableIdentityMatches = true;
        evidence.userUnit = QStringLiteral("hyprshelld-accountsd.service");
        evidence.processCgroup = QStringLiteral("/user.slice/accountsd");
        evidence.unitControlGroup = evidence.processCgroup;
        evidence.invocationId = QByteArray(Lease::invocationIdSize, 'a');
        QVERIFY(Emaild::validAccountsCredentialPeerEvidence(evidence));
        QString error;
        auto invalid = evidence;
        ++invalid.socketUid;
        QVERIFY(!Emaild::validAccountsCredentialPeerEvidence(invalid, &error));
        QCOMPARE(error, QStringLiteral("server-uid-mismatch"));
        invalid = evidence;
        ++invalid.accountsBusOwnerPid;
        QVERIFY(!Emaild::validAccountsCredentialPeerEvidence(invalid, &error));
        QCOMPARE(error, QStringLiteral("server-owner-mismatch"));
        invalid = evidence;
        invalid.expectedExecutableOwnedByRoot = false;
        QVERIFY(!Emaild::validAccountsCredentialPeerEvidence(invalid, &error));
        QCOMPARE(error, QStringLiteral("server-executable-mismatch"));
        invalid = evidence;
        invalid.executableIdentityMatches = false;
        QVERIFY(!Emaild::validAccountsCredentialPeerEvidence(invalid, &error));
        QCOMPARE(error, QStringLiteral("server-executable-mismatch"));
        invalid = evidence;
        invalid.userUnit = QStringLiteral("other.service");
        QVERIFY(!Emaild::validAccountsCredentialPeerEvidence(invalid, &error));
        QCOMPARE(error, QStringLiteral("server-unit-mismatch"));
        invalid = evidence;
        invalid.unitControlGroup += QStringLiteral("/old");
        QVERIFY(!Emaild::validAccountsCredentialPeerEvidence(invalid, &error));
        QCOMPARE(error, QStringLiteral("server-cgroup-mismatch"));
        invalid = evidence;
        invalid.invocationId.fill('\0');
        QVERIFY(!Emaild::validAccountsCredentialPeerEvidence(invalid, &error));
        QCOMPARE(error, QStringLiteral("server-generation-mismatch"));
    }

    void protocolIsExactBoundedAndSecretFree()
    {
        Fixture fixture;
        const auto encoded = Lease::encodeRequest(fixture.request);
        QVERIFY(!encoded.isEmpty());
        QVERIFY(!encoded.contains(fixture.secret));
        Lease::Request decoded;
        QVERIFY(Lease::decodeRequest(encoded, decoded));
        QCOMPARE(decoded.bindingGeneration, quint64(7));

        auto map = QCborValue::fromCbor(encoded).toMap();
        map.insert(QStringLiteral("password"), fixture.secret);
        QVERIFY(!Lease::decodeRequest(QCborValue(map).toCbor(), decoded));
        auto wrongRole = fixture.request;
        wrongRole.role = QStringLiteral("refresh-token");
        QVERIFY(Lease::encodeRequest(wrongRole).isEmpty());
        auto wrongChallenge = fixture.request;
        wrongChallenge.challenge.chop(1);
        QVERIFY(Lease::encodeRequest(wrongChallenge).isEmpty());

        QByteArray oversized(4, '\0');
        qToBigEndian<quint32>(Lease::maximumFrameBytes + 1, oversized.data());
        QByteArray payload;
        QCOMPARE(Lease::takeFrame(oversized, payload), Lease::FrameState::Invalid);
    }

    void resolverRequiresExactActiveReceiptRoleAndGeneration()
    {
        Fixture fixture;
        QVERIFY(validAccountSnapshot(fixture.snapshot));
        auto result = resolveEmailCredentialLease(fixture.snapshot, *fixture.vault,
                                                  fixture.request);
        QVERIFY(result.granted);
        QCOMPARE(result.lease.secret, fixture.secret);
        QCOMPARE(result.lease.role, QStringLiteral("incoming"));
        QCOMPARE(fixture.vault->reads, 1);
        result.lease.secret.fill('\0');

        auto request = fixture.request;
        request.bindingReceipt = id();
        auto denied = resolveEmailCredentialLease(fixture.snapshot, *fixture.vault,
                                                   request);
        QVERIFY(!denied.granted);
        QCOMPARE(denied.lease.requestId, request.requestId);
        request = fixture.request;
        ++request.bindingGeneration;
        denied = resolveEmailCredentialLease(fixture.snapshot, *fixture.vault,
                                              request);
        QVERIFY(!denied.granted);
        QCOMPARE(denied.lease.requestId, request.requestId);
        request = fixture.request;
        request.role = QStringLiteral("refresh-token");
        QVERIFY(!resolveEmailCredentialLease(fixture.snapshot, *fixture.vault,
                                             request).granted);
        request = fixture.request;
        request.role = QStringLiteral("api");
        const auto api = resolveEmailCredentialLease(fixture.snapshot, *fixture.vault,
                                                     request);
        QVERIFY(!api.granted);
        QCOMPARE(api.errorCode, QStringLiteral("api-lease-unavailable"));
        fixture.snapshot.emailConsumerBindings[0].activationState =
            QStringLiteral("pause-unconfirmed");
        fixture.snapshot.emailConsumerBindings[0].backgroundEnabled = false;
        QVERIFY(validAccountSnapshot(fixture.snapshot));
        QVERIFY(!resolveEmailCredentialLease(fixture.snapshot, *fixture.vault,
                                             fixture.request).granted);
        // Every rejected variant above is denied before Secret Service. Only
        // the initial exact request is allowed to read the credential.
        QCOMPARE(fixture.vault->reads, 1);
    }

    void clientAcceptsOnlyRequestBoundDenials()
    {
        Fixture fixture;
        const auto matching = Lease::encodeDenied(
            {fixture.request.requestId, QStringLiteral("binding-unavailable")});
        const auto matchingError = Emaild::emailCredentialLeaseDenialError(
            matching, fixture.request.requestId);
        QVERIFY(matchingError.has_value());
        QCOMPARE(*matchingError, QStringLiteral("binding-unavailable"));

        const auto mismatched = Lease::encodeDenied(
            {id(), QStringLiteral("vault-locked")});
        const auto mismatchedError = Emaild::emailCredentialLeaseDenialError(
            mismatched, fixture.request.requestId);
        QVERIFY(mismatchedError.has_value());
        QCOMPARE(*mismatchedError, QStringLiteral("response-binding-mismatch"));
    }

    void unixChannelIsPrivateChallengeBoundAndReplaySafe()
    {
        Fixture fixture;
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QVERIFY(QFile::setPermissions(directory.path(), QFileDevice::ReadOwner
            | QFileDevice::WriteOwner | QFileDevice::ExeOwner));
        struct stat directoryStatus {};
        const auto encodedDirectory = QFile::encodeName(directory.path());
        QVERIFY(::lstat(encodedDirectory.constData(), &directoryStatus) == 0);
        QCOMPARE(directoryStatus.st_mode & 0777, mode_t(0700));
        const auto socketPath = directory.filePath(QStringLiteral("lease.sock"));
        EmailCredentialLeaseServer server(
            socketPath, std::make_unique<FakeEvidenceProvider>(),
            [&fixture] { return fixture.snapshot; }, fixture.vault);
        QVERIFY(server.start());
        struct stat status {};
        const auto encodedPath = QFile::encodeName(socketPath);
        QVERIFY(::lstat(encodedPath.constData(), &status) == 0);
        QVERIFY(S_ISSOCK(status.st_mode));
        QCOMPARE(status.st_mode & 0777, mode_t(0600));

        auto request = fixture.request;
        QByteArray grantedPayload;
        QVERIFY(exchange(socketPath, request, grantedPayload));
        Lease::Granted granted;
        QVERIFY(Lease::decodeGranted(grantedPayload, granted));
        QCOMPARE(granted.secret, fixture.secret);
        granted.secret.fill('\0');

        QByteArray replayPayload;
        QVERIFY(exchange(socketPath, request, replayPayload));
        Lease::Denied denied;
        QVERIFY(Lease::decodeDenied(replayPayload, denied));
        QCOMPARE(denied.errorCode, QStringLiteral("replay-denied"));
        QCOMPARE(denied.requestId, request.requestId);

        auto wrongReceipt = fixture.request;
        wrongReceipt.requestId = id();
        wrongReceipt.bindingReceipt = id();
        QByteArray deniedPayload;
        QVERIFY(exchange(socketPath, wrongReceipt, deniedPayload));
        QVERIFY(Lease::decodeDenied(deniedPayload, denied));
        QCOMPARE(denied.errorCode, QStringLiteral("binding-unavailable"));
        QCOMPARE(denied.requestId, wrongReceipt.requestId);
    }

    void grantRevalidatesBindingAndPeerAfterVaultRead()
    {
        Fixture fixture;
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QVERIFY(QFile::setPermissions(directory.path(), QFileDevice::ReadOwner
            | QFileDevice::WriteOwner | QFileDevice::ExeOwner));
        const auto socketPath = directory.filePath(QStringLiteral("lease.sock"));
        fixture.vault->readHook = [&fixture] {
            QMetaObject::invokeMethod(QCoreApplication::instance(), [&fixture] {
                fixture.snapshot.emailConsumerBindings[0].activationState =
                    QStringLiteral("pausing");
                fixture.snapshot.emailConsumerBindings[0].backgroundEnabled = false;
            }, Qt::BlockingQueuedConnection);
        };
        EmailCredentialLeaseServer server(
            socketPath, std::make_unique<FakeEvidenceProvider>(),
            [&fixture] { return fixture.snapshot; }, fixture.vault);
        QVERIFY(server.start());
        QByteArray payload;
        QVERIFY(exchange(socketPath, fixture.request, payload));
        Lease::Denied denied;
        QVERIFY(Lease::decodeDenied(payload, denied));
        QCOMPARE(denied.errorCode, QStringLiteral("binding-changed"));
        QCOMPARE(denied.requestId, fixture.request.requestId);
        QVERIFY(!payload.contains(fixture.secret));

        Fixture ownerFixture;
        const auto ownerSocketPath = directory.filePath(QStringLiteral("owner.sock"));
        auto provider = std::make_unique<FakeEvidenceProvider>();
        provider->replaceOwnerAfterAccept = true;
        auto *providerPointer = provider.get();
        EmailCredentialLeaseServer ownerServer(
            ownerSocketPath, std::move(provider),
            [&ownerFixture] { return ownerFixture.snapshot; }, ownerFixture.vault);
        QVERIFY(ownerServer.start());
        payload.clear();
        QVERIFY(exchange(ownerSocketPath, ownerFixture.request, payload));
        QVERIFY(Lease::decodeDenied(payload, denied));
        QCOMPARE(denied.errorCode, QStringLiteral("peer-changed"));
        QCOMPARE(denied.requestId, ownerFixture.request.requestId);
        QVERIFY(providerPointer->calls >= 2);
        QVERIFY(!payload.contains(ownerFixture.secret));
    }

    void emaildSecretContainerIsMoveOnlyAndExplicitlyZeroizable()
    {
        static_assert(!std::is_copy_constructible_v<Emaild::SecureLeaseBytes>);
        static_assert(!std::is_copy_constructible_v<Emaild::EmailCredentialLeaseResult>);
        Emaild::SecureLeaseBytes bytes(QByteArrayLiteral("PRIVATE_LEASE_SENTINEL"));
        QVERIFY(!bytes.isEmpty());
        Emaild::SecureLeaseBytes moved(std::move(bytes));
        moved.clear();
        QVERIFY(moved.isEmpty());
    }
};

QTEST_MAIN(EmailCredentialLeaseTest)
#include "email_credential_lease_test.moc"
