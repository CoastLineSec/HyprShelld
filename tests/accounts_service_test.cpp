#include "accountsd/accounts_service.h"
#include "accountsd/calendar_bridge.h"
#include "accountsd/nextcloud_provider.h"
#include "accountsd/google_provider.h"
#include "accountsd/microsoft_provider.h"
#include "accountsd/fastmail_provider.h"
#include "accountsd/caldav_provider.h"
#include "accountsd/mail_probe.h"
#include "accountsd/mail_types.h"
#include "accountsd/proton_bridge_companion.h"
#include "accountsd/proton_drive_companion.h"
#include "accountsd/icloud_drive_adapter.h"
#include "accountsd/webdav_provider.h"
#include "accountsd/webdav_types.h"
#include "accountsd/dropbox_provider.h"
#include "accountsd/email_consumer_bridge.h"
#include <QDir>
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QMutex>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QUuid>
#include <QtTest>
#include <atomic>
#include <cerrno>
#include <sys/stat.h>
#include <unistd.h>

namespace {
std::atomic<bool> failNextDirectorySync{false};
std::atomic<int> injectedDirectoryFailures{0};
}

extern "C" int __real_fsync(int fd);
extern "C" int __wrap_fsync(int fd) {
    struct stat state {};
    if (failNextDirectorySync.load() && ::fstat(fd, &state) == 0
        && S_ISDIR(state.st_mode) && failNextDirectorySync.exchange(false)) {
        ++injectedDirectoryFailures;
        errno = EIO;
        return -1;
    }
    return __real_fsync(fd);
}

using namespace HyprShelld;
using namespace HyprShelld::Accounts;
namespace {
QString requestId() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
constexpr auto protonDriveRoot = "ABCDEFGHIJKLMNOPQRSTUV~abcdefghijklmnopqrstuv";

QString shellQuote(const QString &value) {
    auto quoted = value;
    quoted.replace(u'\'', QStringLiteral("'\\''"));
    return u'\'' + quoted + u'\'';
}

QString writeCompanionExecutable(const QString &directory, const QString &name,
                                 const QByteArray &body) {
    const auto path = QDir(directory).filePath(name + u'-' + requestId());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)
        || file.write("#!/bin/sh\nset -eu\n") != 18
        || file.write(body) != body.size() || !file.flush())
        return {};
    file.close();
    if (!QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner
            | QFileDevice::ExeOwner))
        return {};
    return path;
}

QByteArray commandLogPreamble(const QString &logPath) {
    return QByteArray("printf '%s\\n' \"$*\" >> ")
        + shellQuote(logPath).toUtf8() + '\n';
}

QByteArray bridgeScript(const QString &logPath,
                        const QByteArray &version = "3.27.0",
                        bool hold = false) {
    auto script = commandLogPreamble(logPath);
    if (hold) return script + "while :; do :; done\n";
    return script
        + "[ \"$#\" -eq 1 ] && [ \"$1\" = \"--version\" ] || exit 64\n"
          "printf '%s\\n' 'Proton Mail Bridge " + version + "'\n";
}

QByteArray driveScript(const QString &logPath,
                       const QByteArray &root = protonDriveRoot,
                       bool loggedOut = false, bool hold = false) {
    auto script = commandLogPreamble(logPath);
    if (hold) return script + "while :; do :; done\n";
    script +=
        "if [ \"$#\" -eq 1 ] && [ \"$1\" = version ]; then\n"
        "  printf '%s\\n' 'Proton Drive CLI cli-drive@0.8.0'\n"
        "  printf '%s\\n' 'Proton Drive SDK js@0.21.0'\n"
        "  exit 0\n"
        "fi\n"
        "if [ \"$#\" -eq 4 ] && [ \"$1\" = filesystem ] && [ \"$2\" = info ]"
        " && [ \"$3\" = /my-files ] && [ \"$4\" = --json ]; then\n";
    if (loggedOut) {
        script += "  printf '%s\\n' 'You need to login first' >&2\n  exit 1\n";
    } else {
        script += "  printf '%s\\n' '{\"uid\":\"" + root
            + "\",\"type\":\"folder\",\"name\":{\"ok\":true,\"value\":\"PRIVATE NAME\"},"
              "\"ownedBy\":{\"email\":\"private@example.test\"}}'\n  exit 0\n";
    }
    return script + "fi\nexit 88\n";
}

QStringList commandLog(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    return QString::fromUtf8(file.readAll()).split(u'\n', Qt::SkipEmptyParts);
}

bool containsSessionMutation(const QStringList &commands) {
    for (const auto &command : commands) {
        const auto words = command.split(u' ', Qt::SkipEmptyParts);
        if (words.contains(QStringLiteral("login")) || words.contains(QStringLiteral("logout")))
            return true;
    }
    return false;
}

QString icloudBinding(const QString &appleAccount) {
    return QString::fromLatin1(QCryptographicHash::hash(
        appleAccount.trimmed().toCaseFolded().toUtf8(), QCryptographicHash::Sha256).toHex());
}

ICloudDriveResult icloudResult(const QString &appleAccount, const QByteArray &cookie) {
    ICloudDriveResult result;
    result.version = QStringLiteral("1.75.1");
    result.rootBinding = icloudBinding(appleAccount);
    result.rootLabel = QStringLiteral("iCloud Drive");
    result.protectedConfigState = QByteArrayLiteral("[hsd-icloud]\n"
        "type = iclouddrive\n"
        "service = drive\n"
        "apple_id = ") + appleAccount.toUtf8()
        + QByteArrayLiteral("\ntrust_token = trusted-token\ncookies = ") + cookie + '\n';
    return result;
}

quint16 availableLoopbackPort() {
    QTcpServer reservation;
    if (!reservation.listen(QHostAddress::LocalHost, 0)) return 0;
    return reservation.serverPort();
}
class HeldReply final : public QNetworkReply {
public:
    HeldReply(const QNetworkRequest &request, QObject *parent) : QNetworkReply(parent) {
        setRequest(request); setUrl(request.url()); open(QIODevice::ReadOnly);
    }
    void abort() override { setError(OperationCanceledError, "cancelled"); setFinished(true); emit finished(); }
    qint64 readData(char *, qint64) override { return -1; }
};
class NoNetwork final : public QNetworkAccessManager {
public:
    QList<QNetworkRequest> requests;
private:
    QNetworkReply *createRequest(Operation, const QNetworkRequest &request, QIODevice *) override {
        requests.append(request);
        return new HeldReply(request, this);
    }
};
class FakeVault final : public CredentialVault {
public:
    std::atomic<VaultStatus> state{VaultStatus::Ready};
    std::atomic<VaultStatus> removeState{VaultStatus::Ready};
    std::atomic<bool> holdWrite{false}, writing{false};
    std::atomic<int> calls{0}, writes{0}, failWriteAt{-1};
    QMutex mutex;
    QHash<QString, Credential> items;
    QHash<QString, int> removalCounts;
    QList<QPair<CredentialReference, bool>> reads;
    std::atomic<bool> lastReadAllowedPrompt{true}, lastWriteAllowedPrompt{true};
    static QString key(const CredentialReference &ref) { return ref.accountId + '/' + ref.generation; }
    VaultStatus ensureReady(bool, GCancellable *) override { ++calls; return state.load(); }
    VaultResult read(const CredentialReference &ref, bool allowPrompt, GCancellable *) override {
        lastReadAllowedPrompt = allowPrompt;
        ++calls; QMutexLocker lock(&mutex);
        reads.append({ref, allowPrompt});
        if (state != VaultStatus::Ready) return {state.load(), {}};
        if (!items.contains(key(ref))) return {VaultStatus::NotFound, {}};
        return {VaultStatus::Ready, items.value(key(ref))};
    }
    VaultStatus write(const CredentialReference &ref, const Credential &value, bool allowPrompt, GCancellable *) override {
        lastWriteAllowedPrompt = allowPrompt;
        ++calls; writing = true;
        const int writeNumber = ++writes;
        while (holdWrite) QThread::msleep(1);
        QMutexLocker lock(&mutex);
        if (state != VaultStatus::Ready) return state.load();
        if (failWriteAt == writeNumber) return VaultStatus::Failed;
        items.insert(key(ref), value);
        return VaultStatus::Ready;
    }
    VaultStatus remove(const CredentialReference &ref, bool, GCancellable *) override {
        ++calls; QMutexLocker lock(&mutex);
        if (state != VaultStatus::Ready) return state.load();
        if (removeState != VaultStatus::Ready) return removeState.load();
        ++removalCounts[key(ref)];
        items.remove(key(ref)); return VaultStatus::Ready;
    }
    VaultStatus removeAccount(const QString &accountId, bool, GCancellable *) override {
        ++calls; QMutexLocker lock(&mutex);
        if (state != VaultStatus::Ready) return state.load();
        items.removeIf([&](const auto &item) { return item.key().startsWith(accountId + '/'); });
        return VaultStatus::Ready;
    }
    int size() { QMutexLocker lock(&mutex); return items.size(); }
};
class FakeMailProbeBackend final : public MailProbeBackend {
public:
    std::atomic<MailProbeStatus> status{MailProbeStatus::Ready};
    std::atomic<bool> hold{false}, entered{false};
    QMutex mutex;
    QList<MailConnection> requests;
    QList<QByteArray> passwords;

    MailProbeResult probe(const MailConnection &connection, QByteArrayView password,
                          GCancellable *, int) override {
        {
            QMutexLocker lock(&mutex);
            requests.append(connection);
            passwords.append(password.toByteArray());
        }
        entered = true;
        while (hold) QThread::msleep(1);
        const auto result = status.load();
        return {result, result == MailProbeStatus::Ready ? QStringLiteral("PLAIN") : QString(),
                QDateTime::currentDateTimeUtc()};
    }
    int count() { QMutexLocker lock(&mutex); return requests.size(); }
};
class FakeEmailConsumerBridge final : public EmailConsumerBridge {
public:
    QList<EmailConsumerBinding> reconciled;
    QStringList reconciledProviders;
    QStringList reconciledNames;
    QList<EmailConsumerBinding> pauseRequests;
    QList<quint64> pauseGenerations;
    QList<EmailConsumerBinding> retireRequests;
    QList<quint64> retireGenerations;
    bool holdNextReconcile = false;
    BindingCurrent bindingCurrent;
    ReconcileCompleted pendingReconcile;
    bool reconcileAcknowledged = true;
    bool pauseAcknowledged = true;
    bool safeToPause = true;
    bool retireAcknowledged = true;
    bool retireRemoved = true;
    bool holdPause = false;
    PauseCompleted pendingPause;

    void reconcile(const QString &, const EmailConsumerBinding &binding,
                   const QString &providerId, const QString &displayName,
                   BindingCurrent current, ReconcileCompleted completed) override {
        bindingCurrent = std::move(current);
        reconciled.append(binding);
        reconciledProviders.append(providerId);
        reconciledNames.append(displayName);
        if (holdNextReconcile) {
            holdNextReconcile = false;
            pendingReconcile = std::move(completed);
            return;
        }
        QTimer::singleShot(0, this,
            [this, completed = std::move(completed)]() mutable {
                completed({reconcileAcknowledged,
                    reconcileAcknowledged ? QString() : QStringLiteral("emaild-unavailable")});
            });
    }
    void retire(const QString &, const EmailConsumerBinding &binding,
                quint64 pauseGeneration, const QString &disposition,
                RetireCompleted completed) override {
        retireRequests.append(binding);
        retireGenerations.append(pauseGeneration);
        QTimer::singleShot(0, this,
            [this, disposition, completed = std::move(completed)]() mutable {
                EmailRetireResult result;
                result.acknowledged = retireAcknowledged;
                result.removed = retireAcknowledged && retireRemoved;
                result.state = result.removed ? QStringLiteral("removed")
                                              : QStringLiteral("retained");
                result.storedItemCount = result.removed ? 0 : 1;
                result.errorCode = retireAcknowledged ? QString()
                    : QStringLiteral("emaild-unavailable");
                QCOMPARE(disposition, QStringLiteral("remove-empty"));
                completed(result);
            });
    }
    void preparePause(const QString &, const EmailConsumerBinding &binding,
                      quint64 pauseGeneration, PauseCompleted completed) override {
        pauseRequests.append(binding);
        pauseGenerations.append(pauseGeneration);
        if (holdPause) {
            pendingPause = std::move(completed);
            return;
        }
        QTimer::singleShot(0, this,
            [this, completed = std::move(completed)]() mutable {
                EmailPauseResult result;
                result.acknowledged = pauseAcknowledged;
                result.safeToPause = pauseAcknowledged && safeToPause;
                result.errorCode = result.safeToPause ? QString()
                    : QStringLiteral("pause-unconfirmed");
                completed(result);
            });
    }
    void completePause() {
        if (!pendingPause) return;
        auto completed = std::move(pendingPause);
        EmailPauseResult result;
        result.acknowledged = pauseAcknowledged;
        result.safeToPause = pauseAcknowledged && safeToPause;
        result.errorCode = result.safeToPause ? QString()
            : QStringLiteral("pause-unconfirmed");
        QTimer::singleShot(0, this,
            [completed = std::move(completed), result]() mutable { completed(result); });
    }
    void announceOwner() { emit ownerAvailable(); }
};
}

class AccountsServiceTest final : public QObject {
    Q_OBJECT
    QTemporaryDir directory_;
    std::unique_ptr<NoNetwork> network_;
    std::unique_ptr<NextcloudProvider> provider_;
    std::unique_ptr<GoogleProvider> google_;
    std::unique_ptr<MicrosoftProvider> microsoft_;
    std::unique_ptr<FastmailProvider> fastmail_;
    std::unique_ptr<CalDavProvider> caldav_;
    std::shared_ptr<FakeMailProbeBackend> mailBackend_;
    std::shared_ptr<MailProbe> mailProbe_;
    std::unique_ptr<WebDavProvider> webdav_;
    std::unique_ptr<DropboxProvider> dropbox_;
    std::unique_ptr<ProtonBridgeCompanion> protonBridge_;
    std::unique_ptr<ProtonDriveCompanion> protonDrive_;
    std::unique_ptr<ICloudDriveAdapter> icloudDrive_;
    std::unique_ptr<FakeEmailConsumerBridge> emailConsumerBridge_;
    std::unique_ptr<QTemporaryDir> companionDirectory_;
    std::shared_ptr<FakeVault> vault_;
    std::unique_ptr<AccountsService> service_;
    QString path_;
    QJsonArray accounts() { return QJsonDocument::fromJson(service_->GetSnapshot().toUtf8()).object()["accounts"].toArray(); }
    static ResolvedAccount resolved(const AccountSnapshot &snapshot, qsizetype index) {
        const auto account = resolveAccount(snapshot, snapshot.accounts.at(index).id);
        Q_ASSERT(account.has_value());
        return *account;
    }
    static AuthorizationGrant &primaryGrant(AccountSnapshot &snapshot, qsizetype index) {
        auto *grant = findGrant(snapshot, snapshot.accounts.at(index).primaryGrantId);
        Q_ASSERT(grant);
        return *grant;
    }
    static ServiceConnection &calendarConnection(AccountSnapshot &snapshot, qsizetype index) {
        auto *connection = findCalendarConnection(snapshot, snapshot.accounts.at(index).id);
        Q_ASSERT(connection);
        return *connection;
    }
    static ConsumerBinding &calendarBinding(AccountSnapshot &snapshot, qsizetype index) {
        auto *binding = findCalendarBinding(snapshot, snapshot.accounts.at(index).id);
        Q_ASSERT(binding);
        return *binding;
    }
    void createService(const QString &bridgePath = {}, const QString &drivePath = {},
                       const QString &icloudDrivePath = {}) {
        service_.reset();
        protonBridge_.reset();
        protonDrive_.reset();
        icloudDrive_.reset();
        const auto missingBridge = companionDirectory_->filePath(QStringLiteral("missing-bridge"));
        const auto missingDrive = companionDirectory_->filePath(QStringLiteral("missing-drive"));
        const auto missingICloudDrive = companionDirectory_->filePath(QStringLiteral("missing-rclone"));
        protonBridge_ = std::make_unique<ProtonBridgeCompanion>(
            bridgePath.isEmpty() ? missingBridge : bridgePath);
        protonDrive_ = std::make_unique<ProtonDriveCompanion>(
            drivePath.isEmpty() ? missingDrive : drivePath);
        icloudDrive_ = std::make_unique<ICloudDriveAdapter>(
            icloudDrivePath.isEmpty() ? missingICloudDrive : icloudDrivePath);
        service_ = std::make_unique<AccountsService>(QDBusConnection("no-session"), path_, vault_, provider_.get(), nullptr, google_.get(), microsoft_.get(), fastmail_.get(), caldav_.get(), mailProbe_, webdav_.get(), dropbox_.get(), protonBridge_.get(), protonDrive_.get(), icloudDrive_.get(), emailConsumerBridge_.get());
    }
    static CalDavDiscovery calendarDiscovery(const QString &preset = "caldav", const QString &identity = "alice") {
        const auto server = CalDavProvider::canonicalServer(preset,
            preset == "nextcloud" ? "https://cloud.example/nextcloud"
            : preset == "caldav" ? "https://calendar.example" : QString());
        return {server, server + "/principals/" + identity + '/', server + "/calendars/" + identity + '/',
            {{server + "/calendars/" + identity + "/personal/", "Personal"}}};
    }
    void addCalendar(const QString &preset = "caldav", const QString &identity = "alice", const QString &reconnect = {}) {
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        const auto discovery = calendarDiscovery(preset, identity);
        QVERIFY(service_->BeginCalDav(requestId(), preset, discovery.server,
            "calendar-login@example.test", "sentinel-calendar-app-password", reconnect));
        QTRY_VERIFY(caldav_->busy());
        caldav_->cancel();
        emit caldav_->discovered(discovery);
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed[0][2].toString(), QString());
    }
    void attachCalendars(const ResolvedAccount &account, const QString &identity = "alice") {
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        const bool fastmail = account.providerId == "fastmail";
        QVERIFY(service_->ConnectCalendars(requestId(), account.id,
            fastmail ? "calendar-login@example.test" : QString(),
            fastmail ? "sentinel-calendar-app-password" : QString()));
        QTRY_VERIFY(caldav_->busy());
        caldav_->cancel();
        emit caldav_->discovered(calendarDiscovery(account.providerId, identity));
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed[0][2].toString(), QString());
    }
    static Credential fastmailCredential() {
        Credential credential;
        credential.providerId = "fastmail";
        credential.refreshToken = "sentinel-fastmail-refresh";
        credential.issuer = "https://api.fastmail.com";
        return credential;
    }
    void addFastmail(const QString &identity = "u-alice") {
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->BeginFastmail(requestId(), {}));
        QTRY_VERIFY(fastmail_->busy());
        fastmail_->cancel();
        emit fastmail_->authenticated(identity, "alice@example.test", false, {"urn:ietf:params:jmap:core"}, fastmailCredential());
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed[0][2].toString(), QString());
    }
    static Credential microsoftCredential() {
        Credential credential;
        credential.providerId = "microsoft";
        credential.refreshToken = "sentinel-microsoft-refresh";
        credential.oidcNonce = QString(43, u'n');
        credential.issuer = "https://login.microsoftonline.com/9188040d-6c67-4c5b-b112-36a304b66dad/v2.0";
        return credential;
    }
    void addMicrosoft(const QString &subject = "subject-alice", Credential credential = microsoftCredential()) {
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->BeginMicrosoft(requestId(), {}));
        QTRY_VERIFY(microsoft_->busy());
        microsoft_->cancel();
        emit microsoft_->authenticated(subject, "alice@example.test", false, {"openid", "profile", "email"}, credential);
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed[0][2].toString(), QString());
    }
    static Credential googleCredential() {
        Credential credential;
        credential.providerId = "google";
        credential.refreshToken = "sentinel-google-refresh";
        credential.dpopKey = GoogleCrypto::generateDpopPrivateKey();
        credential.oidcNonce = QString::fromLatin1(GoogleCrypto::randomUrlToken());
        credential.issuer = "https://accounts.google.com";
        return credential;
    }
    RegisteredServiceAuthorization registered(const QString &provider, const QString &kind,
                                                const QString &identity) const {
        RegisteredServiceAuthorization result;
        result.providerId = provider;
        result.serviceKind = kind;
        result.identity = identity;
        result.accountDisplayName = QStringLiteral("Registered account");
        result.details.resourceId = provider == QStringLiteral("dropbox") ? QStringLiteral("12345")
            : QStringLiteral("resource-1");
        result.details.displayName = QStringLiteral("Registered service");
        result.details.authorizedOperations = kind == QStringLiteral("email")
            ? QStringList{QStringLiteral("read"), QStringLiteral("send"), QStringLiteral("write")}
            : QStringList{QStringLiteral("read"), QStringLiteral("write")};
        if (provider == QStringLiteral("google")) {
            result.credential = googleCredential();
            result.grantedScopes = {QStringLiteral("openid"), QStringLiteral("email"),
                kind == QStringLiteral("calendar") ? QStringLiteral("https://www.googleapis.com/auth/calendar")
                    : kind == QStringLiteral("email") ? QStringLiteral("https://www.googleapis.com/auth/gmail.modify")
                    : QStringLiteral("https://www.googleapis.com/auth/drive")};
            result.adapter = kind == QStringLiteral("calendar") ? QStringLiteral("google-calendar-api")
                : kind == QStringLiteral("email") ? QStringLiteral("gmail-api") : QStringLiteral("google-drive-api");
        } else if (provider == QStringLiteral("microsoft")) {
            result.credential = microsoftCredential();
            result.grantedScopes = {QStringLiteral("openid"), QStringLiteral("profile"), QStringLiteral("email")};
            if (kind == QStringLiteral("calendar")) result.grantedScopes.append(QStringLiteral("Calendars.ReadWrite"));
            else if (kind == QStringLiteral("email"))
                result.grantedScopes.append({QStringLiteral("Mail.ReadWrite"), QStringLiteral("Mail.Send"), QStringLiteral("User.Read")});
            else result.grantedScopes.append(QStringLiteral("Files.ReadWrite"));
            result.adapter = kind == QStringLiteral("calendar") ? QStringLiteral("microsoft-graph-calendar")
                : kind == QStringLiteral("email") ? QStringLiteral("microsoft-graph-mail")
                : QStringLiteral("microsoft-graph-files");
        } else if (provider == QStringLiteral("fastmail")) {
            result.credential = fastmailCredential();
            result.grantedScopes = {QStringLiteral("urn:ietf:params:jmap:core"),
                QStringLiteral("urn:ietf:params:jmap:mail"), QStringLiteral("urn:ietf:params:jmap:submission")};
            result.adapter = QStringLiteral("fastmail-jmap-mail");
        } else {
            result.credential.providerId = QStringLiteral("dropbox");
            result.credential.issuer = QStringLiteral("https://api.dropboxapi.com");
            result.credential.clientId = dropbox_->clientId();
            result.credential.identity = identity;
            result.credential.refreshToken = "sentinel-dropbox-refresh";
            result.grantedScopes = {QStringLiteral("account_info.read"), QStringLiteral("files.metadata.read"),
                QStringLiteral("files.content.read"), QStringLiteral("files.content.write")};
            result.adapter = QStringLiteral("dropbox-files-api");
        }
        return result;
    }
    void addGoogle(const QString &subject = "subject-alice") {
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->BeginGoogle(requestId(), {}));
        QTRY_VERIFY(google_->busy());
        google_->cancel();
        emit google_->authenticated(subject, "alice@example.test", true, {"openid", "email"}, googleCredential());
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed[0][2].toString(), QString());
    }
    void add(const QString &identity = "alice", const QString &reconnect = {}) {
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->BeginNextcloud(requestId(), "https://cloud.example/nextcloud", reconnect));
        QTRY_VERIFY(provider_->busy());
        provider_->cancel();
        emit provider_->authenticated("https://cloud.example/nextcloud", "login-alice", "sentinel-account-secret", identity, "Alice");
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed[0][2].toString(), QString());
    }
    void addFastmailMail(const QString &accountId = {}, bool shared = true,
                         const QString &incomingPassword = "sentinel-mail-password",
                         const QString &outgoingPassword = "sentinel-mail-password") {
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->BeginMailPassword(requestId(), accountId, "fastmail",
            "imap.fastmail.com", 993, "implicit-tls", "alice@example.test", incomingPassword,
            "smtp.fastmail.com", 465, "implicit-tls",
            shared ? "alice@example.test" : "sender@example.test", outgoingPassword));
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed[0][2].toString(), QString());
    }
    void addICloudMail(const QString &accountId = {}) {
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->BeginMailPassword(requestId(), accountId, QStringLiteral("icloud"),
            QStringLiteral("imap.mail.me.com"), 993, QStringLiteral("implicit-tls"),
            QStringLiteral("calendar-login@example.test"),
            QStringLiteral("sentinel-icloud-mail-password"),
            QStringLiteral("smtp.mail.me.com"), 587, QStringLiteral("starttls-required"),
            QStringLiteral("calendar-login@example.test"),
            QStringLiteral("sentinel-icloud-mail-password")));
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed[0][2].toString(), QString());
    }
    void addFastmailFiles(const QString &accountId = {},
                          const QString &login = "alice@example.test") {
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->ConnectFiles(requestId(), accountId, "fastmail", {}, login,
            "sentinel-webdav-password"));
        QTRY_VERIFY(webdav_->busy());
        const auto root = WebDavProvider::canonicalRoot("fastmail", {}, login);
        webdav_->cancel();
        emit webdav_->discovered({root, "Alice Files", {"1", "3"},
            {"GET", "OPTIONS", "PROPFIND", "PUT"}, quint64(2048), quint64(512)});
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed[0][2].toString(), QString());
    }

private slots:
    void init() {
        failNextDirectorySync = false;
        injectedDirectoryFailures = 0;
        QVERIFY(directory_.isValid());
        companionDirectory_ = std::make_unique<QTemporaryDir>(
            QDir::currentPath() + QStringLiteral("/accounts-service-companions-XXXXXX"));
        QVERIFY(companionDirectory_->isValid());
        path_ = directory_.filePath(requestId() + "/accounts.json");
        network_ = std::make_unique<NoNetwork>();
        provider_ = std::make_unique<NextcloudProvider>(network_.get(), NextcloudProvider::Options{});
        GoogleProvider::Options googleOptions;
        googleOptions.clientId = "synthetic-client.apps.googleusercontent.com";
        google_ = std::make_unique<GoogleProvider>(network_.get(), googleOptions);
        MicrosoftProvider::Options microsoftOptions;
        microsoftOptions.clientId = "11111111-2222-3333-4444-555555555555";
        microsoft_ = std::make_unique<MicrosoftProvider>(network_.get(), microsoftOptions);
        FastmailProvider::Options fastmailOptions;
        fastmailOptions.clientId = "synthetic-fastmail-client";
        fastmail_ = std::make_unique<FastmailProvider>(network_.get(), fastmailOptions);
        caldav_ = std::make_unique<CalDavProvider>(network_.get(), CalDavProvider::Options{});
        mailBackend_ = std::make_shared<FakeMailProbeBackend>();
        mailProbe_ = std::make_shared<MailProbe>(mailBackend_);
        webdav_ = std::make_unique<WebDavProvider>(network_.get(), WebDavProvider::Options{});
        DropboxProvider::Options dropboxOptions;
        dropboxOptions.clientId = "synthetic-dropbox-client";
        dropboxOptions.redirectPort = availableLoopbackPort();
        QVERIFY(dropboxOptions.redirectPort >= 1024);
        dropbox_ = std::make_unique<DropboxProvider>(network_.get(), dropboxOptions);
        QVERIFY(dropbox_->configured());
        vault_ = std::make_shared<FakeVault>();
        emailConsumerBridge_ = std::make_unique<FakeEmailConsumerBridge>();
        createService();
    }
    void cleanup() {
        failNextDirectorySync = false;
        vault_->holdWrite = false;
        service_.reset(); protonBridge_.reset(); protonDrive_.reset(); icloudDrive_.reset();
        provider_.reset(); google_.reset(); microsoft_.reset(); fastmail_.reset();
        caldav_.reset(); webdav_.reset(); dropbox_.reset(); mailProbe_.reset(); mailBackend_.reset(); network_.reset();
        emailConsumerBridge_.reset();
        companionDirectory_.reset();
    }

    void readsNeverTouchVaultOrProvider() {
        const auto snapshot = QJsonDocument::fromJson(service_->GetSnapshot().toUtf8()).object();
        QCOMPARE(snapshot.value("serviceModelVersion").toInt(), 6);
        QVERIFY(!snapshot.value("icloudDriveAvailable").toBool());
        QVERIFY(snapshot.value("dropboxAvailable").toBool());
        QCOMPARE(snapshot.value("accounts").toArray().size(), 0);
        QCOMPARE(vault_->calls.load(), 0);
        QVERIFY(!provider_->busy());
        QVERIFY(!QFile::exists(path_));
    }

    void emailConsumerBridgeProtocolIsExactAndSecretFree() {
        EmailConsumerBinding binding;
        binding.profileId = QStringLiteral("aaaaaaaa-aaaa-4aaa-8aaa-aaaaaaaaaaaa");
        binding.accountId = QStringLiteral("bbbbbbbb-bbbb-4bbb-8bbb-bbbbbbbbbbbb");
        binding.serviceConnectionId = QStringLiteral("cccccccc-cccc-4ccc-8ccc-cccccccccccc");
        binding.adapterKind = QStringLiteral("imap-smtp");
        binding.credentialGenerations = {QStringLiteral("PRIVATE_CREDENTIAL_GENERATION")};
        binding.bindingReceipt = QStringLiteral("dddddddd-dddd-4ddd-8ddd-dddddddddddd");
        binding.generation = 7;
        binding.activationState = QStringLiteral("active");
        binding.backgroundEnabled = true;
        const auto request = QStringLiteral("eeeeeeee-eeee-4eee-8eee-eeeeeeeeeeee");

        const auto projected = emailConsumerBindingMap(
            binding, QStringLiteral("yahoo"), QStringLiteral("Person"));
        QCOMPARE(projected.size(), 13);
        const auto bytes = QJsonDocument::fromVariant(projected).toJson();
        QVERIFY(!bytes.contains("PRIVATE_CREDENTIAL_GENERATION"));
        QVERIFY(!bytes.contains("credential"));
        QVERIFY(!bytes.contains("password"));
        QCOMPARE(projected.value(QStringLiteral("providerId")),
                 QVariant(QStringLiteral("yahoo")));
        QCOMPARE(projected.value(QStringLiteral("displayName")),
                 QVariant(QStringLiteral("Person")));

        QVariantMap reconcileAck{{QStringLiteral("version"), QVariant::fromValue<quint32>(1)},
            {QStringLiteral("requestId"), request},
            {QStringLiteral("profileId"), binding.profileId},
            {QStringLiteral("bindingReceipt"), binding.bindingReceipt},
            {QStringLiteral("generation"), QVariant::fromValue<qulonglong>(7)},
            {QStringLiteral("state"), QStringLiteral("reconciled")}};
        QVERIFY(validateEmailReconcileAck(reconcileAck, request, binding).acknowledged);
        reconcileAck.insert(QStringLiteral("password"), QStringLiteral("PRIVATE_SENTINEL"));
        QVERIFY(!validateEmailReconcileAck(reconcileAck, request, binding).acknowledged);

        QVariantMap pauseAck{{QStringLiteral("version"), QVariant::fromValue<quint32>(1)},
            {QStringLiteral("requestId"), request},
            {QStringLiteral("profileId"), binding.profileId},
            {QStringLiteral("bindingReceipt"), binding.bindingReceipt},
            {QStringLiteral("pauseGeneration"), QVariant::fromValue<qulonglong>(8)},
            {QStringLiteral("state"), QStringLiteral("prepared")},
            {QStringLiteral("safeToPause"), true},
            {QStringLiteral("draftsRetained"), true},
            {QStringLiteral("outboxRetained"), true},
            {QStringLiteral("dirtyDraftCount"), QVariant::fromValue<qulonglong>(1)},
            {QStringLiteral("queuedOutboxCount"), QVariant::fromValue<qulonglong>(2)},
            {QStringLiteral("unknownSubmissionCount"), QVariant::fromValue<qulonglong>(0)},
            {QStringLiteral("pendingMutationCount"), QVariant::fromValue<qulonglong>(3)}};
        const auto pause = validateEmailPauseAck(pauseAck, request, binding, 8);
        QVERIFY(pause.acknowledged); QVERIFY(pause.safeToPause);
        QCOMPARE(pause.dirtyDraftCount, quint64(1));
        pauseAck.insert(QStringLiteral("outboxRetained"), false);
        QVERIFY(!validateEmailPauseAck(pauseAck, request, binding, 8).acknowledged);

        QVariantMap retireAck{
            {QStringLiteral("version"), QVariant::fromValue<quint32>(1)},
            {QStringLiteral("requestId"), request},
            {QStringLiteral("profileId"), binding.profileId},
            {QStringLiteral("bindingReceipt"), binding.bindingReceipt},
            {QStringLiteral("pauseGeneration"), QVariant::fromValue<qulonglong>(8)},
            {QStringLiteral("disposition"), QStringLiteral("remove-empty")},
            {QStringLiteral("state"), QStringLiteral("removed")},
            {QStringLiteral("removed"), true},
            {QStringLiteral("dirtyDraftCount"), QVariant::fromValue<qulonglong>(0)},
            {QStringLiteral("queuedOutboxCount"), QVariant::fromValue<qulonglong>(0)},
            {QStringLiteral("unknownSubmissionCount"), QVariant::fromValue<qulonglong>(0)},
            {QStringLiteral("pendingMutationCount"), QVariant::fromValue<qulonglong>(0)},
            {QStringLiteral("storedItemCount"), QVariant::fromValue<qulonglong>(0)},
            {QStringLiteral("cacheObjectCount"), QVariant::fromValue<qulonglong>(0)}};
        QVERIFY(validateEmailRetireAck(retireAck, request, binding, 8,
                                      QStringLiteral("remove-empty")).acknowledged);
        retireAck.insert(QStringLiteral("storedItemCount"),
                         QVariant::fromValue<qulonglong>(1));
        QVERIFY(!validateEmailRetireAck(retireAck, request, binding, 8,
                                       QStringLiteral("remove-empty")).acknowledged);
    }

    void backgroundGrantKeepsReceiptAndRejectsUnconfirmedRevocation() {
        addICloudMail();
        const auto account = AccountStore(path_).load().snapshot.accounts.first().id;
        const auto grant = [&](bool enable, bool acknowledged = true) {
            QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
            emailConsumerBridge_->reconcileAcknowledged = acknowledged;
            QVERIFY(service_->SetEmailConsumerState(requestId(), account, "active", enable));
            QTRY_COMPARE(completed.size(), 1);
            QCOMPARE(completed.first()[2].toString(), acknowledged ? QString() : QString("emaild-unavailable"));
        };
        grant(false);
        const auto saved = [&] { return AccountStore(path_).load().snapshot.emailConsumerBindings.first(); };
        const auto initial = saved();
        const auto authorized = [&](const EmailConsumerBinding &binding) {
            return resolveEmailCredentialLease(service_->emailCredentialLeaseSnapshot(), *vault_,
                {requestId(), binding.profileId, "incoming", binding.bindingReceipt, binding.generation, {}, {}}).granted;
        };
        for (bool allowed : {true, true, false, false}) {
            const auto count = emailConsumerBridge_->reconciled.size();
            const auto queued = emailConsumerBridge_->reconciled.last();
            const auto current = emailConsumerBridge_->bindingCurrent;
            QVERIFY(current && current(queued));
            grant(allowed);
            QCOMPARE(current(queued), queued.backgroundEnabled == allowed);
            QCOMPARE(emailConsumerBridge_->reconciled.size(), count + 1);
            for (const auto &binding : {saved(), emailConsumerBridge_->reconciled.last()}) {
                QCOMPARE(binding.bindingReceipt, initial.bindingReceipt);
                QCOMPARE(binding.generation, initial.generation);
                QCOMPARE(binding.backgroundEnabled, allowed);
            }
        }
        grant(true, false);
        QCOMPARE(saved().bindingReceipt, initial.bindingReceipt);
        QVERIFY(authorized(initial));
        const auto count = emailConsumerBridge_->reconciled.size();
        grant(false, false);
        QCOMPARE(emailConsumerBridge_->reconciled.size(), count + 2);
        const auto revoked = saved();
        QVERIFY(!revoked.backgroundEnabled);
        QCOMPARE(emailConsumerBridge_->reconciled.last().bindingReceipt, revoked.bindingReceipt);
        QVERIFY(!emailConsumerBridge_->reconciled.last().backgroundEnabled);
        QVERIFY(revoked.bindingReceipt != initial.bindingReceipt);
        QCOMPARE(revoked.generation, initial.generation + 1);
        QVERIFY(!authorized(initial));
        QVERIFY(authorized(revoked));
    }

    void backgroundReplayReadsTheSavedGrantAtDispatch() {
        addICloudMail();
        addFastmailMail();
        const auto accounts = AccountStore(path_).load().snapshot.accounts;
        QCOMPARE(accounts.size(), 2);
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        for (const auto &account : accounts) {
            QVERIFY(service_->SetEmailConsumerState(requestId(), account.id, "active", true));
            QTRY_COMPARE(completed.size(), 1);
            completed.clear();
        }
        auto &bridge = *emailConsumerBridge_;
        bridge.holdNextReconcile = true;
        bridge.announceOwner();
        QTRY_VERIFY(bool(bridge.pendingReconcile));
        const auto second = bridge.reconciled.last().accountId == accounts[0].id ? accounts[1].id : accounts[0].id;
        QVERIFY(service_->SetEmailConsumerState(requestId(), second, "active", false));
        QTRY_COMPARE(completed.size(), 1);
        const auto count = bridge.reconciled.size();
        bridge.pendingReconcile({true, {}});
        QTRY_COMPARE(bridge.reconciled.size(), count + 1);
        QCOMPARE(bridge.reconciled.last().accountId, second);
        QVERIFY(!bridge.reconciled.last().backgroundEnabled);
        QCOMPARE(bridge.reconciled.last().bindingReceipt, bridge.reconciled.at(count - 1).bindingReceipt);
    }

    void emailConsumerActivationPauseOwnerLossAndProjectionStaySecretFree() {
        addICloudMail();
        auto stored = AccountStore(path_).load().snapshot;
        QCOMPARE(stored.accounts.size(), 1);
        const auto accountId = stored.accounts[0].id;
        QVERIFY(stored.emailConsumerBindings.isEmpty());

        auto publicSnapshot = QJsonDocument::fromJson(service_->GetSnapshot().toUtf8()).object();
        auto emailService = publicSnapshot.value(QStringLiteral("accounts")).toArray()[0]
            .toObject().value(QStringLiteral("services")).toObject()
            .value(QStringLiteral("email")).toObject();
        QCOMPARE(emailService.value(QStringLiteral("activationState")), QJsonValue(QStringLiteral("off")));
        QCOMPARE(emailService.value(QStringLiteral("consumerGeneration")), QJsonValue(QStringLiteral("0")));
        QVERIFY(!emailService.value(QStringLiteral("backgroundEnabled")).toBool());

        QSignalSpy activated(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->SetEmailConsumerState(requestId(), accountId,
            QStringLiteral("active"), true));
        // Simulate the local caller disappearing before deferred persistence.
        QVERIFY(QMetaObject::invokeMethod(service_.get(), "ownerChanged", Qt::DirectConnection,
            Q_ARG(QString, QStringLiteral("local")), Q_ARG(QString, QStringLiteral("local")),
            Q_ARG(QString, QString())));
        QTRY_COMPARE(activated.size(), 1);
        QCOMPARE(activated[0][2].toString(), QString());

        stored = AccountStore(path_).load().snapshot;
        QCOMPARE(stored.emailConsumerBindings.size(), 1);
        const auto firstReceipt = stored.emailConsumerBindings[0].bindingReceipt;
        QCOMPARE(stored.emailConsumerBindings[0].activationState, QStringLiteral("active"));
        QVERIFY(stored.emailConsumerBindings[0].backgroundEnabled);
        QTRY_COMPARE(emailConsumerBridge_->reconciled.size(), 1);
        const auto bridgeBytes = QJsonDocument::fromVariant(
            emailConsumerBindingMap(stored.emailConsumerBindings[0],
                                    QStringLiteral("icloud"),
                                    QStringLiteral("Person"))).toJson();
        QVERIFY(!bridgeBytes.contains("sentinel-icloud-mail-password"));
        QVERIFY(!bridgeBytes.contains("credentialGenerations"));
        QCOMPARE(emailConsumerBridge_->reconciled[0].bindingReceipt, firstReceipt);
        QCOMPARE(emailConsumerBridge_->reconciledProviders[0], QStringLiteral("icloud"));
        QVERIFY(!emailConsumerBridge_->reconciledNames[0].isEmpty());
        QVERIFY(!service_->DisconnectEmail(requestId(), accountId));
        QVERIFY(!service_->RemoveAccount(requestId(), accountId));

        const auto bytes = service_->GetSnapshot().toUtf8();
        QVERIFY(!bytes.contains("sentinel-icloud-mail-password"));
        QVERIFY(!bytes.contains("credentialGenerations"));
        QVERIFY(!bytes.contains("serviceConnectionId"));
        publicSnapshot = QJsonDocument::fromJson(bytes).object();
        emailService = publicSnapshot.value(QStringLiteral("accounts")).toArray()[0]
            .toObject().value(QStringLiteral("services")).toObject()
            .value(QStringLiteral("email")).toObject();
        QCOMPARE(emailService.value(QStringLiteral("activationState")), QJsonValue(QStringLiteral("active")));
        QCOMPARE(emailService.value(QStringLiteral("consumerState")), QJsonValue(QStringLiteral("starting")));
        QCOMPARE(emailService.value(QStringLiteral("mailboxMetadataState")),
                 QJsonValue(QStringLiteral("not-requested")));

        service_.reset();
        createService();
        const auto replayBefore = emailConsumerBridge_->reconciled.size();
        emailConsumerBridge_->announceOwner();
        QTRY_COMPARE(emailConsumerBridge_->reconciled.size(), replayBefore + 1);
        QCOMPARE(emailConsumerBridge_->reconciled.constLast().bindingReceipt, firstReceipt);

        emailConsumerBridge_->holdPause = true;
        QSignalSpy paused(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->SetEmailConsumerState(requestId(), accountId,
            QStringLiteral("paused"), false));
        QTRY_COMPARE(emailConsumerBridge_->pauseRequests.size(), 1);
        stored = AccountStore(path_).load().snapshot;
        QCOMPARE(stored.emailConsumerBindings[0].activationState, QStringLiteral("pausing"));
        QCOMPARE(stored.emailConsumerBindings[0].bindingReceipt, firstReceipt);
        QCOMPARE(stored.emailConsumerBindings[0].generation, quint64(1));
        emailConsumerBridge_->completePause();
        QTRY_COMPARE(paused.size(), 1);
        stored = AccountStore(path_).load().snapshot;
        QCOMPARE(stored.emailConsumerBindings[0].activationState, QStringLiteral("paused"));
        QVERIFY(!stored.emailConsumerBindings[0].backgroundEnabled);
        QVERIFY(stored.emailConsumerBindings[0].bindingReceipt != firstReceipt);
        QCOMPARE(stored.emailConsumerBindings[0].generation, quint64(2));

        emailConsumerBridge_->holdPause = false;
        QSignalSpy resumed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->SetEmailConsumerState(requestId(), accountId,
            QStringLiteral("active"), false));
        QTRY_COMPARE(resumed.size(), 1);
        QCOMPARE(resumed[0][2].toString(), QString());
        stored = AccountStore(path_).load().snapshot;
        const auto resumedReceipt = stored.emailConsumerBindings[0].bindingReceipt;
        QCOMPARE(stored.emailConsumerBindings[0].activationState, QStringLiteral("active"));
        QCOMPARE(stored.emailConsumerBindings[0].generation, quint64(3));

        emailConsumerBridge_->safeToPause = false;
        QSignalSpy unconfirmed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->SetEmailConsumerState(requestId(), accountId,
            QStringLiteral("paused"), false));
        QTRY_COMPARE(unconfirmed.size(), 1);
        QCOMPARE(unconfirmed[0][2].toString(), QStringLiteral("pause-unconfirmed"));
        stored = AccountStore(path_).load().snapshot;
        QCOMPARE(stored.emailConsumerBindings[0].activationState,
                 QStringLiteral("pause-unconfirmed"));
        QCOMPARE(stored.emailConsumerBindings[0].bindingReceipt, resumedReceipt);
        QCOMPARE(stored.emailConsumerBindings[0].generation, quint64(3));
        QVERIFY(!stored.emailConsumerBindings[0].backgroundEnabled);

        emailConsumerBridge_->safeToPause = true;
        QSignalSpy retried(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->SetEmailConsumerState(requestId(), accountId,
            QStringLiteral("paused"), false));
        QTRY_COMPARE(retried.size(), 1);
        QCOMPARE(retried[0][2].toString(), QString());
        stored = AccountStore(path_).load().snapshot;
        QCOMPARE(stored.emailConsumerBindings[0].activationState, QStringLiteral("paused"));
        QVERIFY(stored.emailConsumerBindings[0].bindingReceipt != resumedReceipt);
        QCOMPARE(stored.emailConsumerBindings[0].generation, quint64(4));

        const auto retainedProfileId = stored.emailConsumerBindings[0].profileId;
        emailConsumerBridge_->retireRemoved = false;
        QSignalSpy removed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->SetEmailConsumerState(requestId(), accountId,
            QStringLiteral("off"), false));
        QTRY_COMPARE(removed.size(), 1);
        QCOMPARE(removed[0][2].toString(), QStringLiteral("emaild-work-retained"));
        stored = AccountStore(path_).load().snapshot;
        QCOMPARE(stored.emailConsumerBindings.size(), 1);
        QCOMPARE(stored.emailConsumerBindings[0].activationState,
                 QStringLiteral("off-retained"));
        QCOMPARE(stored.emailConsumerBindings[0].profileId, retainedProfileId);
        publicSnapshot = QJsonDocument::fromJson(service_->GetSnapshot().toUtf8()).object();
        emailService = publicSnapshot.value(QStringLiteral("accounts")).toArray()[0]
            .toObject().value(QStringLiteral("services")).toObject()
            .value(QStringLiteral("email")).toObject();
        QVERIFY(emailService.value(QStringLiteral("retainedProfile")).toBool());
        QVERIFY(!emailService.value(QStringLiteral("consumerEnabled")).toBool());
        QCOMPARE(emailService.value(QStringLiteral("consumerState")),
                 QJsonValue(QStringLiteral("off")));

        QSignalSpy reenabled(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->SetEmailConsumerState(requestId(), accountId,
            QStringLiteral("active"), false));
        QTRY_COMPARE(reenabled.size(), 1);
        stored = AccountStore(path_).load().snapshot;
        QCOMPARE(stored.emailConsumerBindings[0].profileId, retainedProfileId);
        QCOMPARE(stored.emailConsumerBindings[0].activationState,
                 QStringLiteral("active"));

        emailConsumerBridge_->retireRemoved = true;
        QSignalSpy removedEmpty(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->SetEmailConsumerState(requestId(), accountId,
            QStringLiteral("off"), false));
        QTRY_COMPARE(removedEmpty.size(), 1);
        QVERIFY(AccountStore(path_).load().snapshot.emailConsumerBindings.isEmpty());
    }
    void interruptedEmailPauseRecoversFailClosedAndCanRetry() {
        addICloudMail();
        const auto accountId = AccountStore(path_).load().snapshot.accounts.constFirst().id;
        QSignalSpy activated(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->SetEmailConsumerState(requestId(), accountId,
            QStringLiteral("active"), true));
        QTRY_COMPARE(activated.size(), 1);

        emailConsumerBridge_->holdPause = true;
        QVERIFY(service_->SetEmailConsumerState(requestId(), accountId,
            QStringLiteral("paused"), false));
        QTRY_COMPARE(emailConsumerBridge_->pauseRequests.size(), 1);
        auto stored = AccountStore(path_).load().snapshot;
        QCOMPARE(stored.emailConsumerBindings.constFirst().activationState,
                 QStringLiteral("pausing"));

        service_.reset();
        emailConsumerBridge_->pendingPause = {};
        emailConsumerBridge_->holdPause = false;
        createService();
        stored = AccountStore(path_).load().snapshot;
        QCOMPARE(stored.emailConsumerBindings.constFirst().activationState,
                 QStringLiteral("pause-unconfirmed"));
        QVERIFY(!stored.emailConsumerBindings.constFirst().backgroundEnabled);
        const auto snapshot = QJsonDocument::fromJson(service_->GetSnapshot().toUtf8())
            .object().value(QStringLiteral("accounts")).toArray().at(0).toObject();
        QCOMPARE(snapshot.value(QStringLiteral("services")).toObject()
            .value(QStringLiteral("email")).toObject()
            .value(QStringLiteral("consumerState")),
            QJsonValue(QStringLiteral("pause-unconfirmed")));

        QSignalSpy retried(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->SetEmailConsumerState(requestId(), accountId,
            QStringLiteral("paused"), false));
        QTRY_COMPARE(retried.size(), 1);
        QCOMPARE(retried[0][2].toString(), QString());
        QCOMPARE(AccountStore(path_).load().snapshot.emailConsumerBindings
            .constFirst().activationState, QStringLiteral("paused"));
    }
    void registeredGoogleCalendarIsIndependentAndNeverEnablesEds() {
        addGoogle();
        const auto before = AccountStore(path_).load().snapshot;
        const auto account = resolved(before, 0);
        const auto primary = findGrant(before, before.accounts.first().primaryGrantId)->credential;
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->BeginServiceAuthorization(requestId(), account.id, QStringLiteral("calendar")));
        QTRY_VERIFY(google_->busy());
        google_->cancel();
        emit google_->serviceAuthorized(registered(QStringLiteral("google"), QStringLiteral("calendar"), account.identity));
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed[0][2].toString(), QString());
        const auto saved = AccountStore(path_).load().snapshot;
        QVERIFY(validAccountSnapshot(saved));
        QCOMPARE(saved.accounts.size(), 1);
        QCOMPARE(saved.accounts.first().primaryGrantId, before.accounts.first().primaryGrantId);
        QCOMPARE(findGrant(saved, saved.accounts.first().primaryGrantId)->credential, primary);
        QVERIFY(findCalendarConnection(saved, account.id)->registered.has_value());
        QVERIFY(saved.consumerBindings.isEmpty());
        const auto row = accounts().first().toObject();
        const auto calendar = row.value("calendar").toObject();
        QCOMPARE(calendar.value("connectionMethod").toString(), QString("provider-api"));
        QCOMPARE(calendar.value("adapter").toString(), QString("google-calendar-api"));
        QCOMPARE(calendar.value("resourceId").toString(), QString("resource-1"));
        QVERIFY(!row.value("calendarSharing").toObject().value("enabled").toBool());
        const auto state = row.value("services").toObject().value("calendar").toObject();
        QCOMPARE(state.value("authorization").toString(), QString("authorized"));
        QCOMPARE(state.value("consumerState").toString(), QString("off"));
        QCOMPARE(state.value("syncHealth").toString(), QString("not-running"));
        QVERIFY(!service_->SetCalendarSharing(requestId(), account.id, true));
        QVERIFY(service_->DisconnectCalendars(requestId(), account.id));
        QTRY_COMPARE(completed.size(), 2);
        QCOMPARE(completed[1][2].toString(), QString());
        QCOMPARE(AccountStore(path_).load().snapshot.accounts.size(), 1);
        QVERIFY(!findCalendarConnection(AccountStore(path_).load().snapshot, account.id));
        QCOMPARE(vault_->size(), 1);
    }
    void microsoftFilesRequireStableDriveAcrossChecksAndReauthorization() {
        addMicrosoft();
        const auto identity = AccountStore(path_).load().snapshot;
        const auto account = resolved(identity, 0);
        const auto files = registered("microsoft", "files", account.identity);
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        const auto respond = [&](const QString &drive, const QString &error) {
            QTRY_VERIFY(microsoft_->busy());
            microsoft_->cancel();
            auto result = files;
            result.details.resourceId = drive;
            emit microsoft_->serviceAuthorized(result);
            QTRY_COMPARE(completed.size(), 1);
            QCOMPARE(completed.takeFirst().at(2).toString(), error);
        };
        const auto state = [&] {
            return accounts().first().toObject()["services"].toObject()["files"].toObject();
        };

        QVERIFY(service_->BeginServiceAuthorization(requestId(), account.id, "files"));
        respond({}, "drive-unavailable");
        QCOMPARE(state()["authorization"].toString(), QString("not-authorized"));
        QCOMPARE(state()["connectionErrorCode"].toString(), QString("discovery-unavailable"));
        QCOMPARE(AccountStore(path_).load().snapshot, identity);
        QCOMPARE(vault_->size(), 1);

        QVERIFY(service_->BeginServiceAuthorization(requestId(), account.id, "files"));
        respond("original", {});
        const auto connected = AccountStore(path_).load().snapshot;
        QCOMPARE(state()["validation"].toString(), QString("valid"));
        for (bool check : {true, false}) {
            QVERIFY(check ? service_->CheckFiles(requestId(), account.id)
                          : service_->BeginServiceAuthorization(requestId(), account.id, "files"));
            respond("different", "drive-changed");
            QCOMPARE(state()["validation"].toString(), QString("failed"));
            QCOMPARE(state()["connectionErrorCode"].toString(), QString("identity-mismatch"));
            QCOMPARE(AccountStore(path_).load().snapshot, connected);
            QCOMPARE(vault_->size(), 2);
        }
        QVERIFY(service_->CheckFiles(requestId(), account.id));
        QTRY_VERIFY(microsoft_->busy());
        microsoft_->cancel();
        emit microsoft_->failed("drive-unavailable");
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed.takeFirst().at(2).toString(), QString("drive-unavailable"));
        QCOMPARE(state()["authorization"].toString(), QString("authorized"));
        QCOMPARE(state()["validation"].toString(), QString("failed"));
        QCOMPARE(AccountStore(path_).load().snapshot, connected);
        QVERIFY(service_->CheckFiles(requestId(), account.id));
        respond("original", {});
        QCOMPARE(state()["validation"].toString(), QString("valid"));
        QVERIFY(state()["connectionErrorCode"].toString().isEmpty());
    }
    void driveCredentialUsesOnlyCheckedAccessToken() {
        addMicrosoft();
        const auto account = resolved(AccountStore(path_).load().snapshot, 0);
        auto grant = registered("microsoft", "files", account.identity);
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->BeginServiceAuthorization(requestId(), account.id, "files"));
        QTRY_VERIFY(microsoft_->busy());
        microsoft_->cancel();
        emit microsoft_->serviceAuthorized(grant);
        QTRY_COMPARE(completed.size(), 1);
        const auto before = service_->credentialLeaseSnapshot();
        const auto *connection = findFilesConnection(before, account.id);
        QVERIFY(connection);
        QList<QByteArray> issued;
        auto accept = [&](const QByteArray &secret) { issued.append(secret); };
        for (bool valid : {true, false}) {
            QVERIFY(service_->requestDriveCredential(connection->id, accept));
            QTRY_VERIFY(microsoft_->busy());
            microsoft_->cancel();
            grant.mailAccessExpiresAtUnixMs = QDateTime::currentMSecsSinceEpoch() + 60000;
            grant.mailAccessToken = valid ? QByteArray("synthetic-access") : grant.credential.refreshToken;
            emit microsoft_->serviceAuthorized(grant);
            QTRY_COMPARE(issued.size(), 1);
            QVERIFY(issued.takeFirst() == (valid ? QByteArray("synthetic-access") : QByteArray{}));
            QVERIFY(!vault_->lastReadAllowedPrompt && !vault_->lastWriteAllowedPrompt);
        }
        QCOMPARE(completed.size(), 1);
        QVERIFY(!service_->GetSnapshot().contains("synthetic-access"));
    }
    void microsoftDriveWithoutLegacyIdCanBeCheckedAgain() {
        addMicrosoft();
        const auto account = resolved(AccountStore(path_).load().snapshot, 0);
        const auto files = registered("microsoft", "files", account.identity);
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->BeginServiceAuthorization(requestId(), account.id, "files"));
        QTRY_VERIFY(microsoft_->busy());
        microsoft_->cancel();
        emit microsoft_->serviceAuthorized(files);
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed.first().at(2).toString(), QString());
        service_.reset();
        auto legacy = AccountStore(path_).load().snapshot;
        auto *connection = findFilesConnection(legacy, account.id);
        QVERIFY(connection && connection->registered);
        connection->registered->resourceId.clear();
        QCOMPARE(AccountStore(path_).save(legacy), StoreStatus::Ready);
        createService();
        const auto state = accounts().first().toObject()["services"].toObject()["files"].toObject();
        QCOMPARE(state["authorization"].toString(), QString("authorized"));
        QCOMPARE(state["connectionErrorCode"].toString(), QString("discovery-unavailable"));
        QCOMPARE(state["validation"].toString(), QString("failed"));
        QSignalSpy checked(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->CheckFiles(requestId(), account.id));
        QTRY_VERIFY(microsoft_->busy());
        microsoft_->cancel();
        emit microsoft_->serviceAuthorized(files);
        QTRY_COMPARE(checked.size(), 1);
        QCOMPARE(checked.first().at(2).toString(), QString());
        const auto recovered = resolved(AccountStore(path_).load().snapshot, 0);
        QVERIFY(recovered.registeredFiles);
        QCOMPARE(recovered.registeredFiles->resourceId, files.details.resourceId);
    }
    void registeredDropboxFilesOwnsItsAccountAndCanDisconnect() {
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->BeginDropboxFiles(requestId(), {}));
        QTRY_VERIFY(dropbox_->busy());
        dropbox_->cancel();
        emit dropbox_->serviceAuthorized(registered(QStringLiteral("dropbox"), QStringLiteral("files"),
            QStringLiteral("dbid:alice_1")));
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed[0][2].toString(), QString());
        const auto saved = AccountStore(path_).load().snapshot;
        QCOMPARE(saved.accounts.size(), 1);
        QVERIFY(validAccountSnapshot(saved));
        const auto account = resolved(saved, 0);
        QCOMPARE(account.providerId, QString("dropbox"));
        QVERIFY(account.registeredFiles.has_value());
        QCOMPARE(account.clientId, dropbox_->clientId());
        QCOMPARE(saved.accounts.first().primaryGrantId, findFilesConnection(saved, account.id)->grantIds.first());
        const auto files = accounts().first().toObject().value("files").toObject();
        QCOMPARE(files.value("connectionMethod").toString(), QString("provider-api"));
        QVERIFY(files.value("quotaAvailableBytes").isNull());
        QVERIFY(!service_->BeginServiceAuthorization(requestId(), account.id, QStringLiteral("calendar")));
        QVERIFY(service_->DisconnectFiles(requestId(), account.id));
        QTRY_COMPARE(completed.size(), 2);
        QCOMPARE(completed[1][2].toString(), QString());
        QCOMPARE(AccountStore(path_).load().snapshot.accounts.size(), 0);
        QCOMPARE(vault_->size(), 0);
    }
    void registeredCalendarVaultFailuresStayLocal_data() {
        QTest::addColumn<QString>("providerId");
        QTest::addColumn<VaultStatus>("failure");
        QTest::addColumn<QString>("error");
        QTest::addColumn<QString>("status");
        QTest::addColumn<QString>("validation");
        for (const auto &provider : {QStringLiteral("google"), QStringLiteral("microsoft")}) {
            QTest::addRow("%s-locked", qPrintable(provider)) << provider << VaultStatus::Locked
                << QString("vault-locked") << QString("vault-locked") << QString("blocked");
            QTest::addRow("%s-missing", qPrintable(provider)) << provider << VaultStatus::NotFound
                << QString("credentials-missing") << QString("reconnect-required") << QString("blocked");
            QTest::addRow("%s-invalid", qPrintable(provider)) << provider << VaultStatus::Invalid
                << QString("vault-error") << QString("reconnect-required") << QString("blocked");
            QTest::addRow("%s-unavailable", qPrintable(provider)) << provider << VaultStatus::Unavailable
                << QString("vault-unavailable") << QString("storage-error") << QString("failed");
            QTest::addRow("%s-failed", qPrintable(provider)) << provider << VaultStatus::Failed
                << QString("vault-error") << QString("storage-error") << QString("failed");
            QTest::addRow("%s-cancelled", qPrintable(provider)) << provider << VaultStatus::Cancelled
                << QString("cancelled") << QString("connected") << QString("valid");
        }
    }
    void registeredCalendarVaultFailuresStayLocal() {
        QFETCH(QString, providerId);
        QFETCH(VaultStatus, failure);
        QFETCH(QString, error);
        QFETCH(QString, status);
        QFETCH(QString, validation);
        const bool google = providerId == "google";
        if (google) addGoogle();
        else addMicrosoft();
        const auto account = resolved(AccountStore(path_).load().snapshot, 0);
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->BeginServiceAuthorization(requestId(), account.id, "calendar"));
        QTRY_VERIFY(google ? google_->busy() : microsoft_->busy());
        const auto authorization = registered(providerId, "calendar", account.identity);
        if (google) {
            google_->cancel();
            emit google_->serviceAuthorized(authorization);
        } else {
            microsoft_->cancel();
            emit microsoft_->serviceAuthorized(authorization);
        }
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed.first().at(2).toString(), QString());
        add("unrelated-nextcloud");
        const auto saved = AccountStore(path_).load().snapshot;
        const auto before = accounts();
        QCOMPARE(before.size(), 2);
        QCOMPARE(before.first().toObject()["calendarStatus"].toString(), QString("connected"));
        const auto requests = network_->requests.size();
        completed.clear();
        vault_->state = failure;
        QVERIFY(service_->CheckCalendars(requestId(), account.id));
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed.first().at(2).toString(), error);
        QCOMPARE(network_->requests.size(), requests);
        const auto after = accounts();
        QCOMPARE(after.size(), 2);
        QCOMPARE(after.last(), before.last());
        const auto row = after.first().toObject();
        QCOMPARE(row["status"], before.first().toObject()["status"]);
        QCOMPARE(row["calendarStatus"].toString(), status);
        const auto calendar = row["services"].toObject()["calendar"].toObject();
        QCOMPARE(calendar["validation"].toString(), validation);
        QCOMPARE(calendar["authorization"].toString(), status == "reconnect-required" ? status : QString("authorized"));
        QCOMPARE(calendar["connectionErrorCode"].toString(), failure == VaultStatus::Cancelled ? QString() : status);
        if (failure == VaultStatus::Cancelled) QCOMPARE(after, before);
        vault_->state = VaultStatus::Ready;
        createService();
        const auto reopened = accounts();
        QCOMPARE(reopened.size(), 2);
        QCOMPARE(reopened.first().toObject()["calendarStatus"].toString(), QString("saved"));
        QCOMPARE(reopened.last().toObject()["id"], before.last().toObject()["id"]);
        QCOMPARE(AccountStore(path_).load().snapshot, saved);
    }
    void apiLeaseRotatesMailCredentialOnly_data() {
        QTest::addColumn<QString>("providerId");
        QTest::addColumn<QString>("fault");
        QTest::newRow("google") << QString("google") << QString();
        QTest::newRow("microsoft") << QString("microsoft") << QString();
        QTest::newRow("fastmail") << QString("fastmail") << QString();
        QTest::newRow("locked") << QString("google") << QString("locked");
        QTest::newRow("failed-rotation") << QString("fastmail") << QString("write");
        QTest::newRow("expired") << QString("fastmail") << QString("expired");
        QTest::newRow("wrong-resource") << QString("google") << QString("resource");
        QTest::newRow("wrong-scope") << QString("microsoft") << QString("scope");
        QTest::newRow("wrong-token") << QString("fastmail") << QString("token");
    }
    void apiLeaseRotatesMailCredentialOnly() {
        QFETCH(QString, providerId);
        QFETCH(QString, fault);
        if (providerId == "google") addGoogle();
        else if (providerId == "microsoft") addMicrosoft();
        else addFastmail();
        const auto account = resolved(AccountStore(path_).load().snapshot, 0);
        auto authorization = registered(providerId, "email", account.identity);
        if (providerId == "fastmail")
            authorization.details.resourceId = account.identity;
        auto authorize = [&] {
            if (providerId == "google") {
                QTRY_VERIFY(google_->busy());
                google_->cancel(); emit google_->serviceAuthorized(authorization);
            } else if (providerId == "microsoft") {
                QTRY_VERIFY(microsoft_->busy());
                microsoft_->cancel(); emit microsoft_->serviceAuthorized(authorization);
            } else {
                QTRY_VERIFY(fastmail_->busy());
                fastmail_->cancel(); emit fastmail_->serviceAuthorized(authorization);
            }
        };
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->BeginServiceAuthorization(requestId(), account.id, "email"));
        authorize();
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed.first()[2].toString(), QString());
        QVERIFY(service_->SetEmailConsumerState(requestId(), account.id, "active", false));
        QTRY_COMPARE(completed.size(), 2);
        QCOMPARE(completed.last()[2].toString(), QString());
        const auto before = service_->emailCredentialLeaseSnapshot();
        QCOMPARE(before.emailConsumerBindings.size(), 1);
        const auto binding = before.emailConsumerBindings.constFirst();
        const auto grantId = findEmailConnection(before, account.id)->grantIds.constFirst();
        const auto request = HyprShelld::EmailCredentialLease::Request{
            requestId(), binding.profileId, "api", binding.bindingReceipt, binding.generation, {}, {}};
        std::optional<EmailCredentialLeaseResolution> result;
        auto complete = [&](EmailCredentialLeaseResolution value) { result = std::move(value); };
        auto stale = request;
        stale.bindingReceipt = requestId();
        QVERIFY(!service_->requestEmailApiLease(stale, complete));
        stale = request;
        ++stale.bindingGeneration;
        QVERIFY(!service_->requestEmailApiLease(stale, complete));
        QVERIFY(!result);
        if (fault == "locked") vault_->state = VaultStatus::Locked;
        if (fault == "write") vault_->failWriteAt = vault_->writes.load() + 1;
        QVERIFY(service_->requestEmailApiLease(request, complete));
        QVERIFY(!service_->requestEmailApiLease(request, complete));
        if (fault != "locked") {
            if (providerId == "fastmail") {
                QTRY_VERIFY(fastmail_->busy());
                const auto pending = AccountStore(path_).load().snapshot;
                QVERIFY(findGrant(pending, grantId)->renewalPending);
                QVERIFY(!prepareEmailApiLease(pending, request));
            }
            authorization.credential.refreshToken = "synthetic-rotated-refresh";
            authorization.mailAccessToken = fault == "token"
                ? authorization.credential.refreshToken : QByteArray("synthetic-access");
            authorization.mailAccessExpiresAtUnixMs = QDateTime::currentMSecsSinceEpoch()
                + (fault == "expired" ? -1 : 3600000);
            if (fault == "scope") authorization.grantedScopes.removeLast();
            if (fault == "resource") authorization.details.resourceId = "other";
            authorize();
        }
        QTRY_VERIFY(result.has_value());
        QCOMPARE(completed.size(), 2);
        QVERIFY(!vault_->lastReadAllowedPrompt);
        const auto after = AccountStore(path_).load().snapshot;
        QVERIFY(validAccountSnapshot(after));
        QCOMPARE(result->granted, fault.isEmpty());
        if (!result->granted) {
            QVERIFY(!result->errorCode.isEmpty());
            QVERIFY(result->lease.secret.isEmpty());
        }
        if (fault == "write") {
            QVERIFY(!vault_->lastWriteAllowedPrompt);
            QVERIFY(findGrant(after, grantId)->renewalPending);
            QVERIFY(!service_->requestEmailApiLease(request, complete));
        }
        if (fault == "write" || fault == "locked" || fault == "scope" || fault == "resource")
            return;
        QVERIFY(!vault_->lastWriteAllowedPrompt);
        QCOMPARE(after.emailConsumerBindings.size(), 1);
        const auto updated = after.emailConsumerBindings.constFirst();
        QCOMPARE(updated.bindingReceipt, binding.bindingReceipt);
        QCOMPARE(updated.generation, binding.generation);
        QVERIFY(updated.credentialGenerations != binding.credentialGenerations);
        QCOMPARE(vault_->size(), 2);
        const auto *grant = findGrant(after, grantId);
        QVERIFY(grant && !grant->renewalPending);
        const auto stored = vault_->read(grant->credential, false, nullptr).credential;
        QCOMPARE(stored.refreshToken, authorization.credential.refreshToken);
        QVERIFY(!serializeCredential(stored).contains("synthetic-access"));
        if (!result->granted) return;
        const auto &lease = result->lease;
        QCOMPARE(lease.loginName, account.identity);
        QCOMPARE(lease.secret, authorization.mailAccessToken);
        QCOMPARE(lease.endpoint.protocol, binding.adapterKind);
        QCOMPARE(lease.credentialGeneration, grant->credential.generation);
        QVERIFY(emailCredentialLeaseStillAuthorized(after, lease));
        QVERIFY(!emailCredentialLeaseStillAuthorized(before, lease));
        auto bad = lease;
        bad.endpoint.host = "other.example.test";
        QVERIFY(!emailCredentialLeaseStillAuthorized(after, bad));
        bad = lease;
        bad.expiresAtUnixMs = QDateTime::currentMSecsSinceEpoch() - 1;
        QVERIFY(!emailCredentialLeaseStillAuthorized(after, bad));
    }
    void registeredServiceAuthorizationData_data() {
        QTest::addColumn<QString>("providerId");
        QTest::addColumn<QString>("kind");
        QTest::newRow("google-email") << QString("google") << QString("email");
        QTest::newRow("google-files") << QString("google") << QString("files");
        QTest::newRow("microsoft-calendar") << QString("microsoft") << QString("calendar");
        QTest::newRow("microsoft-email") << QString("microsoft") << QString("email");
        QTest::newRow("microsoft-files") << QString("microsoft") << QString("files");
        QTest::newRow("fastmail-email") << QString("fastmail") << QString("email");
    }
    void registeredServiceAuthorizationData() {
        QFETCH(QString, providerId);
        QFETCH(QString, kind);
        if (providerId == QStringLiteral("google")) addGoogle();
        else if (providerId == QStringLiteral("microsoft")) addMicrosoft();
        else addFastmail();
        const auto before = AccountStore(path_).load().snapshot;
        const auto account = resolved(before, 0);
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->BeginServiceAuthorization(requestId(), account.id, kind));
        if (providerId == QStringLiteral("google")) QTRY_VERIFY(google_->busy());
        else if (providerId == QStringLiteral("microsoft")) QTRY_VERIFY(microsoft_->busy());
        else QTRY_VERIFY(fastmail_->busy());
        const auto authorization = registered(providerId, kind, account.identity);
        if (providerId == QStringLiteral("google")) {
            google_->cancel(); emit google_->serviceAuthorized(authorization);
        } else if (providerId == QStringLiteral("microsoft")) {
            microsoft_->cancel(); emit microsoft_->serviceAuthorized(authorization);
        } else {
            fastmail_->cancel(); emit fastmail_->serviceAuthorized(authorization);
        }
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed[0][2].toString(), QString());
        const auto after = AccountStore(path_).load().snapshot;
        QVERIFY(validAccountSnapshot(after));
        QCOMPARE(after.accounts.first().primaryGrantId, before.accounts.first().primaryGrantId);
        const auto *connection = kind == QStringLiteral("calendar") ? findCalendarConnection(after, account.id)
            : kind == QStringLiteral("email") ? findEmailConnection(after, account.id)
            : findFilesConnection(after, account.id);
        QVERIFY(connection && connection->registered);
        QCOMPARE(connection->adapter, authorization.adapter);
        QCOMPARE(connection->registered->authorizedOperations, authorization.details.authorizedOperations);
        const auto row = accounts().first().toObject();
        QCOMPARE(row.value(kind).toObject().value("connectionMethod").toString(), QString("provider-api"));
        const auto state = row.value("services").toObject().value(kind).toObject();
        QCOMPARE(state.value("authorization").toString(), QString("authorized"));
        QCOMPARE(state.value("consumerState").toString(), QString("off"));
        QCOMPARE(state.value("syncHealth").toString(), QString("not-running"));
        QCOMPARE(vault_->size(), 2);
    }
    void fastmailServiceCheckMarksUncertainBeforeNetworkAndReconnectsIndependently() {
        addFastmail();
        const auto account = resolved(AccountStore(path_).load().snapshot, 0);
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->BeginServiceAuthorization(requestId(), account.id, QStringLiteral("email")));
        QTRY_VERIFY(fastmail_->busy());
        fastmail_->cancel();
        emit fastmail_->serviceAuthorized(registered(QStringLiteral("fastmail"), QStringLiteral("email"), account.identity));
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed[0][2].toString(), QString());
        QVERIFY(service_->CheckEmail(requestId(), account.id));
        QTRY_VERIFY(fastmail_->busy());
        const auto pending = AccountStore(path_).load().snapshot;
        const auto *connection = findEmailConnection(pending, account.id);
        QVERIFY(connection);
        QVERIFY(findGrant(pending, connection->grantIds.first())->renewalPending);
        fastmail_->cancel();
        emit fastmail_->failed(QStringLiteral("network"));
        QTRY_COMPARE(completed.size(), 2);
        QCOMPARE(completed[1][2].toString(), QString("fastmail-renewal-uncertain"));
        QVERIFY(!service_->CheckEmail(requestId(), account.id));
        service_.reset();
        createService();
        const auto state = accounts().first().toObject().value("services").toObject().value("email").toObject();
        QCOMPARE(state.value("authorization").toString(), QString("reconnect-required"));
        QVERIFY(!service_->CheckEmail(requestId(), account.id));
        QSignalSpy reconnected(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->BeginServiceAuthorization(requestId(), account.id, QStringLiteral("email")));
        QTRY_VERIFY(fastmail_->busy());
        fastmail_->cancel();
        auto replacement = registered(QStringLiteral("fastmail"), QStringLiteral("email"), account.identity);
        replacement.credential.refreshToken = "replacement-fastmail-service-refresh";
        emit fastmail_->serviceAuthorized(replacement);
        QTRY_COMPARE(reconnected.size(), 1);
        QCOMPARE(reconnected[0][2].toString(), QString());
        const auto after = AccountStore(path_).load().snapshot;
        QVERIFY(!findGrant(after, findEmailConnection(after, account.id)->grantIds.first())->renewalPending);
        QCOMPARE(vault_->size(), 2);
    }
    void missingRegisteredClientBlocksOnlyProviderNetworkAndKeepsLocalDisconnect() {
        addGoogle();
        const auto account = resolved(AccountStore(path_).load().snapshot, 0);
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->BeginServiceAuthorization(requestId(), account.id, QStringLiteral("calendar")));
        QTRY_VERIFY(google_->busy());
        google_->cancel();
        emit google_->serviceAuthorized(registered(QStringLiteral("google"), QStringLiteral("calendar"), account.identity));
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed[0][2].toString(), QString());
        service_.reset();
        GoogleProvider::Options changed;
        changed.clientId = QStringLiteral("other-client.apps.googleusercontent.com");
        google_ = std::make_unique<GoogleProvider>(network_.get(), changed);
        createService();
        const auto state = accounts().first().toObject().value("services").toObject().value("calendar").toObject();
        QCOMPARE(state.value("readiness").toString(), QString("registration-unavailable"));
        QCOMPARE(state.value("authorization").toString(), QString("authorized"));
        const auto calls = vault_->calls.load();
        QVERIFY(!service_->BeginServiceAuthorization(requestId(), account.id, QStringLiteral("calendar")));
        QVERIFY(!service_->CheckCalendars(requestId(), account.id));
        QCOMPARE(vault_->calls.load(), calls);
        QSignalSpy disconnected(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->DisconnectCalendars(requestId(), account.id));
        QTRY_COMPARE(disconnected.size(), 1);
        QCOMPARE(disconnected[0][2].toString(), QString());
        QCOMPARE(AccountStore(path_).load().snapshot.accounts.size(), 1);
    }
    void serviceProjectionSeparatesProviderImplementationAuthorizationAndConsumers() {
        add();
        const auto row = accounts().first().toObject();
        const auto services = row.value("services").toObject();
        QCOMPARE(services.size(), 3);
        const auto calendar = services.value("calendar").toObject();
        QCOMPARE(calendar.value("providerCapability").toString(), QString("available"));
        QCOMPARE(calendar.value("implementation").toString(), QString("implemented"));
        QCOMPARE(calendar.value("readiness").toString(), QString("ready"));
        QCOMPARE(calendar.value("authorization").toString(), QString("not-authorized"));
        QCOMPARE(calendar.value("validation").toString(), QString("not-checked"));
        QVERIFY(!calendar.value("consumerEnabled").toBool());
        QCOMPARE(calendar.value("consumerState").toString(), QString("off"));
        QCOMPARE(calendar.value("syncHealth").toString(), QString("not-running"));

        const auto email = services.value("email").toObject();
        QCOMPARE(email.value("providerCapability").toString(), QString("conditional"));
        QCOMPARE(email.value("implementation").toString(), QString("implemented"));
        QCOMPARE(email.value("readiness").toString(), QString("ready"));
        QCOMPARE(email.value("authorization").toString(), QString("not-authorized"));
        QVERIFY(!email.value("consumerEnabled").toBool());
        QCOMPARE(email.value("consumerState").toString(), QString("off"));

        const auto files = services.value("files").toObject();
        QCOMPARE(files.value("providerCapability").toString(), QString("available"));
        QCOMPARE(files.value("implementation").toString(), QString("implemented"));
        QCOMPARE(files.value("readiness").toString(), QString("ready"));
        QCOMPARE(files.value("authorization").toString(), QString("not-authorized"));
        QVERIFY(!files.value("consumerEnabled").toBool());
        QVERIFY(!service_->GetSnapshot().contains("credentialGeneration"));
        QVERIFY(!service_->GetSnapshot().contains("sentinel-account-secret"));
    }
    void serviceProjectionCoversEveryCurrentProviderTopology() {
        add();
        addGoogle();
        addMicrosoft();
        addFastmail();
        addCalendar("icloud");
        addCalendar("yahoo");
        addCalendar("fastmail");
        addCalendar("caldav");

        QHash<QString, QJsonObject> projected;
        for (const auto &value : accounts()) {
            const auto row = value.toObject();
            const auto key = row.value("provider").toString() + '/'
                + (row.value("calendarOnly").toBool() ? '1' : '0');
            projected.insert(key, row.value("services").toObject());
        }
        QCOMPARE(projected.size(), 8);

        struct Expected {
            QString key;
            QString calendarImplementation;
            QString calendarAuthorization;
            QString emailCapability;
            QString emailImplementation;
            QString filesCapability;
            QString filesImplementation;
        };
        const QList<Expected> expected{
            {"nextcloud/0", "implemented", "not-authorized", "conditional", "implemented", "available", "implemented"},
            {"google/0", "implemented", "not-authorized", "available", "implemented", "available", "implemented"},
            {"microsoft/0", "implemented", "not-authorized", "available", "implemented", "available", "implemented"},
            {"fastmail/0", "implemented", "not-authorized", "available", "implemented", "available", "implemented"},
            {"icloud/1", "implemented", "authorized", "available", "implemented", "conditional", "experimental"},
            {"yahoo/1", "implemented", "authorized", "available", "implemented", "not-offered", "not-implemented"},
            {"fastmail/1", "implemented", "authorized", "available", "implemented", "available", "implemented"},
            {"caldav/1", "implemented", "authorized", "not-offered", "not-implemented", "not-offered", "not-implemented"},
        };
        for (const auto &entry : expected) {
            QVERIFY2(projected.contains(entry.key), qPrintable(entry.key));
            const auto services = projected.value(entry.key);
            const auto calendar = services.value("calendar").toObject();
            QCOMPARE(calendar.value("providerCapability").toString(), QString("available"));
            QCOMPARE(calendar.value("implementation").toString(), entry.calendarImplementation);
            QCOMPARE(calendar.value("authorization").toString(), entry.calendarAuthorization);
            QCOMPARE(calendar.value("readiness").toString(),
                entry.calendarImplementation == "implemented" ? QString("ready") : QString("not-applicable"));
            const auto email = services.value("email").toObject();
            QCOMPARE(email.value("providerCapability").toString(), entry.emailCapability);
            QCOMPARE(email.value("implementation").toString(), entry.emailImplementation);
            QVERIFY(!email.value("consumerEnabled").toBool());
            QCOMPARE(email.value("consumerState").toString(), QString("off"));
            const auto files = services.value("files").toObject();
            QCOMPARE(files.value("providerCapability").toString(), entry.filesCapability);
            QCOMPARE(files.value("implementation").toString(), entry.filesImplementation);
            if (entry.filesImplementation == QStringLiteral("experimental"))
                QCOMPARE(files.value("readiness").toString(), QStringLiteral("dependency-unavailable"));
            QVERIFY(!files.value("consumerEnabled").toBool());
            QCOMPARE(files.value("consumerState").toString(), QString("off"));
        }
    }
    void passwordMailCreateCheckRestartDisconnectAndSnapshotStaySecretFree() {
        addFastmailMail();
        auto saved = AccountStore(path_).load().snapshot;
        QVERIFY(validAccountSnapshot(saved));
        QCOMPARE(saved.accounts.size(), 1);
        QCOMPARE(saved.grants.size(), 1);
        QCOMPARE(saved.serviceConnections.size(), 1);
        const auto account = resolved(saved, 0);
        QVERIFY(account.email);
        const auto &grant = saved.grants.constFirst();
        QCOMPARE(saved.accounts[0].primaryGrantId, grant.id);
        QCOMPARE(grant.authType, QString("mail-password"));
        QCOMPARE(grant.roles, QStringList({"incoming", "outgoing"}));
        QCOMPARE(grant.audiences, QStringList({"imaps://imap.fastmail.com:993",
                                               "smtps://smtp.fastmail.com:465"}));
        QCOMPARE(vault_->size(), 1);
        const auto credential = vault_->items.value(FakeVault::key(grant.credential));
        QCOMPARE(credential.providerId, QString("mail-password"));
        QCOMPARE(credential.authorities, grant.audiences);

        auto row = accounts().first().toObject();
        const auto email = row.value("email").toObject();
        QCOMPARE(email.value("incoming").toObject().value("security").toString(), QString("implicit-tls"));
        QCOMPARE(email.value("incoming").toObject().value("authentication").toString(), QString("password"));
        const auto state = row.value("services").toObject().value("email").toObject();
        QCOMPARE(state.value("authorization").toString(), QString("authorized"));
        QCOMPARE(state.value("validation").toString(), QString("valid"));
        QCOMPARE(state.value("readiness").toString(), QString("ready"));
        QCOMPARE(state.value("consumerState").toString(), QString("off"));
        QVERIFY(!service_->GetSnapshot().contains("sentinel-mail-password"));
        QVERIFY(!service_->GetSnapshot().contains(grant.credential.generation));

        const int probes = mailBackend_->count();
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->CheckEmail(requestId(), account.id));
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed[0][2].toString(), QString());
        QCOMPARE(mailBackend_->count(), probes + 2);

        const int calls = vault_->calls;
        service_.reset(); createService();
        QCOMPARE(vault_->calls.load(), calls);
        row = accounts().first().toObject();
        QCOMPARE(row.value("services").toObject().value("email").toObject()
                     .value("validation").toString(), QString("not-checked"));
        QSignalSpy disconnected(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->DisconnectEmail(requestId(), account.id));
        QTRY_COMPARE(disconnected.size(), 1);
        QCOMPARE(disconnected[0][2].toString(), QString());
        QVERIFY(accounts().isEmpty());
        QCOMPARE(vault_->size(), 0);
    }
    void distinctMailAttachFailureAndDisconnectPreserveCalendarAndUnrelatedCredentials() {
        addCalendar("fastmail");
        const auto calendarSnapshot = AccountStore(path_).load().snapshot;
        const auto calendar = resolved(calendarSnapshot, 0);
        addFastmailMail(calendar.id, false, "sentinel-incoming-password", "sentinel-outgoing-password");
        auto attached = AccountStore(path_).load().snapshot;
        QVERIFY(validAccountSnapshot(attached));
        const auto attachedAccount = resolved(attached, 0);
        QCOMPARE(attachedAccount.calendar, calendar.calendar);
        QVERIFY(attachedAccount.email);
        const auto *mail = findEmailConnection(attached, calendar.id);
        QVERIFY(mail);
        QCOMPARE(mail->grantIds.size(), 2);
        QCOMPARE(vault_->size(), 3);

        mailBackend_->status = MailProbeStatus::AuthenticationRejected;
        QSignalSpy failed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->BeginMailPassword(requestId(), calendar.id, "fastmail",
            "imap.fastmail.com", 993, "implicit-tls", "alice@example.test", "replacement-incoming",
            "smtp.fastmail.com", 465, "implicit-tls", "sender@example.test", "replacement-outgoing"));
        QTRY_COMPARE(failed.size(), 1);
        QCOMPARE(failed[0][2].toString(), QString("authentication-rejected"));
        QCOMPARE(AccountStore(path_).load().snapshot, attached);
        QCOMPARE(vault_->size(), 3);
        QVERIFY(!service_->GetSnapshot().contains("replacement-incoming"));
        mailBackend_->status = MailProbeStatus::Ready;

        QSignalSpy disconnected(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->DisconnectEmail(requestId(), calendar.id));
        QTRY_COMPARE(disconnected.size(), 1);
        QCOMPARE(disconnected[0][2].toString(), QString());
        const auto after = AccountStore(path_).load().snapshot;
        QCOMPARE(after.accounts.size(), 1);
        QCOMPARE(resolved(after, 0).calendar, calendar.calendar);
        QVERIFY(!resolved(after, 0).email);
        QCOMPARE(vault_->size(), 1);
    }
    void webDavCreateCheckRestartDisconnectUsesMetadataOnlyProjection() {
        addFastmailFiles();
        auto saved = AccountStore(path_).load().snapshot;
        QVERIFY(validAccountSnapshot(saved));
        const auto account = resolved(saved, 0);
        QVERIFY(account.files);
        QCOMPARE(saved.grants.size(), 1);
        QCOMPARE(saved.grants[0].roles, QStringList({"files"}));
        QCOMPARE(saved.grants[0].audiences, QStringList({"https://myfiles.fastmail.com/"}));
        QCOMPARE(vault_->size(), 1);
        auto files = accounts().first().toObject().value("files").toObject();
        QCOMPARE(files.value("quotaAvailableBytes").toString(), QString("2048"));
        QCOMPARE(files.value("quotaUsedBytes").toString(), QString("512"));
        QVERIFY(!files.contains("entries"));
        QVERIFY(!service_->GetSnapshot().contains("sentinel-webdav-password"));

        QSignalSpy checked(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->CheckFiles(requestId(), account.id));
        QTRY_VERIFY(webdav_->busy());
        const auto root = account.files->details.endpoint.server;
        webdav_->cancel();
        emit webdav_->discovered({root, "Renamed Files", {"1"}, {"OPTIONS", "PROPFIND"}, {}, {}});
        QTRY_COMPARE(checked.size(), 1);
        QCOMPARE(checked[0][2].toString(), QString());
        files = accounts().first().toObject().value("files").toObject();
        QCOMPARE(files.value("quotaAvailableBytes").toString(), QString());
        QCOMPARE(files.value("quotaUsedBytes").toString(), QString());
        QCOMPARE(files.value("displayName").toString(), QString("Renamed Files"));

        const int calls = vault_->calls;
        service_.reset(); createService();
        QCOMPARE(vault_->calls.load(), calls);
        QSignalSpy disconnected(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->DisconnectFiles(requestId(), account.id));
        QTRY_COMPARE(disconnected.size(), 1);
        QCOMPARE(disconnected[0][2].toString(), QString());
        QVERIFY(accounts().isEmpty());
        QCOMPARE(vault_->size(), 0);
    }
    void nextcloudFilesReuseExactPrimaryGrantAndDisconnectKeepsIdentity() {
        add();
        const auto before = AccountStore(path_).load().snapshot;
        const auto account = resolved(before, 0);
        const auto primary = before.accounts[0].primaryGrantId;
        const auto generation = account.credentialGeneration;
        QSignalSpy connected(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->ConnectFiles(requestId(), account.id, "nextcloud", {}, {}, {}));
        QTRY_VERIFY(webdav_->busy());
        const auto root = WebDavProvider::canonicalRoot("nextcloud", account.server, "login-alice");
        webdav_->cancel();
        emit webdav_->discovered({root, "Nextcloud Files", {"1"}, {"OPTIONS", "PROPFIND"}, {}, {}});
        QTRY_COMPARE(connected.size(), 1);
        QCOMPARE(connected[0][2].toString(), QString());
        const auto attached = AccountStore(path_).load().snapshot;
        const auto *files = findFilesConnection(attached, account.id);
        QVERIFY(files);
        QCOMPARE(files->grantIds, QStringList({primary}));
        QCOMPARE(attached.grants.size(), 1);
        QCOMPARE(resolved(attached, 0).credentialGeneration, generation);
        QCOMPARE(vault_->size(), 1);

        QList<QByteArray> delivered;
        auto accept = [&](const QByteArray &secret) { delivered.append(secret); };
        QVERIFY(!service_->requestDriveCredential(account.id, accept));
        QVERIFY(service_->requestDriveCredential(files->id, accept));
        QTRY_COMPARE(delivered.size(), 1);
        QVERIFY(delivered.takeFirst() == "sentinel-account-secret");
        QVERIFY(!vault_->lastReadAllowedPrompt);
        QVERIFY(!service_->GetSnapshot().contains("sentinel-account-secret"));
        vault_->state = VaultStatus::Locked;
        QVERIFY(service_->requestDriveCredential(files->id, accept));
        QTRY_COMPARE(delivered.size(), 1);
        QVERIFY(delivered.takeFirst().isEmpty());
        QVERIFY(!vault_->lastReadAllowedPrompt);
        vault_->state = VaultStatus::Ready;
        QCOMPARE(connected.size(), 1);

        QSignalSpy disconnected(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->DisconnectFiles(requestId(), account.id));
        QTRY_COMPARE(disconnected.size(), 1);
        QCOMPARE(disconnected[0][2].toString(), QString());
        const auto after = AccountStore(path_).load().snapshot;
        QCOMPARE(after.accounts.size(), 1);
        QVERIFY(!resolved(after, 0).files);
        QCOMPARE(after.accounts[0].primaryGrantId, primary);
        QCOMPARE(vault_->size(), 1);
    }
    void webDavOnlyAccountDoesNotAdvertiseMailAndFixedPresetsRejectServerInput() {
        const int calls = vault_->calls;
        QVERIFY(!service_->ConnectFiles(requestId(), {}, "fastmail",
            "https://myfiles.fastmail.com/", "alice@example.test", "fixed-preset-password"));
        QCOMPARE(vault_->calls.load(), calls);
        QVERIFY(accounts().isEmpty());

        QSignalSpy connected(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->ConnectFiles(requestId(), {}, "webdav",
            "https://dav.example.test/files/alice/", "alice@example.test", "webdav-only-password"));
        QTRY_VERIFY(webdav_->busy());
        webdav_->cancel();
        emit webdav_->discovered({"https://dav.example.test/files/alice/", "WebDAV Files",
            {"1"}, {"OPTIONS", "PROPFIND"}, {}, {}});
        QTRY_COMPARE(connected.size(), 1);
        QCOMPARE(connected[0][2].toString(), QString());
        const auto row = accounts().first().toObject();
        QCOMPARE(row.value("provider").toString(), QString("webdav"));
        const auto email = row.value("services").toObject().value("email").toObject();
        const auto calendar = row.value("services").toObject().value("calendar").toObject();
        QCOMPARE(calendar.value("providerCapability").toString(), QString("not-offered"));
        QCOMPARE(calendar.value("implementation").toString(), QString("not-implemented"));
        QCOMPARE(calendar.value("readiness").toString(), QString("not-applicable"));
        QCOMPARE(calendar.value("authorization").toString(), QString("not-applicable"));
        QCOMPARE(email.value("providerCapability").toString(), QString("not-offered"));
        QCOMPARE(email.value("implementation").toString(), QString("not-implemented"));
        QCOMPARE(email.value("authorization").toString(), QString("not-applicable"));
        const auto files = row.value("services").toObject().value("files").toObject();
        QCOMPARE(files.value("providerCapability").toString(), QString("available"));
        QCOMPARE(files.value("implementation").toString(), QString("implemented"));
        QCOMPARE(files.value("authorization").toString(), QString("authorized"));
    }
    void webDavWireAliasAttachesToCustomAccountWithoutChangingProviderIdentity() {
        QSignalSpy mailConnected(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->BeginMailPassword(requestId(), {}, "custom",
            "imap.example.test", 993, "implicit-tls", "alice@example.test", "custom-mail-password",
            "smtp.example.test", 587, "starttls-required", "alice@example.test", "custom-mail-password"));
        QTRY_COMPARE(mailConnected.size(), 1);
        QCOMPARE(mailConnected[0][2].toString(), QString());
        const auto mailAccount = resolved(AccountStore(path_).load().snapshot, 0);
        QCOMPARE(mailAccount.providerId, QString("custom"));

        QSignalSpy filesConnected(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->ConnectFiles(requestId(), mailAccount.id, "webdav",
            "https://dav.example.test/files/alice/", "alice@example.test", "custom-files-password"));
        QTRY_VERIFY(webdav_->busy());
        webdav_->cancel();
        emit webdav_->discovered({"https://dav.example.test/files/alice/", "Custom Files",
            {"1"}, {"OPTIONS", "PROPFIND"}, {}, {}});
        QTRY_COMPARE(filesConnected.size(), 1);
        QCOMPARE(filesConnected[0][2].toString(), QString());
        const auto attached = resolved(AccountStore(path_).load().snapshot, 0);
        QCOMPARE(attached.providerId, QString("custom"));
        QVERIFY(attached.email);
        QVERIFY(attached.files);

        const auto services = accounts().first().toObject().value("services").toObject();
        const auto calendar = services.value("calendar").toObject();
        QCOMPARE(calendar.value("providerCapability").toString(), QString("conditional"));
        QCOMPARE(calendar.value("implementation").toString(), QString("not-implemented"));
        QCOMPARE(calendar.value("readiness").toString(), QString("not-applicable"));
        QCOMPARE(calendar.value("authorization").toString(), QString("not-authorized"));
        QCOMPARE(calendar.value("consumerState").toString(), QString("unavailable"));
        const auto email = services.value("email").toObject();
        QCOMPARE(email.value("providerCapability").toString(), QString("conditional"));
        QCOMPARE(email.value("implementation").toString(), QString("implemented"));
        QCOMPARE(email.value("authorization").toString(), QString("authorized"));
        const auto files = services.value("files").toObject();
        QCOMPARE(files.value("providerCapability").toString(), QString("conditional"));
        QCOMPARE(files.value("implementation").toString(), QString("implemented"));
        QCOMPARE(files.value("authorization").toString(), QString("authorized"));
    }
    void conditionalSynologyProjectionKeepsUnsupportedCalendarSeparateFromMailAndFiles() {
        QSignalSpy connected(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->BeginMailPassword(requestId(), {}, "synology",
            "imap.nas.example.test", 993, "implicit-tls", "alice", "synology-mail-password",
            "smtp.nas.example.test", 587, "starttls-required", "alice", "synology-mail-password"));
        QTRY_COMPARE(connected.size(), 1);
        QCOMPARE(connected[0][2].toString(), QString());

        const auto services = accounts().first().toObject().value("services").toObject();
        const auto calendar = services.value("calendar").toObject();
        QCOMPARE(calendar.value("providerCapability").toString(), QString("conditional"));
        QCOMPARE(calendar.value("implementation").toString(), QString("not-implemented"));
        QCOMPARE(calendar.value("readiness").toString(), QString("not-applicable"));
        QCOMPARE(calendar.value("authorization").toString(), QString("not-authorized"));
        const auto email = services.value("email").toObject();
        QCOMPARE(email.value("providerCapability").toString(), QString("conditional"));
        QCOMPARE(email.value("implementation").toString(), QString("implemented"));
        QCOMPARE(email.value("authorization").toString(), QString("authorized"));
        const auto files = services.value("files").toObject();
        QCOMPARE(files.value("providerCapability").toString(), QString("conditional"));
        QCOMPARE(files.value("implementation").toString(), QString("implemented"));
        QCOMPARE(files.value("authorization").toString(), QString("not-authorized"));
    }
    void typedServiceCredentialsRejectForeignOAuthFieldsBeforeNetworkUse() {
        addFastmailMail();
        auto saved = AccountStore(path_).load().snapshot;
        const auto mailAccount = resolved(saved, 0);
        const auto mailReference = findEmailConnection(saved, mailAccount.id)->grantIds.constFirst();
        const auto *mailGrant = findGrant(saved, mailReference);
        QVERIFY(mailGrant);
        vault_->items[FakeVault::key(mailGrant->credential)].refreshToken = "foreign-oauth-token";
        const int mailProbes = mailBackend_->count();
        QSignalSpy mailChecked(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->CheckEmail(requestId(), mailAccount.id));
        QTRY_COMPARE(mailChecked.size(), 1);
        QCOMPARE(mailChecked[0][2].toString(), QString("invalid-credentials"));
        QCOMPARE(mailBackend_->count(), mailProbes);

        service_.reset();
        path_ = directory_.filePath(requestId() + "/accounts.json");
        vault_ = std::make_shared<FakeVault>();
        createService();
        addFastmailFiles();
        saved = AccountStore(path_).load().snapshot;
        const auto filesAccount = resolved(saved, 0);
        const auto *filesConnection = findFilesConnection(saved, filesAccount.id);
        QVERIFY(filesConnection);
        const auto *filesGrant = findGrant(saved, filesConnection->grantIds.constFirst());
        QVERIFY(filesGrant);
        vault_->items[FakeVault::key(filesGrant->credential)].nonce = "foreign-oauth-nonce";
        QSignalSpy filesChecked(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->CheckFiles(requestId(), filesAccount.id));
        QTRY_COMPARE(filesChecked.size(), 1);
        QCOMPARE(filesChecked[0][2].toString(), QString("invalid-credentials"));
        QVERIFY(!webdav_->busy());

        service_.reset();
        path_ = directory_.filePath(requestId() + "/accounts.json");
        vault_ = std::make_shared<FakeVault>();
        createService();
        add();
        saved = AccountStore(path_).load().snapshot;
        const auto nextcloudAccount = resolved(saved, 0);
        vault_->items[FakeVault::key({nextcloudAccount.id,
            nextcloudAccount.credentialGeneration})].authorities = {"https://foreign.example/"};
        QSignalSpy filesConnected(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->ConnectFiles(requestId(), nextcloudAccount.id, "nextcloud", {}, {}, {}));
        QTRY_COMPARE(filesConnected.size(), 1);
        QCOMPARE(filesConnected[0][2].toString(), QString("invalid-credentials"));
        QVERIFY(!webdav_->busy());
    }
    void mailVaultGateAndCancellationCannotPublishPartialAccount() {
        vault_->state = VaultStatus::Locked;
        QSignalSpy locked(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->BeginMailPassword(requestId(), {}, "fastmail",
            "imap.fastmail.com", 993, "implicit-tls", "alice@example.test", "locked-password",
            "smtp.fastmail.com", 465, "implicit-tls", "alice@example.test", "locked-password"));
        QTRY_COMPARE(locked.size(), 1);
        QCOMPARE(locked[0][2].toString(), QString("vault-locked"));
        QCOMPARE(mailBackend_->count(), 0);
        QVERIFY(accounts().isEmpty());

        vault_->state = VaultStatus::Ready;
        mailBackend_->entered = false;
        mailBackend_->hold = true;
        const auto id = requestId();
        QSignalSpy cancelled(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->BeginMailPassword(id, {}, "fastmail",
            "imap.fastmail.com", 993, "implicit-tls", "alice@example.test", "cancel-password",
            "smtp.fastmail.com", 465, "implicit-tls", "alice@example.test", "cancel-password"));
        QTRY_VERIFY(mailBackend_->entered.load());
        QVERIFY(service_->Cancel(id));
        mailBackend_->hold = false;
        QTRY_COMPARE(cancelled.size(), 1);
        QCOMPARE(cancelled[0][2].toString(), QString("cancelled"));
        QVERIFY(accounts().isEmpty());
        QCOMPARE(vault_->size(), 0);
    }
    void durabilityUnknownFailsClosedEveryTypedCalendarAxis() {
        addCalendar();
        service_.reset();
        auto saved = AccountStore(path_).load().snapshot;
        auto *binding = findCalendarBinding(saved, saved.accounts[0].id);
        QVERIFY(binding);
        binding->enabled = true;
        QCOMPARE(AccountStore(path_).save(saved), StoreStatus::Ready);
        createService();

        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->CheckCalendars(requestId(), saved.accounts[0].id));
        QTRY_VERIFY(caldav_->busy());
        caldav_->cancel();
        failNextDirectorySync = true;
        emit caldav_->discovered(calendarDiscovery());
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed[0][2].toString(), QString("storage-error"));

        const auto snapshot = QJsonDocument::fromJson(service_->GetSnapshot().toUtf8()).object();
        QCOMPARE(snapshot.value("storeState").toString(), QString("unavailable"));
        QVERIFY(!snapshot.value("calendarSharingAvailable").toBool());
        const auto row = snapshot.value("accounts").toArray().first().toObject();
        QCOMPARE(row.value("status").toString(), QString("storage-error"));
        const auto calendar = row.value("services").toObject().value("calendar").toObject();
        QCOMPARE(calendar.value("readiness").toString(), QString("dependency-unavailable"));
        QCOMPARE(calendar.value("authorization").toString(), QString("unknown"));
        QCOMPARE(calendar.value("validation").toString(), QString("failed"));
        QCOMPARE(calendar.value("connectionErrorCode").toString(), QString("storage-error"));
        QVERIFY(calendar.value("consumerEnabled").toBool());
        QCOMPARE(calendar.value("consumerState").toString(), QString("unavailable"));
        QCOMPARE(calendar.value("syncHealth").toString(), QString("blocked"));
        QCOMPARE(calendar.value("consumerErrorCode").toString(), QString("storage-error"));
    }
    void startupTokenRotationSaveFailureKeepsReadableAccountsAndBridgeDenied() {
        add();
        auto initial = AccountStore(path_).load().snapshot;
        attachCalendars(resolved(initial, 0));
        service_.reset();

        auto seeded = AccountStore(path_).load().snapshot;
        const auto account = resolved(seeded, 0);
        auto &binding = calendarBinding(seeded, 0);
        const auto sourceUid = requestId();
        const auto persistedToken = QStringLiteral("active:") + requestId();
        const auto calendarCredential = vault_->items.value(FakeVault::key(
            {account.id, account.calendar->credentialGeneration}));
        binding.enabled = true;
        binding.sources.append({sourceUid, account.id, account.providerId, account.displayName,
            account.calendar->calendars[0].displayName, account.calendar->calendars[0].url,
            calendarCredential.loginName, account.calendar->principalUrl,
            account.calendar->credentialGeneration, persistedToken, false, false});
        QCOMPARE(AccountStore(path_).save(seeded), StoreStatus::Ready);

        const auto parentPath = QFileInfo(path_).absolutePath();
        const auto permissions = QFile::permissions(parentPath);
        QVERIFY(QFile::setPermissions(parentPath, QFileDevice::ReadOwner | QFileDevice::ExeOwner));
        createService();
        QVERIFY(QFile::setPermissions(parentPath, permissions));

        auto publicState = QJsonDocument::fromJson(service_->GetSnapshot().toUtf8()).object();
        QCOMPARE(publicState.value("storeState").toString(), QString("ready"));
        QVERIFY(!publicState.value("calendarSharingAvailable").toBool());
        QCOMPARE(publicState.value("accounts").toArray().size(), 1);
        const auto row = publicState.value("accounts").toArray().first().toObject();
        QCOMPARE(row.value("status").toString(), QString("saved"));
        const auto sharing = row.value("calendarSharing").toObject();
        QVERIFY(sharing.value("enabled").toBool());
        QCOMPARE(sharing.value("status").toString(), QString("unavailable"));
        QCOMPARE(sharing.value("errorCode").toString(), QString("storage-error"));
        const auto calendar = row.value("services").toObject().value("calendar").toObject();
        QCOMPARE(calendar.value("readiness").toString(), QString("ready"));
        QCOMPARE(calendar.value("consumerState").toString(), QString("unavailable"));
        QCOMPARE(calendar.value("syncHealth").toString(), QString("blocked"));
        QCOMPARE(calendar.value("consumerErrorCode").toString(), QString("storage-error"));
        auto persisted = AccountStore(path_).load().snapshot;
        QCOMPARE(calendarBinding(persisted, 0).sources[0].syncState, persistedToken);
        const auto sources = publicState.value("calendarSources").toArray();
        QCOMPARE(sources.size(), 1);
        QCOMPARE(sources[0].toObject().value("status").toString(), QString("backend-unavailable"));
        QCOMPARE(sources[0].toObject().value("errorCode").toString(), QString("storage-error"));

        const auto calls = vault_->calls.load();
        QVERIFY(!service_->SetCalendarSharing(requestId(), account.id, false));
        QVERIFY(!service_->RequestCalendarAuthentication(sourceUid));
        QCOMPARE(vault_->calls.load(), calls);

        // A later unrelated successful metadata save must not silently seed the
        // bridge with the cross-restart token whose rotation failed above.
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->CheckAccount(requestId(), account.id));
        QTRY_VERIFY(provider_->busy());
        provider_->cancel();
        emit provider_->checked(account.identity, "Still readable");
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed[0][2].toString(), QString());
        publicState = QJsonDocument::fromJson(service_->GetSnapshot().toUtf8()).object();
        QVERIFY(!publicState.value("calendarSharingAvailable").toBool());
        QVERIFY(!service_->RequestCalendarAuthentication(sourceUid));
        persisted = AccountStore(path_).load().snapshot;
        QCOMPARE(calendarBinding(persisted, 0).sources[0].syncState, persistedToken);
    }
    void calendarAccountsRetainCheckedMetadataAndRestartWithoutDiscovery_data() {
        QTest::addColumn<QString>("preset");
        for (const auto &preset : {"icloud", "yahoo", "fastmail", "caldav"})
            QTest::newRow(preset) << QString::fromLatin1(preset);
    }
    void calendarAccountsRetainCheckedMetadataAndRestartWithoutDiscovery() {
        QFETCH(QString, preset);
        addCalendar(preset);
        auto saved = AccountStore(path_).load().snapshot;
        QCOMPARE(saved.accounts.size(), 1);
        const auto account = resolved(saved, 0);
        QVERIFY(account.calendar.has_value());
        QCOMPARE(account.providerId, preset);
        QCOMPARE(account.identity, calendarDiscovery(preset).principalUrl);
        QCOMPARE(account.credentialGeneration, account.calendar->credentialGeneration);
        QVERIFY(account.clientId.isEmpty());
        QVERIFY(account.grantedScopes.isEmpty());
        QVERIFY(!account.emailVerified);
        QVERIFY(!account.renewalPending);
        QCOMPARE(vault_->size(), 1);
        const auto secret = vault_->items.value(FakeVault::key({account.id, account.credentialGeneration}));
        QCOMPARE(secret.providerId, QString("caldav"));
        QCOMPARE(secret.issuer, account.server);
        QCOMPARE(secret.password, QByteArray("sentinel-calendar-app-password"));
        QVERIFY(secret.refreshToken.isEmpty());
        QVERIFY(accounts()[0].toObject()["calendarOnly"].toBool());
        QCOMPARE(accounts()[0].toObject()["calendarStatus"].toString(), QString("connected"));
        QVERIFY(!service_->GetSnapshot().contains("sentinel-calendar-app-password"));
        QVERIFY(!service_->GetSnapshot().contains(account.credentialGeneration));
        QFile file(path_); QVERIFY(file.open(QIODevice::ReadOnly));
        QVERIFY(!file.readAll().contains("sentinel-calendar-app-password"));

        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->CheckAccount(requestId(), account.id));
        QTRY_VERIFY(caldav_->busy());
        QCOMPARE(network_->requests.last().rawHeader("Authorization"),
            QByteArray("Basic ") + QByteArray("calendar-login@example.test:sentinel-calendar-app-password").toBase64());
        QVERIFY(!fastmail_->busy());
        caldav_->cancel();
        auto discovered = calendarDiscovery(preset);
        discovered.calendars[0].displayName = "Renamed calendar";
        emit caldav_->discovered(discovered);
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed[0][2].toString(), QString());
        saved = AccountStore(path_).load().snapshot;
        QCOMPARE(resolved(saved, 0).credentialGeneration, account.credentialGeneration);
        QCOMPARE(resolved(saved, 0).calendar->calendars, discovered.calendars);
        QCOMPARE(vault_->size(), 1);
        const auto calls = vault_->calls.load();
        const auto requests = network_->requests.size();
        service_.reset(); createService();
        QCOMPARE(AccountStore(path_).load().snapshot, saved);
        QCOMPARE(vault_->calls.load(), calls);
        QCOMPARE(network_->requests.size(), requests);
        QCOMPARE(accounts()[0].toObject()["status"].toString(), QString("saved"));
        QCOMPARE(accounts()[0].toObject()["calendarStatus"].toString(), QString("saved"));
    }
    void fastmailCalendarConnectionDoesNotRequireOAuthRegistration() {
        service_.reset();
        fastmail_ = std::make_unique<FastmailProvider>(network_.get(), FastmailProvider::Options{});
        createService();
        QVERIFY(!QJsonDocument::fromJson(service_->GetSnapshot().toUtf8()).object()["fastmailAvailable"].toBool());
        addCalendar("fastmail");
        QCOMPARE(accounts().size(), 1);
        QVERIFY(!fastmail_->busy());
        QVERIFY(!service_->BeginFastmail(requestId(), accounts()[0].toObject()["id"].toString()));
        const auto id = accounts().first().toObject()["id"].toString();
        const auto email = [&] {
            return accounts().first().toObject()["services"].toObject()["email"].toObject();
        };
        QCOMPARE(email()["readiness"].toString(), QString("ready"));
        addFastmailMail(id);
        createService();
        QCOMPARE(email()["readiness"].toString(), QString("ready"));
        QCOMPARE(email()["authorization"].toString(), QString("authorized"));
        addFastmailMail(id);
        QCOMPARE(email()["validation"].toString(), QString("valid"));
        QVERIFY(!fastmail_->busy());
    }
    void calendarVaultGatePrecedesAnyNetwork_data() {
        QTest::addColumn<VaultStatus>("state");
        QTest::addColumn<QString>("error");
        QTest::newRow("locked") << VaultStatus::Locked << QString("vault-locked");
        QTest::newRow("unavailable") << VaultStatus::Unavailable << QString("vault-unavailable");
        QTest::newRow("cancelled") << VaultStatus::Cancelled << QString("cancelled");
    }
    void calendarVaultGatePrecedesAnyNetwork() {
        QFETCH(VaultStatus, state);
        QFETCH(QString, error);
        vault_->state = state;
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->BeginCalDav(requestId(), "icloud", {}, "user@example.test", "app-password", {}));
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed[0][2].toString(), error);
        QVERIFY(!caldav_->busy());
        QVERIFY(network_->requests.isEmpty());
        QVERIFY(accounts().isEmpty());
        QVERIFY(!QFile::exists(path_));
    }
    void invalidCalendarInputHasNoSideEffects() {
        for (const auto &preset : {"google", "microsoft", "nextcloud", "unknown"})
            QVERIFY(!service_->BeginCalDav(requestId(), QString::fromLatin1(preset),
                "https://calendar.example", "login", "password", {}));
        QVERIFY(!service_->BeginCalDav(requestId(), "caldav", "http://calendar.example", "login", "password", {}));
        QVERIFY(!service_->BeginCalDav(requestId(), "icloud", "https://calendar.example", "login", "password", {}));
        QVERIFY(!service_->BeginCalDav(requestId(), "icloud", {}, "login:password", "password", {}));
        QVERIFY(!service_->BeginCalDav(requestId(), "icloud", {}, "login", {}, {}));
        QVERIFY(!service_->BeginCalDav(requestId(), "icloud", {}, "login", "password", requestId()));
        QCOMPARE(vault_->calls.load(), 0);
        QVERIFY(network_->requests.isEmpty());
        QVERIFY(!QFile::exists(path_));
    }
    void calendarCancellationCannotPublishLateDiscovery_data() {
        QTest::addColumn<QString>("phase");
        QTest::newRow("before-vault") << QString("before-vault");
        QTest::newRow("network") << QString("network");
        QTest::newRow("vault-write") << QString("vault-write");
    }
    void calendarCancellationCannotPublishLateDiscovery() {
        QFETCH(QString, phase);
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        const auto id = requestId();
        const auto discovery = calendarDiscovery();
        QVERIFY(service_->BeginCalDav(id, "caldav", discovery.server, "login", "password", {}));
        if (phase != "before-vault") QTRY_VERIFY(caldav_->busy());
        if (phase == "vault-write") {
            caldav_->cancel();
            vault_->writing = false; vault_->holdWrite = true;
            emit caldav_->discovered(discovery);
            QTRY_VERIFY(vault_->writing.load());
            QVERIFY(accounts().isEmpty());
        }
        QVERIFY(service_->Cancel(id));
        vault_->holdWrite = false;
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed[0][2].toString(), QString("cancelled"));
        QVERIFY(!caldav_->busy());
        emit caldav_->discovered(discovery);
        QVERIFY(accounts().isEmpty());
        QCOMPARE(vault_->size(), 0);
        QVERIFY(AccountStore(path_).load().snapshot.accounts.isEmpty());
        if (phase == "before-vault") {
            QCOMPARE(vault_->calls.load(), 0);
            QVERIFY(network_->requests.isEmpty());
        }
    }
    void calendarReconnectAndDuplicateUsePrincipalNotLoginLabel() {
        addCalendar();
        const auto saved = AccountStore(path_).load().snapshot;
        const auto account = resolved(saved, 0);
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        for (const bool reconnect : {false, true}) {
            QVERIFY(service_->BeginCalDav(requestId(), "caldav", account.server, "different-label", "new-password",
                reconnect ? account.id : QString()));
            QTRY_VERIFY(caldav_->busy()); caldav_->cancel();
            emit caldav_->discovered(calendarDiscovery("caldav", reconnect ? "bob" : "alice"));
            QTRY_COMPARE(completed.size(), reconnect ? 2 : 1);
            QCOMPARE(completed.last()[2].toString(), reconnect ? QString("identity-mismatch") : QString("duplicate-account"));
            QCOMPARE(AccountStore(path_).load().snapshot, saved);
            QCOMPARE(vault_->size(), 1);
        }
        addCalendar("caldav", "alice", account.id);
        const auto reconnectSnapshot = AccountStore(path_).load().snapshot;
        const auto reconnected = resolved(reconnectSnapshot, 0);
        QCOMPARE(reconnected.id, account.id);
        QCOMPARE(reconnected.identity, account.identity);
        QVERIFY(reconnected.credentialGeneration != account.credentialGeneration);
        QCOMPARE(reconnected.credentialGeneration, reconnected.calendar->credentialGeneration);
        QCOMPARE(vault_->size(), 1);
        QVERIFY(!vault_->items.contains(FakeVault::key({account.id, account.credentialGeneration})));
        addCalendar("caldav", "bob");
        QCOMPARE(accounts().size(), 2);
    }
    void attachedCalendarGrantSurvivesPrimaryRenewalAndScopedRemoval_data() {
        QTest::addColumn<bool>("fastmail");
        QTest::newRow("nextcloud-browser-grant") << false;
        QTest::newRow("fastmail-independent-app-password") << true;
    }
    void attachedCalendarGrantSurvivesPrimaryRenewalAndScopedRemoval() {
        QFETCH(bool, fastmail);
        if (fastmail) addFastmail(); else add();
        const auto primarySnapshot = AccountStore(path_).load().snapshot;
        const auto primary = resolved(primarySnapshot, 0);
        attachCalendars(primary);
        const auto attachedSnapshot = AccountStore(path_).load().snapshot;
        const auto attached = resolved(attachedSnapshot, 0);
        auto withoutCalendar = attached; withoutCalendar.calendar.reset();
        QCOMPARE(withoutCalendar, primary);
        QVERIFY(attached.calendar.has_value());
        QVERIFY(attached.calendar->credentialGeneration != attached.credentialGeneration);
        QCOMPARE(vault_->size(), 2);
        const auto calendarReference = CredentialReference{attached.id, attached.calendar->credentialGeneration};
        const auto retained = vault_->items.value(FakeVault::key(calendarReference));
        QCOMPARE(retained.providerId, QString("caldav"));
        QCOMPARE(retained.issuer, attached.calendar->server);
        QCOMPARE(retained.password, fastmail ? QByteArray("sentinel-calendar-app-password") : QByteArray("sentinel-account-secret"));
        QVERIFY(retained.refreshToken.isEmpty());
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        if (fastmail) {
            QVERIFY(service_->CheckAccount(requestId(), attached.id));
            QTRY_VERIFY(fastmail_->busy()); fastmail_->cancel();
            auto credential = fastmailCredential(); credential.refreshToken = "rotated-primary-refresh";
            emit fastmail_->authenticated(attached.identity, "changed-identity-label", false, {"urn:ietf:params:jmap:core"}, credential);
        } else {
            QVERIFY(service_->BeginNextcloud(requestId(), attached.server, attached.id));
            QTRY_VERIFY(provider_->busy()); provider_->cancel();
            emit provider_->authenticated(attached.server, "new-primary-login", "new-primary-secret", attached.identity, "Changed name");
        }
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed[0][2].toString(), QString());
        const auto renewedSnapshot = AccountStore(path_).load().snapshot;
        const auto renewed = resolved(renewedSnapshot, 0);
        QCOMPARE(renewed.calendar, attached.calendar);
        QVERIFY(renewed.credentialGeneration != attached.credentialGeneration);
        QVERIFY(!renewed.renewalPending);
        QCOMPARE(vault_->size(), 2);
        QCOMPARE(vault_->items.value(FakeVault::key(calendarReference)), retained);
        QVERIFY(!vault_->items.contains(FakeVault::key({attached.id, attached.credentialGeneration})));

        QVERIFY(service_->CheckCalendars(requestId(), attached.id));
        QTRY_VERIFY(caldav_->busy());
        const auto auth = retained.loginName.toUtf8() + ':' + retained.password;
        QCOMPARE(network_->requests.last().rawHeader("Authorization"), QByteArray("Basic ") + auth.toBase64());
        QVERIFY(!fastmail_->busy()); QVERIFY(!provider_->busy());
        caldav_->cancel(); emit caldav_->discovered(calendarDiscovery(attached.providerId));
        QTRY_COMPARE(completed.size(), 2);
        QCOMPARE(completed[1][2].toString(), QString());
        const auto checkedSnapshot = AccountStore(path_).load().snapshot;
        QCOMPARE(resolved(checkedSnapshot, 0).credentialGeneration, renewed.credentialGeneration);
        addCalendar("icloud");
        const auto withUnrelated = AccountStore(path_).load().snapshot;
        const auto unrelatedRecord = withUnrelated.accounts[1];
        const auto unrelated = resolved(withUnrelated, 1);
        completed.clear();
        QVERIFY(service_->RemoveAccount(requestId(), attached.id));
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed[0][2].toString(), QString());
        QCOMPARE(AccountStore(path_).load().snapshot.accounts, QList<AccountRecord>{unrelatedRecord});
        QCOMPARE(vault_->size(), 1);
        QVERIFY(!vault_->items.contains(FakeVault::key(calendarReference)));
        QVERIFY(vault_->items.contains(FakeVault::key({unrelated.id, unrelated.credentialGeneration})));
    }
    void attachedCalendarGrantReplacementCleansOnlyOldCalendarCredential() {
        addFastmail();
        const auto primarySnapshot = AccountStore(path_).load().snapshot;
        const auto primary = resolved(primarySnapshot, 0);
        attachCalendars(primary);
        const auto previousSnapshot = AccountStore(path_).load().snapshot;
        const auto previous = resolved(previousSnapshot, 0);
        const auto primarySecret = vault_->items.value(FakeVault::key({primary.id, primary.credentialGeneration}));
        vault_->removeState = VaultStatus::Locked;
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->ConnectCalendars(requestId(), primary.id, "replacement-login", "replacement-calendar-secret"));
        QTRY_VERIFY(caldav_->busy()); caldav_->cancel();
        emit caldav_->discovered(calendarDiscovery("fastmail"));
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed[0][2].toString(), QString("cleanup-required"));
        const auto saved = AccountStore(path_).load().snapshot;
        const auto savedAccount = resolved(saved, 0);
        QCOMPARE(savedAccount.credentialGeneration, primary.credentialGeneration);
        QVERIFY(savedAccount.calendar->credentialGeneration != previous.calendar->credentialGeneration);
        QCOMPARE(saved.cleanupRecords, QList<CleanupRecord>({{QStringLiteral("vault-credential"),
            {primary.id, previous.calendar->credentialGeneration}}}));
        QCOMPARE(vault_->size(), 3);
        QCOMPARE(vault_->items.value(FakeVault::key({primary.id, primary.credentialGeneration})), primarySecret);
        service_.reset(); createService();
        vault_->removeState = VaultStatus::Ready;
        QSignalSpy checked(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->CheckCalendars(requestId(), primary.id));
        QTRY_VERIFY(caldav_->busy());
        QCOMPARE(vault_->size(), 2);
        QVERIFY(AccountStore(path_).load().snapshot.cleanupRecords.isEmpty());
        caldav_->cancel(); emit caldav_->discovered(calendarDiscovery("fastmail"));
        QTRY_COMPARE(checked.size(), 1);
        QCOMPARE(checked[0][2].toString(), QString());
        QCOMPARE(vault_->items.value(FakeVault::key({primary.id, primary.credentialGeneration})), primarySecret);
    }
    void changedCalendarLoginParksOldCacheAndCreatesFreshAuthorizedSource() {
        addFastmail();
        auto initial = AccountStore(path_).load().snapshot;
        attachCalendars(resolved(initial, 0));
        service_.reset();

        auto seeded = AccountStore(path_).load().snapshot;
        const auto account = resolved(seeded, 0);
        auto *connection = findCalendarConnection(seeded, account.id);
        auto *binding = findCalendarBinding(seeded, account.id);
        QVERIFY(connection); QVERIFY(binding);
        const auto liveBindingId = binding->id;
        const auto connectionId = connection->id;
        const auto calendarGrantId = connection->grantIds.constFirst();
        const auto oldSourceUid = requestId();
        const auto oldGeneration = account.calendar->credentialGeneration;
        const auto oldLogin = vault_->items.value(FakeVault::key({account.id, oldGeneration})).loginName;
        binding->enabled = true;
        binding->sources.append({oldSourceUid, account.id, account.providerId, account.displayName,
            account.calendar->calendars[0].displayName, account.calendar->calendars[0].url, oldLogin,
            account.calendar->principalUrl, oldGeneration, "active:" + requestId(), false, true});
        QCOMPARE(AccountStore(path_).save(seeded), StoreStatus::Ready);
        createService();

        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->ConnectCalendars(requestId(), account.id, "replacement-login", "replacement-calendar-secret"));
        QTRY_VERIFY(caldav_->busy());
        caldav_->cancel();
        emit caldav_->discovered(calendarDiscovery("fastmail"));
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed[0][2].toString(), QString());

        const auto replaced = AccountStore(path_).load().snapshot;
        QVERIFY(validAccountSnapshot(replaced));
        const auto replacedAccount = resolveAccount(replaced, account.id);
        QVERIFY(replacedAccount); QVERIFY(replacedAccount->calendar);
        const auto *replacedConnection = findCalendarConnection(replaced, account.id);
        const auto *replacedBinding = findCalendarBinding(replaced, account.id);
        QVERIFY(replacedConnection); QVERIFY(replacedBinding); QVERIFY(replacedBinding->enabled);
        QCOMPARE(replacedBinding->id, liveBindingId);
        QCOMPARE(replacedBinding->serviceConnectionId, connectionId);
        QCOMPARE(replacedConnection->id, connectionId);
        QCOMPARE(replacedConnection->grantIds, QStringList{calendarGrantId});
        QCOMPARE(replacedBinding->sources.size(), 1);
        const auto fresh = replacedBinding->sources.constFirst();
        QVERIFY(fresh.sourceUid != oldSourceUid);
        QCOMPARE(fresh.accountId, account.id);
        QCOMPARE(fresh.loginName, QString("replacement-login"));
        QCOMPARE(fresh.url, account.calendar->calendars[0].url);
        QCOMPARE(fresh.credentialGeneration, replacedAccount->calendar->credentialGeneration);
        QVERIFY(fresh.syncState.startsWith("active:"));
        QVERIFY(!fresh.retained);
        QVERIFY(calendarBindingAuthorized(replaced, fresh));

        const ConsumerBinding *orphan = nullptr;
        for (const auto &candidate : replaced.consumerBindings)
            for (const auto &source : candidate.sources)
                if (source.sourceUid == oldSourceUid) orphan = &candidate;
        QVERIFY(orphan);
        QVERIFY(orphan->id != liveBindingId);
        QVERIFY(orphan->accountId != account.id);
        QVERIFY(orphan->serviceConnectionId.isEmpty());
        QVERIFY(!orphan->enabled);
        QCOMPARE(orphan->sources.size(), 1);
        const auto parked = orphan->sources.constFirst();
        QCOMPARE(parked.sourceUid, oldSourceUid);
        QCOMPARE(parked.accountId, orphan->accountId);
        QCOMPARE(parked.providerId, account.providerId);
        QCOMPARE(parked.loginName, oldLogin);
        QCOMPARE(parked.url, account.calendar->calendars[0].url);
        QCOMPARE(parked.principalUrl, account.calendar->principalUrl);
        QCOMPARE(parked.credentialGeneration, oldGeneration);
        QVERIFY(parked.retained);
        QVERIFY(parked.syncState.startsWith("paused:"));
        QVERIFY(!calendarBindingAuthorized(replaced, parked));
        QVERIFY(!service_->RequestCalendarAuthentication(oldSourceUid));
        QVERIFY(service_->RequestCalendarAuthentication(fresh.sourceUid));
        QVERIFY(!service_->GetSnapshot().contains("replacement-calendar-secret"));
        QFile registry(path_); QVERIFY(registry.open(QIODevice::ReadOnly));
        QVERIFY(!registry.readAll().contains("replacement-calendar-secret"));

        const auto orphanBindingId = orphan->id;
        const auto orphanAccountId = orphan->accountId;
        const auto freshSourceUid = fresh.sourceUid;
        service_.reset();
        createService();
        const auto restarted = AccountStore(path_).load().snapshot;
        const auto *restartedConnection = findCalendarConnection(restarted, account.id);
        const auto *restartedBinding = findCalendarBinding(restarted, account.id);
        const auto *restartedOrphan = findConsumerBinding(restarted, orphanBindingId);
        QVERIFY(restartedConnection); QVERIFY(restartedBinding); QVERIFY(restartedOrphan);
        QCOMPARE(restartedConnection->id, connectionId);
        QCOMPARE(restartedConnection->grantIds, QStringList{calendarGrantId});
        QCOMPARE(restartedBinding->id, liveBindingId);
        QCOMPARE(restartedBinding->sources.size(), 1);
        QCOMPARE(restartedBinding->sources[0].sourceUid, freshSourceUid);
        QVERIFY(calendarBindingAuthorized(restarted, restartedBinding->sources[0]));
        QCOMPARE(restartedOrphan->accountId, orphanAccountId);
        QCOMPARE(restartedOrphan->sources.size(), 1);
        QCOMPARE(restartedOrphan->sources[0].sourceUid, oldSourceUid);
        QCOMPARE(restartedOrphan->sources[0].credentialGeneration, oldGeneration);
        QVERIFY(restartedOrphan->sources[0].retained);
        QVERIFY(!calendarBindingAuthorized(restarted, restartedOrphan->sources[0]));
    }
    void enablingSharingWaitsForFreshSourceAfterLoginChange() {
        addCalendar();
        service_.reset();
        auto seeded = AccountStore(path_).load().snapshot;
        const auto account = resolved(seeded, 0);
        auto &binding = calendarBinding(seeded, 0);
        const auto oldSourceUid = requestId();
        binding.sources.append({oldSourceUid, account.id, account.providerId, account.displayName,
            account.calendar->calendars[0].displayName, account.calendar->calendars[0].url,
            QStringLiteral("superseded-login"), account.calendar->principalUrl,
            account.calendar->credentialGeneration, "paused:" + requestId(), true, false});
        QCOMPARE(AccountStore(path_).save(seeded), StoreStatus::Ready);
        createService();
        auto *bridge = service_->findChild<CalendarBridge *>();
        QVERIFY(bridge);

        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        bool handled = false;
        bool oldReceiptCompleted = false;
        QMetaObject::Connection observation;
        observation = connect(service_.get(), &AccountsService::SnapshotChanged, service_.get(),
            [&, bridge](const QString &) {
                if (handled) return;
                const auto current = AccountStore(path_).load().snapshot;
                const auto *live = findCalendarBinding(current, account.id);
                if (!live || !live->enabled || live->sources.size() != 1
                    || live->sources[0].sourceUid == oldSourceUid) return;
                const auto fresh = live->sources[0];
                const CalendarSourceBinding *parked = nullptr;
                for (const auto &candidate : current.consumerBindings)
                    for (const auto &source : candidate.sources)
                        if (source.sourceUid == oldSourceUid) parked = &source;
                if (!parked) return;
                handled = true;
                bridge->deny();
                QVERIFY(!calendarBindingAuthorized(current, *parked));
                QVERIFY(calendarBindingAuthorized(current, fresh));

                emit bridge->sourceChanged(parked->sourceUid, parked->syncState,
                                           QStringLiteral("paused"), {}, parked->published);
                oldReceiptCompleted = !completed.isEmpty();
                emit bridge->sourceChanged(fresh.sourceUid, fresh.syncState,
                                           QStringLiteral("active"), {}, true);
            });

        QVERIFY(service_->SetCalendarSharing(requestId(), account.id, true));
        QTRY_VERIFY(handled);
        QTRY_COMPARE(completed.size(), 1);
        QObject::disconnect(observation);
        QVERIFY(!oldReceiptCompleted);
        QCOMPARE(completed[0][2].toString(), QString());

        const auto saved = AccountStore(path_).load().snapshot;
        const auto *live = findCalendarBinding(saved, account.id);
        QVERIFY(live); QVERIFY(live->enabled); QCOMPARE(live->sources.size(), 1);
        QVERIFY(calendarBindingAuthorized(saved, live->sources[0]));
        const CalendarSourceBinding *parked = nullptr;
        for (const auto &candidate : saved.consumerBindings)
            for (const auto &source : candidate.sources)
                if (source.sourceUid == oldSourceUid) parked = &source;
        QVERIFY(parked); QVERIFY(parked->retained);
        QVERIFY(!calendarBindingAuthorized(saved, *parked));
    }
    void enablingCalendarSharingPublishesDiscoveredCalendar() {
        addCalendar();
        const auto account = resolved(AccountStore(path_).load().snapshot, 0);
        QCOMPARE(account.calendar->calendars.size(), 1);
        QVERIFY(account.calendarSources.isEmpty());
        auto *bridge = service_->findChild<CalendarBridge *>();
        QVERIFY(bridge);
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        bool acknowledged = false;
        QObject observer;
        connect(service_.get(), &AccountsService::SnapshotChanged, &observer, [&](const QString &) {
            if (acknowledged) return;
            const auto current = AccountStore(path_).load().snapshot;
            const auto *live = findCalendarBinding(current, account.id);
            if (!live || !live->enabled) return;
            acknowledged = true;
            bridge->deny();
            for (const auto &source : live->sources)
                emit bridge->sourceChanged(source.sourceUid, source.syncState, QStringLiteral("active"), {}, true);
        });
        QVERIFY(service_->SetCalendarSharing(requestId(), account.id, true));
        QTRY_VERIFY(acknowledged);
        QTRY_COMPARE(completed.size(), 1);
        QVERIFY(completed.first()[2].toString().isEmpty());
        const auto saved = AccountStore(path_).load().snapshot;
        const auto *live = findCalendarBinding(saved, account.id);
        QVERIFY(live && live->enabled);
        QCOMPARE(live->sources.size(), 1);
        QVERIFY(live->sources.first().published);
        QVERIFY(calendarBindingAuthorized(saved, live->sources.first()));
    }
    void calendarDiscoveryDoesNotExtendSharing() {
        addCalendar();
        service_.reset();
        auto seeded = AccountStore(path_).load().snapshot;
        const auto account = resolved(seeded, 0);
        const auto generation = account.calendar->credentialGeneration;
        const auto login = vault_->items.value(FakeVault::key({account.id, generation})).loginName;
        const auto uid = requestId();
        auto &binding = calendarBinding(seeded, 0);
        binding.enabled = true;
        binding.sources.append({uid, account.id, account.providerId, account.displayName,
            account.calendar->calendars[0].displayName, account.calendar->calendars[0].url, login,
            account.calendar->principalUrl, generation, "active:" + requestId(), false, true});
        QCOMPARE(AccountStore(path_).save(seeded), StoreStatus::Ready);
        createService();

        auto listing = calendarDiscovery();
        listing.calendars.append({listing.calendarHomeUrl + "other/", "Other"});
        for (const bool reconnect : {false, true}) {
            QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
            if (reconnect) {
                QVERIFY(service_->BeginCalDav(requestId(), "caldav", listing.server, login, "replacement", account.id));
            } else {
                QVERIFY(service_->CheckCalendars(requestId(), account.id));
            }
            QTRY_VERIFY(caldav_->busy());
            caldav_->cancel();
            emit caldav_->discovered(listing);
            QTRY_COMPARE(completed.size(), 1);
            QCOMPARE(completed[0][2].toString(), QString());
            const auto checked = AccountStore(path_).load().snapshot;
            const auto current = resolved(checked, 0);
            QVERIFY(current.calendarSharing);
            QVERIFY(current.calendar);
            QCOMPARE(current.calendar->calendars.size(), 2);
            QCOMPARE(current.calendarSources.size(), 1);
            QCOMPARE(current.calendarSources[0].sourceUid, uid);
            QVERIFY(calendarBindingAuthorized(checked, current.calendarSources[0]));
        }
    }
    void primaryRenewalPreservesExplicitCalendarSharing() {
        add();
        auto initial = AccountStore(path_).load().snapshot;
        attachCalendars(resolved(initial, 0));
        service_.reset();
        auto saved = AccountStore(path_).load().snapshot;
        calendarBinding(saved, 0).enabled = true;
        QCOMPARE(AccountStore(path_).save(saved), StoreStatus::Ready);
        createService();
        const auto account = resolved(saved, 0);
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->BeginNextcloud(requestId(), account.server, account.id));
        QTRY_VERIFY(provider_->busy()); provider_->cancel();
        emit provider_->authenticated(account.server, "new-login", "new-secret", account.identity, "New name");
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed[0][2].toString(), QString());
        const auto renewed = AccountStore(path_).load().snapshot;
        const auto renewedAccount = resolved(renewed, 0);
        QVERIFY(renewedAccount.calendarSharing);
        QCOMPARE(renewedAccount.calendar, account.calendar);
        QVERIFY(renewedAccount.calendarSources.isEmpty());
        QVERIFY(service_->CheckAccount(requestId(), account.id));
        QTRY_VERIFY(provider_->busy()); provider_->cancel();
        emit provider_->checked(account.identity, "Checked name");
        QTRY_COMPARE(completed.size(), 2);
        const auto checked = AccountStore(path_).load().snapshot;
        QVERIFY(resolved(checked, 0).calendarSharing);
        QVERIFY(resolved(checked, 0).calendarSources.isEmpty());
    }
    void emptyDiscoveryCannotClaimQualifiedSharing() {
        addCalendar();
        service_.reset();
        auto saved = AccountStore(path_).load().snapshot;
        QVERIFY(calendarConnection(saved, 0).calendar);
        calendarConnection(saved, 0).calendar->calendars.clear();
        QCOMPARE(AccountStore(path_).save(saved), StoreStatus::Ready);
        createService();
        const int calls = vault_->calls;
        QVERIFY(!service_->SetCalendarSharing(requestId(), saved.accounts[0].id, true));
        QCOMPARE(vault_->calls.load(), calls);
        QCOMPARE(accounts()[0].toObject()["calendarSharing"].toObject()["status"].toString(), QString("off"));
        const auto after = AccountStore(path_).load().snapshot;
        QVERIFY(!resolved(after, 0).calendarSharing);
    }
    void attachingDuplicatePrincipalCannotMergeIndependentFastmailIdentities() {
        addFastmail("u-alice"); addFastmail("u-bob");
        auto saved = AccountStore(path_).load().snapshot;
        attachCalendars(resolved(saved, 0));
        saved = AccountStore(path_).load().snapshot;
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->ConnectCalendars(requestId(), saved.accounts[1].id,
            "unrelated-calendar-login", "app-password"));
        QTRY_VERIFY(caldav_->busy()); caldav_->cancel();
        emit caldav_->discovered(calendarDiscovery("fastmail"));
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed[0][2].toString(), QString("duplicate-account"));
        QCOMPARE(AccountStore(path_).load().snapshot, saved);
        QCOMPARE(vault_->size(), 3);
        QVERIFY(!resolved(saved, 1).calendar);
    }
    void cancelledCalendarAttachPreservesPrimaryAndExistingGrant() {
        addFastmail();
        auto initial = AccountStore(path_).load().snapshot;
        attachCalendars(resolved(initial, 0));
        const auto saved = AccountStore(path_).load().snapshot;
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        const auto id = requestId();
        QVERIFY(service_->ConnectCalendars(id, saved.accounts[0].id, "replacement-login", "replacement-secret"));
        QTRY_VERIFY(caldav_->busy()); caldav_->cancel();
        vault_->writing = false; vault_->holdWrite = true;
        emit caldav_->discovered(calendarDiscovery("fastmail"));
        QTRY_VERIFY(vault_->writing.load());
        QVERIFY(service_->Cancel(id));
        vault_->holdWrite = false;
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed[0][2].toString(), QString("cancelled"));
        QCOMPARE(AccountStore(path_).load().snapshot, saved);
        QCOMPARE(vault_->size(), 2);
    }
    void calendarVaultFailuresDoNotInvalidateAttachedIdentity_data() {
        QTest::addColumn<QString>("failure");
        QTest::addColumn<QString>("error");
        QTest::addColumn<QString>("status");
        QTest::newRow("missing") << QString("missing") << QString("credentials-missing") << QString("reconnect-required");
        QTest::newRow("wrong-provider") << QString("wrong-provider") << QString("invalid-credentials") << QString("reconnect-required");
        QTest::newRow("wrong-server") << QString("wrong-server") << QString("invalid-credentials") << QString("reconnect-required");
        QTest::newRow("locked") << QString("locked") << QString("vault-locked") << QString("vault-locked");
        QTest::newRow("unavailable") << QString("unavailable") << QString("vault-unavailable") << QString("storage-error");
    }
    void removingDuringCalendarReplacementCleansAllOwnedGenerations() {
        addFastmail();
        auto initial = AccountStore(path_).load().snapshot;
        attachCalendars(resolved(initial, 0));
        addCalendar("icloud");
        const auto saved = AccountStore(path_).load().snapshot;
        const auto account = resolved(saved, 0);
        const auto unrelatedRecord = saved.accounts[1];
        const auto unrelated = resolved(saved, 1);
        QVERIFY(service_->ConnectCalendars(requestId(), account.id, "new-calendar-login", "new-calendar-secret"));
        QTRY_VERIFY(caldav_->busy()); caldav_->cancel();
        vault_->writing = false; vault_->holdWrite = true;
        emit caldav_->discovered(calendarDiscovery("fastmail"));
        QTRY_VERIFY(vault_->writing.load());
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        const auto removal = requestId();
        QVERIFY(service_->RemoveAccount(removal, account.id));
        QVERIFY(accounts()[0].toObject()["removalPending"].toBool());
        vault_->holdWrite = false;
        QTRY_COMPARE(completed.size(), 2);
        QCOMPARE(completed[0][2].toString(), QString("cancelled"));
        QCOMPARE(completed[1][1].toString(), removal);
        QCOMPARE(completed[1][2].toString(), QString());
        emit caldav_->discovered(calendarDiscovery("fastmail"));
        QCOMPARE(AccountStore(path_).load().snapshot.accounts, QList<AccountRecord>{unrelatedRecord});
        QVERIFY(AccountStore(path_).load().snapshot.cleanupRecords.isEmpty());
        QCOMPARE(vault_->size(), 1);
        QVERIFY(vault_->items.contains(FakeVault::key({unrelated.id, unrelated.credentialGeneration})));
    }
    void uncertainFastmailIdentityRenewalDoesNotConsumeCalendarGrant() {
        addFastmail();
        auto initial = AccountStore(path_).load().snapshot;
        attachCalendars(resolved(initial, 0));
        const auto attached = AccountStore(path_).load().snapshot;
        const auto account = resolved(attached, 0);
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->CheckAccount(requestId(), account.id));
        QTRY_VERIFY(fastmail_->busy()); fastmail_->cancel();
        emit fastmail_->failed("network");
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed[0][2].toString(), QString("fastmail-renewal-uncertain"));
        auto current = AccountStore(path_).load().snapshot;
        QVERIFY(resolved(current, 0).renewalPending);
        QVERIFY(service_->CheckCalendars(requestId(), account.id));
        QTRY_VERIFY(caldav_->busy()); caldav_->cancel();
        emit caldav_->discovered(calendarDiscovery("fastmail"));
        QTRY_COMPARE(completed.size(), 2);
        QCOMPARE(completed[1][2].toString(), QString());
        current = AccountStore(path_).load().snapshot;
        const auto retained = resolved(current, 0);
        QVERIFY(retained.renewalPending);
        QCOMPARE(retained.credentialGeneration, account.credentialGeneration);
        QCOMPARE(retained.calendar->credentialGeneration, account.calendar->credentialGeneration);
        QCOMPARE(accounts()[0].toObject()["status"].toString(), QString("reconnect-required"));
        QCOMPARE(accounts()[0].toObject()["calendarStatus"].toString(), QString("connected"));
        QCOMPARE(vault_->size(), 2);
        QVERIFY(!service_->CheckAccount(requestId(), account.id));
        QVERIFY(!fastmail_->busy());
    }
    void calendarVaultFailuresDoNotInvalidateAttachedIdentity() {
        QFETCH(QString, failure);
        QFETCH(QString, error);
        QFETCH(QString, status);
        addFastmail();
        auto initial = AccountStore(path_).load().snapshot;
        attachCalendars(resolved(initial, 0));
        const auto saved = AccountStore(path_).load().snapshot;
        const auto account = resolved(saved, 0);
        const auto reference = FakeVault::key({account.id, account.calendar->credentialGeneration});
        if (failure == "locked") vault_->state = VaultStatus::Locked;
        else if (failure == "unavailable") vault_->state = VaultStatus::Unavailable;
        else {
            QMutexLocker lock(&vault_->mutex);
            if (failure == "missing") vault_->items.remove(reference);
            else if (failure == "wrong-provider") vault_->items[reference] = fastmailCredential();
            else vault_->items[reference].issuer = "https://different.example";
        }
        const auto requests = network_->requests.size();
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->CheckCalendars(requestId(), account.id));
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed[0][2].toString(), error);
        QCOMPARE(accounts()[0].toObject()["calendarStatus"].toString(), status);
        QCOMPARE(accounts()[0].toObject()["status"].toString(), QString("connected"));
        QCOMPARE(AccountStore(path_).load().snapshot, saved);
        QCOMPARE(network_->requests.size(), requests);
        QVERIFY(!caldav_->busy());
        QVERIFY(vault_->items.contains(FakeVault::key({account.id, account.credentialGeneration})));
    }
    void fastmailMissingRegistrationHasNoSideEffects() {
        FastmailProvider missing(network_.get(), FastmailProvider::Options{});
        AccountsService service(QDBusConnection("no-session"), path_, vault_, provider_.get(), nullptr,
            google_.get(), microsoft_.get(), &missing);
        QVERIFY(!QJsonDocument::fromJson(service.GetSnapshot().toUtf8()).object()["fastmailAvailable"].toBool());
        QVERIFY(!service.BeginFastmail(requestId(), {}));
        QCOMPARE(vault_->calls.load(), 0);
        QVERIFY(!missing.busy());
    }
    void fastmailCoexistsAndRetainsIdentityAcrossRestart() {
        add(); addGoogle(); addMicrosoft(); addFastmail();
        QCOMPARE(accounts().size(), 4);
        const auto snapshot = AccountStore(path_).load().snapshot;
        service_.reset(); createService();
        QCOMPARE(accounts().size(), 4);
        QCOMPARE(AccountStore(path_).load().snapshot, snapshot);
        for (const auto &row : accounts()) QCOMPARE(row.toObject()["status"].toString(), QString("saved"));
        QFile file(path_); QVERIFY(file.open(QIODevice::ReadOnly));
        const auto bytes = file.readAll();
        QVERIFY(!bytes.contains("sentinel"));
        QVERIFY(!service_->GetSnapshot().contains("refresh"));
    }
    void fastmailFailedOrCancelledRenewalNeverReplaysAfterRestart_data() {
        QTest::addColumn<bool>("cancelled");
        QTest::newRow("network-failure") << false;
        QTest::newRow("cancelled") << true;
    }
    void fastmailFailedOrCancelledRenewalNeverReplaysAfterRestart() {
        QFETCH(bool, cancelled);
        addFastmail();
        const auto initial = AccountStore(path_).load().snapshot;
        const auto account = resolved(initial, 0);
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        const auto id = requestId();
        QVERIFY(service_->CheckAccount(id, account.id));
        QTRY_VERIFY(fastmail_->busy());
        auto current = AccountStore(path_).load().snapshot;
        QVERIFY(resolved(current, 0).renewalPending);
        if (cancelled) QVERIFY(service_->Cancel(id));
        else { fastmail_->cancel(); emit fastmail_->failed("network-error"); }
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed[0][2].toString(), cancelled ? QString("cancelled") : QString("fastmail-renewal-uncertain"));
        QCOMPARE(accounts()[0].toObject()["status"].toString(), QString("reconnect-required"));
        service_.reset(); createService();
        const auto calls = vault_->calls.load();
        QVERIFY(!service_->CheckAccount(requestId(), account.id));
        QCOMPARE(vault_->calls.load(), calls);
        QVERIFY(!fastmail_->busy());
        current = AccountStore(path_).load().snapshot;
        QCOMPARE(resolved(current, 0).credentialGeneration, account.credentialGeneration);
        QSignalSpy reconnected(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->BeginFastmail(requestId(), account.id));
        QTRY_VERIFY(fastmail_->busy());
        fastmail_->cancel();
        auto credential = fastmailCredential(); credential.refreshToken = "fresh-grant-sentinel";
        emit fastmail_->authenticated(account.identity, "new-label@example.test", false, {"urn:ietf:params:jmap:core"}, credential);
        QTRY_COMPARE(reconnected.size(), 1);
        QCOMPARE(reconnected[0][2].toString(), QString());
        const auto reconnectedSnapshot = AccountStore(path_).load().snapshot;
        const auto saved = resolved(reconnectedSnapshot, 0);
        QCOMPARE(saved.id, account.id);
        QVERIFY(!saved.renewalPending);
        QCOMPARE(vault_->size(), 1);
    }
    void fastmailSuccessfulRenewalClearsMarkerOnlyAfterVaultCommit() {
        addFastmail();
        const auto initial = AccountStore(path_).load().snapshot;
        const auto account = resolved(initial, 0);
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->CheckAccount(requestId(), account.id));
        QTRY_VERIFY(fastmail_->busy());
        vault_->writing = false; vault_->holdWrite = true;
        fastmail_->cancel();
        auto credential = fastmailCredential(); credential.refreshToken = "rotated-fastmail-sentinel";
        emit fastmail_->authenticated(account.identity, "updated-label", false, {"urn:ietf:params:jmap:core"}, credential);
        QTRY_VERIFY(vault_->writing.load());
        QCOMPARE(completed.size(), 0);
        auto current = AccountStore(path_).load().snapshot;
        QVERIFY(resolved(current, 0).renewalPending);
        vault_->holdWrite = false;
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed[0][2].toString(), QString());
        current = AccountStore(path_).load().snapshot;
        const auto saved = resolved(current, 0);
        QVERIFY(!saved.renewalPending);
        QVERIFY(saved.credentialGeneration != account.credentialGeneration);
        QCOMPARE(vault_->size(), 1);
    }
    void fastmailMarkerDurabilityFailureNeverStartsRefresh() {
        addFastmail();
        const auto id = accounts()[0].toObject()["id"].toString();
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        failNextDirectorySync = true;
        QVERIFY(service_->CheckAccount(requestId(), id));
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed[0][2].toString(), QString("storage-error"));
        QCOMPARE(injectedDirectoryFailures.load(), 1);
        QVERIFY(!fastmail_->busy());
        service_.reset(); createService();
        QVERIFY(!service_->CheckAccount(requestId(), id));
        QCOMPARE(vault_->size(), 1);
    }
    void fastmailUncertainRenewalTakesPrecedenceOverCleanup() {
        addFastmail();
        auto saved = AccountStore(path_).load().snapshot;
        primaryGrant(saved, 0).renewalPending = true;
        saved.cleanupRecords.append({QStringLiteral("vault-credential"),
            {saved.accounts[0].id, requestId()}});
        QCOMPARE(AccountStore(path_).save(saved), StoreStatus::Ready);
        service_.reset(); createService();
        QCOMPARE(accounts()[0].toObject()["status"].toString(), QString("reconnect-required"));
        QVERIFY(!service_->CheckAccount(requestId(), saved.accounts[0].id));
        service_.reset(); createService();
        QCOMPARE(accounts()[0].toObject()["status"].toString(), QString("reconnect-required"));
        saved.accounts[0].removalPending = true;
        QCOMPARE(AccountStore(path_).save(saved), StoreStatus::Ready);
        service_.reset(); createService();
        QCOMPARE(accounts()[0].toObject()["status"].toString(), QString("removal-pending"));
    }
    void fastmailDuplicateWrongReconnectAndLocalRemovalStayIsolated() {
        addFastmail(); addFastmail("u-bob");
        auto saved = AccountStore(path_).load().snapshot;
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->BeginFastmail(requestId(), {}));
        QTRY_VERIFY(fastmail_->busy()); fastmail_->cancel();
        emit fastmail_->authenticated("u-alice", "same-label", false, {"urn:ietf:params:jmap:core"}, fastmailCredential());
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed[0][2].toString(), QString("duplicate-account"));
        QCOMPARE(AccountStore(path_).load().snapshot, saved);
        QVERIFY(service_->BeginFastmail(requestId(), saved.accounts[0].id));
        QTRY_VERIFY(fastmail_->busy()); fastmail_->cancel();
        emit fastmail_->authenticated("u-bob", "same-label", false, {"urn:ietf:params:jmap:core"}, fastmailCredential());
        QTRY_COMPARE(completed.size(), 2);
        QCOMPARE(completed[1][2].toString(), QString("identity-mismatch"));
        QCOMPARE(AccountStore(path_).load().snapshot, saved);
        QVERIFY(service_->CheckAccount(requestId(), saved.accounts[0].id));
        QTRY_VERIFY(fastmail_->busy());
        QVERIFY(service_->RemoveAccount(requestId(), saved.accounts[0].id));
        QTRY_COMPARE(completed.size(), 4);
        QCOMPARE(completed[3][2].toString(), QString());
        emit fastmail_->authenticated("u-alice", "late", false, {"urn:ietf:params:jmap:core"}, fastmailCredential());
        QCOMPARE(accounts().size(), 1);
        QCOMPARE(AccountStore(path_).load().snapshot.accounts[0], saved.accounts[1]);
        QCOMPARE(vault_->size(), 1);
    }
    void savedConnectionSurvivesServiceRestartWithoutHealthClaim() {
        add();
        QCOMPARE(accounts().size(), 1);
        QCOMPARE(accounts()[0].toObject()["status"].toString(), QString("connected"));
        QCOMPARE(vault_->size(), 1);
        QFile file(path_); QVERIFY(file.open(QIODevice::ReadOnly));
        const auto bytes = file.readAll();
        QVERIFY(!bytes.contains("sentinel-account-secret"));
        QVERIFY(!bytes.contains("login-alice"));
        QVERIFY(!service_->GetSnapshot().contains("sentinel-account-secret"));
        const auto original = accounts()[0].toObject();
        service_.reset(); const int calls = vault_->calls;
        createService();
        QCOMPARE(vault_->calls.load(), calls);
        QCOMPARE(accounts()[0].toObject()["id"], original["id"]);
        QCOMPARE(accounts()[0].toObject()["status"].toString(), QString("saved"));
        QCOMPARE(accounts()[0].toObject()["lastChecked"], original["lastChecked"]);
    }
    void checkUsesStoredCredentialAndPreservesIdentity() {
        add();
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->CheckAccount(requestId(), accounts()[0].toObject()["id"].toString()));
        QTRY_VERIFY(provider_->busy());
        provider_->cancel(); emit provider_->checked("alice", "Alice renamed");
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed[0][2].toString(), QString());
        QCOMPARE(accounts()[0].toObject()["displayName"].toString(), QString("Alice renamed"));
    }
    void cancelledVaultWriteCannotPublishAnAccount() {
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        const auto id = requestId();
        QVERIFY(service_->BeginNextcloud(id, "https://cloud.example/nextcloud", {}));
        QTRY_VERIFY(provider_->busy()); provider_->cancel();
        vault_->holdWrite = true;
        emit provider_->authenticated("https://cloud.example/nextcloud", "login", "sentinel", "alice", "Alice");
        QTRY_VERIFY(vault_->writing.load());
        QVERIFY(service_->Cancel(id));
        QCOMPARE(accounts().size(), 0);
        vault_->holdWrite = false;
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed[0][2].toString(), QString("cancelled"));
        QCOMPARE(accounts().size(), 0);
        QCOMPARE(vault_->size(), 0);
        QCOMPARE(AccountStore(path_).load().snapshot.accounts.size(), 0);
    }
    void ambiguousCommitRetainsCredentialsAndRequiresStoreReload_data() {
        QTest::addColumn<bool>("reconnect");
        QTest::addColumn<QString>("provider");
        QTest::addColumn<bool>("refresh");
        QTest::newRow("nextcloud-new-account") << false << QString("nextcloud") << false;
        QTest::newRow("nextcloud-reconnect") << true << QString("nextcloud") << false;
        QTest::newRow("google-new-account") << false << QString("google") << false;
        QTest::newRow("google-reconnect") << true << QString("google") << false;
        QTest::newRow("google-refresh") << true << QString("google") << true;
        QTest::newRow("microsoft-new-account") << false << QString("microsoft") << false;
        QTest::newRow("microsoft-reconnect") << true << QString("microsoft") << false;
        QTest::newRow("microsoft-refresh") << true << QString("microsoft") << true;
        QTest::newRow("fastmail-add") << false << QString("fastmail") << false;
        QTest::newRow("fastmail-reconnect") << true << QString("fastmail") << false;
        QTest::newRow("fastmail-refresh") << true << QString("fastmail") << true;
    }
    void ambiguousCommitRetainsCredentialsAndRequiresStoreReload() {
        QFETCH(bool, reconnect);
        QFETCH(QString, provider);
        const bool google = provider == "google";
        const bool microsoft = provider == "microsoft";
        const bool fastmail = provider == "fastmail";
        QFETCH(bool, refresh);
        QString accountId, priorGeneration;
        if (reconnect) {
            if (google) addGoogle();
            else if (microsoft) addMicrosoft();
            else if (fastmail) addFastmail();
            else add();
            const auto before = AccountStore(path_).load();
            QCOMPARE(before.status, StoreStatus::Ready);
            QCOMPARE(before.snapshot.accounts.size(), 1);
            accountId = before.snapshot.accounts[0].id;
            priorGeneration = resolved(before.snapshot, 0).credentialGeneration;
        }
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        const auto operationId = requestId();
        if (google) {
            QVERIFY(refresh ? service_->CheckAccount(operationId, accountId)
                            : service_->BeginGoogle(operationId, accountId));
            QTRY_VERIFY(google_->busy());
            google_->cancel();
        } else if (microsoft) {
            QVERIFY(refresh ? service_->CheckAccount(operationId, accountId)
                            : service_->BeginMicrosoft(operationId, accountId));
            QTRY_VERIFY(microsoft_->busy());
            microsoft_->cancel();
        } else if (fastmail) {
            QVERIFY(refresh ? service_->CheckAccount(operationId, accountId)
                            : service_->BeginFastmail(operationId, accountId));
            QTRY_VERIFY(fastmail_->busy());
            fastmail_->cancel();
        } else {
            QVERIFY(service_->BeginNextcloud(operationId, "https://cloud.example/nextcloud", accountId));
            QTRY_VERIFY(provider_->busy());
            provider_->cancel();
        }
        vault_->writing = false;
        vault_->holdWrite = true;
        auto replacement = microsoft ? microsoftCredential() : fastmail ? fastmailCredential() : googleCredential();
        replacement.refreshToken = "ambiguous-commit-secret";
        if (google) emit google_->authenticated("subject-alice", "alice@example.test", true,
                                                {"openid", "email"}, replacement);
        else if (microsoft) emit microsoft_->authenticated("subject-alice", "alice@example.test", false,
                                                {"openid", "profile", "email"}, replacement);
        else if (fastmail) emit fastmail_->authenticated("u-alice", "alice@example.test", false,
                                                {"urn:ietf:params:jmap:core"}, replacement);
        else emit provider_->authenticated("https://cloud.example/nextcloud", "login-alice",
                                           "ambiguous-commit-secret", "alice", "Alice");
        QTRY_VERIFY(vault_->writing.load());
        const auto staged = AccountStore(path_).load();
        QCOMPARE(staged.status, StoreStatus::Ready);
        QCOMPARE(staged.snapshot.accounts.size(), 1);
        QCOMPARE(staged.snapshot.accounts[0].removalPending, !reconnect);
        QCOMPARE(staged.snapshot.cleanupRecords.size(), reconnect ? 1 : 0);
        const int callsBeforeCommit = vault_->calls;

        // The staging rename and fsync have already succeeded. Fail only the
        // directory sync after the credential-bearing replacement is renamed.
        failNextDirectorySync = true;
        vault_->holdWrite = false;
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(injectedDirectoryFailures.load(), 1);
        QVERIFY(!failNextDirectorySync.load());
        QCOMPARE(completed[0][1].toString(), operationId);
        QCOMPARE(completed[0][2].toString(), QString("storage-error"));
        const auto publicState = QJsonDocument::fromJson(service_->GetSnapshot().toUtf8()).object();
        QCOMPARE(publicState["storeState"].toString(), QString("unavailable"));
        QVERIFY(!publicState["busy"].toBool());
        QCOMPARE(accounts().size(), 1);
        QCOMPARE(accounts()[0].toObject()["status"].toString(), QString("storage-error"));
        QVERIFY(!accounts()[0].toObject()["removalPending"].toBool());
        QCOMPARE(vault_->calls.load(), callsBeforeCommit);
        QCOMPARE(vault_->size(), reconnect ? 2 : 1);

        const auto visible = AccountStore(path_).load();
        QCOMPARE(visible.status, StoreStatus::Ready);
        QCOMPARE(visible.snapshot.accounts.size(), 1);
        const auto active = resolved(visible.snapshot, 0);
        if (reconnect) QCOMPARE(active.id, accountId);
        accountId = active.id;
        QVERIFY(active.credentialGeneration != priorGeneration);
        QVERIFY(!active.removalPending);
        QCOMPARE(visible.snapshot.cleanupRecords.size(), reconnect ? 1 : 0);
        if (reconnect) QCOMPARE(visible.snapshot.cleanupRecords[0].credential.generation, priorGeneration);
        {
            QMutexLocker lock(&vault_->mutex);
            const auto retained = vault_->items.value(FakeVault::key({active.id, active.credentialGeneration}));
            if (google || microsoft || fastmail) QCOMPARE(retained, replacement);
            else {
                QCOMPARE(retained.loginName, QString("login-alice"));
                QCOMPARE(retained.password, QByteArray("ambiguous-commit-secret"));
            }
            if (reconnect) QVERIFY(vault_->items.contains(FakeVault::key({active.id, priorGeneration})));
        }
        QVERIFY(!service_->BeginNextcloud(requestId(), "https://cloud.example/nextcloud", {}));
        QVERIFY(!service_->BeginNextcloud(requestId(), "https://cloud.example/nextcloud", accountId));
        QVERIFY(!service_->BeginGoogle(requestId(), {}));
        QVERIFY(!service_->BeginGoogle(requestId(), accountId));
        QVERIFY(!service_->BeginMicrosoft(requestId(), {}));
        QVERIFY(!service_->BeginMicrosoft(requestId(), accountId));
        QVERIFY(!service_->BeginFastmail(requestId(), {}));
        QVERIFY(!service_->BeginFastmail(requestId(), accountId));
        QVERIFY(!service_->CheckAccount(requestId(), accountId));
        QVERIFY(!service_->RemoveAccount(requestId(), accountId));
        QCOMPARE(vault_->calls.load(), callsBeforeCommit);
        QCOMPARE(AccountStore(path_).load().snapshot, visible.snapshot);
        QVERIFY(!service_->GetSnapshot().contains("ambiguous-commit-secret"));

        service_.reset();
        createService();
        const auto restored = QJsonDocument::fromJson(service_->GetSnapshot().toUtf8()).object();
        QCOMPARE(restored["storeState"].toString(), QString("ready"));
        QCOMPARE(accounts().size(), 1);
        QCOMPARE(accounts()[0].toObject()["id"].toString(), accountId);
        QCOMPARE(accounts()[0].toObject()["status"].toString(), reconnect ? QString("cleanup-required") : QString("saved"));
        QCOMPARE(vault_->calls.load(), callsBeforeCommit);
        QCOMPARE(vault_->size(), reconnect ? 2 : 1);
    }
    void lockedVaultPreventsBrowserSignIn() {
        vault_->state = VaultStatus::Locked;
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->BeginNextcloud(requestId(), "https://cloud.example", {}));
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed[0][2].toString(), QString("vault-locked"));
        QVERIFY(!provider_->busy());
        QCOMPARE(accounts().size(), 0);
    }
    void reusedRequestIdCannotRunStaleDeferredWork() {
        const auto id = requestId();
        QVERIFY(service_->BeginNextcloud(id, "https://cloud.example", {}));
        QVERIFY(service_->Cancel(id));
        QVERIFY(service_->BeginNextcloud(id, "https://cloud.example", {}));
        QTRY_VERIFY(provider_->busy());
        QCOMPARE(vault_->calls.load(), 1);
        QVERIFY(service_->Cancel(id));
    }
    void unavailableVaultIsNotReportedAsLocked() {
        add();
        vault_->state = VaultStatus::Unavailable;
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->CheckAccount(requestId(), accounts()[0].toObject()["id"].toString()));
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed[0][2].toString(), QString("vault-unavailable"));
        QCOMPARE(accounts()[0].toObject()["status"].toString(), QString("storage-error"));
        QCOMPARE(vault_->size(), 1);
    }
    void removalDuringCredentialReplacementStopsAndCleansBothGenerations() {
        add();
        const auto accountId = accounts()[0].toObject()["id"].toString();
        QVERIFY(service_->BeginNextcloud(requestId(), "https://cloud.example/nextcloud", accountId));
        QTRY_VERIFY(provider_->busy()); provider_->cancel();
        vault_->writing = false; vault_->holdWrite = true;
        emit provider_->authenticated("https://cloud.example/nextcloud", "login", "replacement", "alice", "Alice");
        QTRY_VERIFY(vault_->writing.load());
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        const auto removal = requestId();
        QVERIFY(service_->RemoveAccount(removal, accountId));
        QVERIFY(accounts()[0].toObject()["removalPending"].toBool());
        vault_->holdWrite = false;
        QTRY_COMPARE(completed.size(), 2);
        QCOMPARE(completed[1][1].toString(), removal);
        QCOMPARE(completed[1][2].toString(), QString());
        QVERIFY(accounts().isEmpty());
        QCOMPARE(vault_->size(), 0);
    }
    void reconnectRetainsIdAndReplacesOnlyAfterSameIdentityValidation() {
        add();
        const auto id = accounts()[0].toObject()["id"].toString();
        auto current = AccountStore(path_).load().snapshot;
        const auto generation = resolved(current, 0).credentialGeneration;
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->BeginNextcloud(requestId(), "https://cloud.example/nextcloud", id));
        QTRY_VERIFY(provider_->busy()); provider_->cancel();
        emit provider_->authenticated("https://cloud.example/nextcloud", "other", "wrong", "bob", "Bob");
        QCOMPARE(completed.size(), 1);
        QCOMPARE(completed[0][2].toString(), QString("identity-mismatch"));
        current = AccountStore(path_).load().snapshot;
        QCOMPARE(resolved(current, 0).credentialGeneration, generation);
        QCOMPARE(vault_->size(), 1);
        add("alice", id);
        QCOMPARE(accounts()[0].toObject()["id"].toString(), id);
        current = AccountStore(path_).load().snapshot;
        QVERIFY(resolved(current, 0).credentialGeneration != generation);
        QCOMPARE(vault_->size(), 1);
        QVERIFY(current.cleanupRecords.isEmpty());
    }
    void duplicateDoesNotOverwriteAndTwoAccountsStayIndependent() {
        add();
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->BeginNextcloud(requestId(), "https://cloud.example/nextcloud", {}));
        QTRY_VERIFY(provider_->busy()); provider_->cancel();
        emit provider_->authenticated("https://cloud.example/nextcloud", "login", "new", "alice", "Alice");
        QCOMPARE(completed.size(), 1);
        QCOMPARE(completed[0][2].toString(), QString("duplicate-account"));
        QCOMPARE(vault_->size(), 1);
        add("bob");
        QCOMPARE(accounts().size(), 2);
        QCOMPARE(vault_->size(), 2);
    }
    void failedRemovalSurvivesRestartAndBlocksChecks() {
        add();
        const auto id = accounts()[0].toObject()["id"].toString();
        vault_->state = VaultStatus::Locked;
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        const auto removal = requestId();
        QVERIFY(service_->RemoveAccount(removal, id));
        QVERIFY(!service_->Cancel(removal));
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(accounts()[0].toObject()["status"].toString(), QString("removal-pending"));
        service_.reset(); createService();
        QVERIFY(!service_->CheckAccount(requestId(), id));
        vault_->state = VaultStatus::Ready;
        QSignalSpy retried(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->RemoveAccount(requestId(), id));
        QTRY_COMPARE(retried.size(), 1);
        QCOMPARE(retried[0][2].toString(), QString());
        QVERIFY(accounts().isEmpty());
        QCOMPARE(vault_->size(), 0);
    }
    void cancelStopsLateProviderReplyAndCheckFailureIsNotDeletion() {
        const auto id = requestId();
        QVERIFY(service_->BeginNextcloud(id, "https://cloud.example/nextcloud", {}));
        QTRY_VERIFY(provider_->busy());
        QVERIFY(service_->Cancel(id));
        emit provider_->authenticated("https://cloud.example/nextcloud", "login", "late", "alice", "Alice");
        QCOMPARE(accounts().size(), 0);
        add();
        QVERIFY(service_->CheckAccount(requestId(), accounts()[0].toObject()["id"].toString()));
        QTRY_VERIFY(provider_->busy()); provider_->cancel(); emit provider_->failed("network");
        QCOMPARE(accounts()[0].toObject()["status"].toString(), QString("offline"));
        QCOMPARE(vault_->size(), 1);
    }
    void googleRegistrationAbsenceDoesNotTouchVaultOrStartBrowser() {
        GoogleProvider unconfigured(network_.get(), GoogleProvider::Options{});
        AccountsService service(QDBusConnection("no-session"), path_, vault_, provider_.get(), nullptr, &unconfigured);
        QVERIFY(!QJsonDocument::fromJson(service.GetSnapshot().toUtf8()).object()["googleAvailable"].toBool());
        QVERIFY(!service.BeginGoogle(requestId(), {}));
        QCOMPARE(vault_->calls.load(), 0);
        QVERIFY(!unconfigured.busy());
        QVERIFY(!QFile::exists(path_));
    }
    void microsoftMissingRegistrationNeverTouchesVaultOrBrowser() {
        MicrosoftProvider unconfigured(network_.get(), MicrosoftProvider::Options{});
        AccountsService service(QDBusConnection("no-session"), path_, vault_, provider_.get(), nullptr, google_.get(), &unconfigured);
        QVERIFY(!QJsonDocument::fromJson(service.GetSnapshot().toUtf8()).object()["microsoftAvailable"].toBool());
        QVERIFY(!service.BeginMicrosoft(requestId(), {}));
        QCOMPARE(vault_->calls.load(), 0);
        QVERIFY(!unconfigured.busy());
        QVERIFY(!QFile::exists(path_));
    }
    void microsoftSavedIdentityCoexistsAndRestartsWithoutNetworkOrVault() {
        add(); addGoogle(); addMicrosoft();
        QCOMPARE(accounts().size(), 3);
        QCOMPARE(vault_->size(), 3);
        const auto saved = AccountStore(path_).load().snapshot;
        QCOMPARE(saved.accounts[2].providerId, QString("microsoft"));
        QCOMPARE(saved.accounts[2].server, microsoftCredential().issuer);
        QCOMPARE(resolved(saved, 2).clientId, microsoft_->clientId());
        QVERIFY(!saved.accounts[2].emailVerified);
        QFile file(path_); QVERIFY(file.open(QIODevice::ReadOnly));
        const auto bytes = file.readAll();
        for (const auto &secret : {"sentinel-microsoft-refresh", "oidcNonce", "refreshToken"}) {
            QVERIFY(!bytes.contains(secret));
            QVERIFY(!service_->GetSnapshot().contains(QString::fromLatin1(secret)));
        }
        const auto calls = vault_->calls.load();
        service_.reset(); createService();
        QCOMPARE(vault_->calls.load(), calls);
        QCOMPARE(accounts()[2].toObject()["status"].toString(), QString("saved"));
        QCOMPARE(AccountStore(path_).load().snapshot, saved);
    }
    void microsoftTenantSubjectAndClientAreNotReplacedByMatchingEmail() {
        addMicrosoft();
        const auto saved = AccountStore(path_).load().snapshot;
        const auto id = saved.accounts[0].id;
        auto otherTenant = microsoftCredential();
        otherTenant.issuer = "https://login.microsoftonline.com/aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee/v2.0";
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        for (bool tenantMismatch : {false, true}) {
            QVERIFY(service_->BeginMicrosoft(requestId(), id));
            QTRY_VERIFY(microsoft_->busy()); microsoft_->cancel();
            emit microsoft_->authenticated(tenantMismatch ? "subject-alice" : "subject-bob", "alice@example.test", false,
                {"openid", "profile", "email"}, tenantMismatch ? otherTenant : microsoftCredential());
            QCOMPARE(completed.last()[2].toString(), QString("identity-mismatch"));
            QCOMPARE(AccountStore(path_).load().snapshot, saved);
        }
        QVERIFY(!service_->BeginGoogle(requestId(), id));
        QVERIFY(!service_->BeginNextcloud(requestId(), "https://cloud.example", id));
        QVERIFY(service_->BeginMicrosoft(requestId(), {}));
        QTRY_VERIFY(microsoft_->busy()); microsoft_->cancel();
        emit microsoft_->authenticated("subject-alice", "new@example.test", false, {"openid", "profile", "email"}, microsoftCredential());
        QCOMPARE(completed.last()[2].toString(), QString("duplicate-account"));
        QCOMPARE(AccountStore(path_).load().snapshot, saved);
        addMicrosoft("subject-alice", otherTenant);
        addMicrosoft("subject-bob");
        QCOMPARE(accounts().size(), 3);
        QCOMPARE(vault_->size(), 3);
    }
    void microsoftRenewalPublishesOnlyAfterSecureSave() {
        addMicrosoft();
        const auto priorSnapshot = AccountStore(path_).load().snapshot;
        const auto prior = resolved(priorSnapshot, 0);
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->CheckAccount(requestId(), prior.id));
        QVERIFY(!service_->CheckAccount(requestId(), prior.id));
        QTRY_VERIFY(microsoft_->busy()); microsoft_->cancel();
        auto credential = microsoftCredential(); credential.refreshToken = "replacement-microsoft-refresh";
        vault_->writing = false; vault_->holdWrite = true;
        emit microsoft_->authenticated(prior.identity, "Changed label", false, {"openid", "profile", "email"}, credential);
        QTRY_VERIFY(vault_->writing.load());
        QCOMPARE(completed.size(), 0);
        QCOMPARE(resolved(AccountStore(path_).load().snapshot, 0), prior);
        vault_->holdWrite = false;
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed[0][2].toString(), QString());
        const auto after = AccountStore(path_).load().snapshot;
        const auto afterAccount = resolved(after, 0);
        QCOMPARE(afterAccount.id, prior.id);
        QVERIFY(afterAccount.credentialGeneration != prior.credentialGeneration);
        QVERIFY(after.cleanupRecords.isEmpty());
        QCOMPARE(vault_->size(), 1);
        QCOMPARE(vault_->items.value(FakeVault::key({prior.id, afterAccount.credentialGeneration})), credential);
    }
    void microsoftCancelAndRemoveRejectLateCompletion() {
        const auto request = requestId();
        QVERIFY(service_->BeginMicrosoft(request, {}));
        QTRY_VERIFY(microsoft_->busy());
        QVERIFY(service_->Cancel(request));
        emit microsoft_->authenticated("late", "late", false, {"openid", "profile", "email"}, microsoftCredential());
        QVERIFY(accounts().isEmpty());
        addMicrosoft();
        const auto saved = AccountStore(path_).load().snapshot;
        const auto account = resolved(saved, 0);
        QVERIFY(service_->CheckAccount(requestId(), account.id));
        QTRY_VERIFY(microsoft_->busy()); microsoft_->cancel();
        vault_->writing = false; vault_->holdWrite = true;
        emit microsoft_->authenticated(account.identity, "Alice", false, {"openid", "profile", "email"}, microsoftCredential());
        QTRY_VERIFY(vault_->writing.load());
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->RemoveAccount(requestId(), account.id));
        vault_->holdWrite = false;
        QTRY_COMPARE(completed.size(), 2);
        QCOMPARE(completed[1][2].toString(), QString());
        emit microsoft_->authenticated(account.identity, "Alice", false, {"openid", "profile", "email"}, microsoftCredential());
        QVERIFY(accounts().isEmpty());
        QCOMPARE(vault_->size(), 0);
    }
    void microsoftOfflineAndPolicyFailuresKeepSavedIdentity() {
        addMicrosoft();
        const auto saved = AccountStore(path_).load().snapshot;
        for (const auto &code : {"network", "microsoft-interaction-required", "microsoft-policy-blocked", "credentials-rejected"}) {
            QVERIFY(service_->CheckAccount(requestId(), saved.accounts[0].id));
            QTRY_VERIFY(microsoft_->busy()); microsoft_->cancel(); emit microsoft_->failed(QString::fromLatin1(code));
            QCOMPARE(accounts()[0].toObject()["status"].toString(), QString(code == QString("network") ? "offline" : "reconnect-required"));
            QCOMPARE(AccountStore(path_).load().snapshot, saved);
            QCOMPARE(vault_->size(), 1);
        }
    }
    void microsoftRegistrationChangePreservesLocalRemoval() {
        addMicrosoft();
        const auto saved = AccountStore(path_).load().snapshot;
        const auto id = saved.accounts[0].id;
        service_.reset();
        MicrosoftProvider::Options different;
        different.clientId = "aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee";
        microsoft_ = std::make_unique<MicrosoftProvider>(network_.get(), different);
        createService();
        const int calls = vault_->calls;
        QVERIFY(!service_->BeginMicrosoft(requestId(), id));
        QVERIFY(!service_->CheckAccount(requestId(), id));
        QCOMPARE(vault_->calls.load(), calls);
        QCOMPARE(AccountStore(path_).load().snapshot, saved);
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->RemoveAccount(requestId(), id));
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed[0][2].toString(), QString());
        QVERIFY(accounts().isEmpty());
        QCOMPARE(vault_->size(), 0);
    }
    void microsoftMismatchedVaultTenantRequiresReconnectRatherThanOffline() {
        addMicrosoft();
        const auto saved = AccountStore(path_).load().snapshot;
        const auto account = resolved(saved, 0);
        {
            QMutexLocker lock(&vault_->mutex);
            vault_->items[FakeVault::key({account.id, account.credentialGeneration})].issuer =
                "https://login.microsoftonline.com/aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee/v2.0";
        }
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->CheckAccount(requestId(), account.id));
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed[0][2].toString(), QString("invalid-credentials"));
        QCOMPARE(accounts()[0].toObject()["status"].toString(), QString("reconnect-required"));
        QCOMPARE(AccountStore(path_).load().snapshot, saved);
        QCOMPARE(vault_->size(), 1);
        QVERIFY(!microsoft_->busy());
    }
    void googleRetentionRestartAndNextcloudCoexistence() {
        add(); addGoogle();
        QCOMPARE(accounts().size(), 2);
        QCOMPARE(vault_->size(), 2);
        const auto saved = AccountStore(path_).load().snapshot;
        QCOMPARE(saved.accounts[1].providerId, QString("google"));
        QCOMPARE(resolved(saved, 1).clientId, google_->clientId());
        QVERIFY(saved.accounts[1].emailVerified);
        QFile file(path_); QVERIFY(file.open(QIODevice::ReadOnly));
        const auto bytes = file.readAll();
        for (const auto &secret : {"sentinel-google-refresh", "PRIVATE KEY", "oidcNonce", "dpopKey"}) {
            QVERIFY(!bytes.contains(secret));
            QVERIFY(!service_->GetSnapshot().contains(QString::fromLatin1(secret)));
        }
        const auto calls = vault_->calls.load();
        service_.reset(); createService();
        QCOMPARE(vault_->calls.load(), calls);
        QCOMPARE(accounts()[1].toObject()["status"].toString(), QString("saved"));
        QCOMPARE(AccountStore(path_).load().snapshot, saved);
    }
    void googleDuplicateWrongIdentityAndCrossProviderReconnectPreservePriorCredential() {
        addGoogle();
        const auto saved = AccountStore(path_).load().snapshot;
        const auto id = saved.accounts[0].id;
        QVERIFY(!service_->BeginNextcloud(requestId(), "https://accounts.google.com", id));
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->BeginGoogle(requestId(), id));
        QTRY_VERIFY(google_->busy()); google_->cancel();
        emit google_->authenticated("subject-bob", "alice@example.test", true, {"openid", "email"}, googleCredential());
        QCOMPARE(completed.size(), 1);
        QCOMPARE(completed[0][2].toString(), QString("identity-mismatch"));
        QCOMPARE(AccountStore(path_).load().snapshot, saved);
        completed.clear();
        QVERIFY(service_->BeginGoogle(requestId(), {}));
        QTRY_VERIFY(google_->busy()); google_->cancel();
        emit google_->authenticated("subject-alice", "changed@example.test", true, {"openid", "email"}, googleCredential());
        QCOMPARE(completed.size(), 1);
        QCOMPARE(completed[0][2].toString(), QString("duplicate-account"));
        QCOMPARE(AccountStore(path_).load().snapshot, saved);
        QCOMPARE(vault_->size(), 1);
        addGoogle("subject-bob");
        QCOMPARE(accounts().size(), 2);
    }
    void googleRefreshReplacesCredentialBeforePublishingSuccess() {
        addGoogle();
        const auto priorSnapshot = AccountStore(path_).load().snapshot;
        const auto prior = resolved(priorSnapshot, 0);
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->CheckAccount(requestId(), prior.id));
        QTRY_VERIFY(google_->busy()); google_->cancel();
        auto refreshed = googleCredential(); refreshed.refreshToken = "replacement-google-refresh";
        vault_->writing = false; vault_->holdWrite = true;
        emit google_->authenticated(prior.identity, "renamed@example.test", true, {"openid", "email"}, refreshed);
        QTRY_VERIFY(vault_->writing.load());
        QCOMPARE(completed.size(), 0);
        QCOMPARE(resolved(AccountStore(path_).load().snapshot, 0), prior);
        vault_->holdWrite = false;
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed[0][2].toString(), QString());
        const auto after = AccountStore(path_).load().snapshot;
        const auto afterAccount = resolved(after, 0);
        QCOMPARE(afterAccount.id, prior.id);
        QVERIFY(afterAccount.credentialGeneration != prior.credentialGeneration);
        QVERIFY(after.cleanupRecords.isEmpty());
        QCOMPARE(vault_->size(), 1);
        QCOMPARE(vault_->items.value(FakeVault::key({prior.id, afterAccount.credentialGeneration})), refreshed);
    }
    void googleRemovalDuringRefreshWritePreventsResurrection() {
        addGoogle();
        const auto saved = AccountStore(path_).load().snapshot;
        const auto account = resolved(saved, 0);
        QVERIFY(service_->CheckAccount(requestId(), account.id));
        QTRY_VERIFY(google_->busy()); google_->cancel();
        vault_->writing = false; vault_->holdWrite = true;
        const auto credential = googleCredential();
        emit google_->authenticated(account.identity, "alice@example.test", true, {"openid", "email"}, credential);
        QTRY_VERIFY(vault_->writing.load());
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->RemoveAccount(requestId(), account.id));
        vault_->holdWrite = false;
        QTRY_COMPARE(completed.size(), 2);
        QCOMPARE(completed[1][2].toString(), QString());
        emit google_->authenticated(account.identity, "alice@example.test", true, {"openid", "email"}, credential);
        QVERIFY(accounts().isEmpty());
        QCOMPARE(vault_->size(), 0);
        QVERIFY(AccountStore(path_).load().snapshot.accounts.isEmpty());
    }
    void googleCancellationAndOfflinePreserveTheAccount() {
        const auto request = requestId();
        QVERIFY(service_->BeginGoogle(request, {}));
        QTRY_VERIFY(google_->busy());
        QVERIFY(service_->Cancel(request));
        emit google_->authenticated("late-subject", "late@example.test", true, {"openid", "email"}, googleCredential());
        QVERIFY(accounts().isEmpty());
        addGoogle();
        const auto saved = AccountStore(path_).load().snapshot;
        QVERIFY(service_->CheckAccount(requestId(), saved.accounts[0].id));
        QTRY_VERIFY(google_->busy()); google_->cancel(); emit google_->failed("network");
        QCOMPARE(accounts()[0].toObject()["status"].toString(), QString("offline"));
        QCOMPARE(AccountStore(path_).load().snapshot, saved);
        QCOMPARE(vault_->size(), 1);
    }
    void googleRegistrationChangeAllowsOnlyLocalRemoval() {
        addGoogle();
        const auto saved = AccountStore(path_).load().snapshot;
        const auto id = saved.accounts[0].id;
        service_.reset();
        GoogleProvider::Options different;
        different.clientId = "different-client.apps.googleusercontent.com";
        google_ = std::make_unique<GoogleProvider>(network_.get(), different);
        createService();
        const int calls = vault_->calls;
        QVERIFY(!service_->BeginGoogle(requestId(), id));
        QVERIFY(!service_->CheckAccount(requestId(), id));
        QCOMPARE(vault_->calls.load(), calls);
        QCOMPARE(AccountStore(path_).load().snapshot, saved);
        QVERIFY(!google_->busy());
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->RemoveAccount(requestId(), id));
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed[0][2].toString(), QString());
        QVERIFY(accounts().isEmpty());
        QCOMPARE(vault_->size(), 0);
    }

    void protonRejectsGenericPasswordAndWebDavAdmissionsBeforeAnySideEffect() {
        const auto bridgeLog = companionDirectory_->filePath(QStringLiteral("bridge-boundary.log"));
        const auto driveLog = companionDirectory_->filePath(QStringLiteral("drive-boundary.log"));
        const auto bridgePath = writeCompanionExecutable(companionDirectory_->path(),
            QStringLiteral("protonmail-bridge-core"), bridgeScript(bridgeLog));
        const auto drivePath = writeCompanionExecutable(companionDirectory_->path(),
            QStringLiteral("proton-drive"), driveScript(driveLog));
        QVERIFY(!bridgePath.isEmpty());
        QVERIFY(!drivePath.isEmpty());
        createService(bridgePath, drivePath);

        const int vaultCalls = vault_->calls.load();
        const int mailCalls = mailBackend_->count();
        const int networkCalls = network_->requests.size();
        QVERIFY(!service_->BeginMailPassword(requestId(), {}, QStringLiteral("proton"),
            QStringLiteral("imap.attacker.invalid"), 993, QStringLiteral("implicit-tls"),
            QStringLiteral("person@example.test"), QStringLiteral("PRIVATE_PASSWORD"),
            QStringLiteral("smtp.attacker.invalid"), 465, QStringLiteral("implicit-tls"),
            QStringLiteral("person@example.test"), QStringLiteral("PRIVATE_PASSWORD")));
        QVERIFY(!service_->ConnectFiles(requestId(), {}, QStringLiteral("proton"),
            QStringLiteral("https://attacker.invalid/dav/"),
            QStringLiteral("person@example.test"), QStringLiteral("PRIVATE_PASSWORD")));

        QCOMPARE(vault_->calls.load(), vaultCalls);
        QCOMPARE(mailBackend_->count(), mailCalls);
        QCOMPARE(network_->requests.size(), networkCalls);
        QVERIFY(!webdav_->busy());
        QVERIFY(commandLog(bridgeLog).isEmpty());
        QVERIFY(commandLog(driveLog).isEmpty());
        QVERIFY(accounts().isEmpty());
    }

    void protonBridgeConnectCheckRestartDisconnectUsesPinnedLocalCredential() {
        const auto logPath = companionDirectory_->filePath(QStringLiteral("bridge-commands.log"));
        const auto bridgePath = writeCompanionExecutable(companionDirectory_->path(),
            QStringLiteral("protonmail-bridge-core"), bridgeScript(logPath));
        QVERIFY(!bridgePath.isEmpty());
        createService(bridgePath, {});

        const QString mailbox = QStringLiteral("bridge-user@example.test");
        const QString password = QStringLiteral("sentinel-bridge-local-password");
        const QString fingerprint(64, u'a');
        QSignalSpy connected(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->BeginProtonBridgeEmail(requestId(), {}, mailbox, password,
            1143, QStringLiteral("implicit-tls"), 1025,
            QStringLiteral("starttls-required"), fingerprint));
        QTRY_COMPARE(connected.size(), 1);
        QCOMPARE(connected[0][2].toString(), QString());

        const auto saved = AccountStore(path_).load().snapshot;
        QVERIFY(validAccountSnapshot(saved));
        QCOMPARE(saved.accounts.size(), 1);
        QCOMPARE(saved.grants.size(), 1);
        QCOMPARE(saved.serviceConnections.size(), 1);
        const auto account = resolved(saved, 0);
        QCOMPARE(account.providerId, QStringLiteral("proton"));
        QCOMPARE(account.identity, mailbox);
        QVERIFY(account.companionEmail.has_value());
        QVERIFY(!account.companionFiles.has_value());
        const auto *connection = findEmailConnection(saved, account.id);
        QVERIFY(connection && connection->email && connection->companion);
        QCOMPARE(connection->adapter, QStringLiteral("proton-mail-bridge"));
        QCOMPARE(connection->grantIds.size(), 1);
        QCOMPARE(connection->companion->companionId, QStringLiteral("proton-mail-bridge"));
        QCOMPARE(connection->companion->version, QStringLiteral("3.27.0"));
        QCOMPARE(connection->companion->sessionOwnerUid, QString::number(::geteuid()));
        QCOMPARE(connection->companion->sessionSlot, QStringLiteral("default"));
        QCOMPARE(connection->companion->credentialOwner, QStringLiteral("external-companion"));
        QCOMPARE(connection->companion->resourceId, mailbox);
        QCOMPARE(connection->email->incoming.host, QStringLiteral("127.0.0.1"));
        QCOMPARE(connection->email->outgoing.host, QStringLiteral("127.0.0.1"));
        QCOMPARE(connection->email->incoming.certificateSha256, fingerprint);
        QCOMPARE(connection->email->outgoing.certificateSha256, fingerprint);

        const auto *grant = findGrant(saved, connection->grantIds.constFirst());
        QVERIFY(grant);
        QCOMPARE(saved.accounts.constFirst().primaryGrantId, grant->id);
        QCOMPARE(grant->authType, QStringLiteral("mail-password"));
        QCOMPARE(grant->roles, QStringList({QStringLiteral("incoming"), QStringLiteral("outgoing")}));
        QCOMPARE(vault_->size(), 1);
        const auto credential = vault_->items.value(FakeVault::key(grant->credential));
        QCOMPARE(credential.providerId, QStringLiteral("mail-password"));
        QCOMPARE(credential.loginName, mailbox);
        QCOMPARE(credential.password, password.toUtf8());
        QCOMPARE(credential.authorities, grant->audiences);

        QCOMPARE(mailBackend_->count(), 2);
        {
            QMutexLocker lock(&mailBackend_->mutex);
            QCOMPARE(mailBackend_->requests.size(), 2);
            for (const auto &request : std::as_const(mailBackend_->requests)) {
                QCOMPARE(request.host, QStringLiteral("127.0.0.1"));
                QCOMPARE(request.certificateSha256, QByteArray(32, char(0xaa)));
                QVERIFY(request.allowPinnedSelfSignedLoopback);
            }
            QCOMPARE(mailBackend_->passwords, QList<QByteArray>({password.toUtf8(), password.toUtf8()}));
        }

        const auto snapshotText = service_->GetSnapshot();
        QVERIFY(!snapshotText.contains(password));
        QVERIFY(!snapshotText.contains(grant->credential.generation));
        QVERIFY(!snapshotText.contains(fingerprint));
        const auto projected = accounts().first().toObject();
        const auto calendarService = projected.value(QStringLiteral("services"))
                                         .toObject().value(QStringLiteral("calendar")).toObject();
        QCOMPARE(calendarService.value(QStringLiteral("providerCapability")).toString(),
                 QStringLiteral("conditional"));
        QCOMPARE(calendarService.value(QStringLiteral("implementation")).toString(),
                 QStringLiteral("not-implemented"));
        QCOMPARE(calendarService.value(QStringLiteral("readiness")).toString(),
                 QStringLiteral("not-applicable"));
        QCOMPARE(calendarService.value(QStringLiteral("authorization")).toString(),
                 QStringLiteral("not-authorized"));
        const auto email = projected.value(QStringLiteral("email")).toObject();
        QCOMPARE(email.value(QStringLiteral("connectionMethod")).toString(),
                 QStringLiteral("official-companion"));
        QCOMPARE(email.value(QStringLiteral("accountBinding")).toString(),
                 QStringLiteral("verified-mailbox"));
        QCOMPARE(email.value(QStringLiteral("credentialOwner")).toString(),
                 QStringLiteral("external-companion"));
        QCOMPARE(email.value(QStringLiteral("sessionOwnerUid")).toString(),
                 QString::number(::geteuid()));
        QCOMPARE(email.value(QStringLiteral("incoming")).toObject()
                     .value(QStringLiteral("host")).toString(), QStringLiteral("127.0.0.1"));

        const int callsBeforeRestart = vault_->calls.load();
        service_.reset();
        const auto upgradedPath = writeCompanionExecutable(companionDirectory_->path(),
            QStringLiteral("protonmail-bridge-core"), bridgeScript(logPath, "3.27.3"));
        QVERIFY(!upgradedPath.isEmpty());
        createService(upgradedPath, {});
        QCOMPARE(vault_->calls.load(), callsBeforeRestart);
        QCOMPARE(accounts().size(), 1);
        QSignalSpy checked(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->CheckAccount(requestId(), account.id));
        QTRY_COMPARE(checked.size(), 1);
        QCOMPARE(checked[0][2].toString(), QString());
        QCOMPARE(mailBackend_->count(), 4);
        const auto upgraded = AccountStore(path_).load();
        QCOMPARE(upgraded.status, StoreStatus::Ready);
        QCOMPARE(upgraded.snapshot.accounts.size(), 1);
        const auto *refreshed = findEmailConnection(upgraded.snapshot, account.id);
        QVERIFY(refreshed && refreshed->companion);
        QCOMPARE(refreshed->companion->version, QStringLiteral("3.27.3"));

        QVERIFY(service_->BeginProtonBridgeEmail(requestId(), account.id, mailbox, password,
            1143, QStringLiteral("implicit-tls"), 1025,
            QStringLiteral("starttls-required"), fingerprint));
        QTRY_COMPARE(checked.size(), 2);
        QCOMPARE(checked[1][2].toString(), QString());
        QCOMPARE(mailBackend_->count(), 6);
        const auto reconnected = AccountStore(path_).load();
        QCOMPARE(reconnected.status, StoreStatus::Ready);
        QCOMPARE(reconnected.snapshot.accounts.size(), 1);
        const auto *linked = findEmailConnection(reconnected.snapshot, account.id);
        QVERIFY(linked && linked->companion);
        QCOMPARE(linked->companion->version, QStringLiteral("3.27.3"));

        QSignalSpy disconnected(service_.get(), &AccountsService::operationCompleted);
        const auto commandsBeforeDisconnect = commandLog(logPath);
        QVERIFY(service_->DisconnectEmail(requestId(), account.id));
        QTRY_COMPARE(disconnected.size(), 1);
        QCOMPARE(disconnected[0][2].toString(), QString());
        QVERIFY(AccountStore(path_).load().snapshot.accounts.isEmpty());
        QCOMPARE(vault_->size(), 0);
        QCOMPARE(commandLog(logPath), commandsBeforeDisconnect);
        const auto commands = commandLog(logPath);
        QCOMPARE(commands, QStringList({"--version", "--version", "--version"}));
        QVERIFY(!containsSessionMutation(commands));
    }

    void protonBridgeRemoveCancelAndErrorsNeverMutateTheCompanionSession() {
        const QString mailbox = QStringLiteral("bridge-user@example.test");
        const QString password = QStringLiteral("sentinel-bridge-local-password");
        const QString fingerprint(64, u'b');

        const auto removeLog = companionDirectory_->filePath(QStringLiteral("bridge-remove.log"));
        const auto removeBridge = writeCompanionExecutable(companionDirectory_->path(),
            QStringLiteral("protonmail-bridge-core"), bridgeScript(removeLog));
        QVERIFY(!removeBridge.isEmpty());
        createService(removeBridge, {});
        QSignalSpy added(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->BeginProtonBridgeEmail(requestId(), {}, mailbox, password,
            1143, QStringLiteral("implicit-tls"), 1025,
            QStringLiteral("starttls-required"), fingerprint));
        QTRY_COMPARE(added.size(), 1);
        QCOMPARE(added[0][2].toString(), QString());
        const auto accountId = AccountStore(path_).load().snapshot.accounts.constFirst().id;
        const auto commandsBeforeRemove = commandLog(removeLog);
        QSignalSpy removed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->RemoveAccount(requestId(), accountId));
        QTRY_COMPARE(removed.size(), 1);
        QCOMPARE(removed[0][2].toString(), QString());
        QVERIFY(AccountStore(path_).load().snapshot.accounts.isEmpty());
        QCOMPARE(vault_->size(), 0);
        QCOMPARE(commandLog(removeLog), commandsBeforeRemove);
        QVERIFY(!containsSessionMutation(commandLog(removeLog)));

        service_.reset();
        path_ = directory_.filePath(requestId() + QStringLiteral("/accounts.json"));
        const auto errorLog = companionDirectory_->filePath(QStringLiteral("bridge-error.log"));
        const auto unsupportedBridge = writeCompanionExecutable(companionDirectory_->path(),
            QStringLiteral("protonmail-bridge-core"), bridgeScript(errorLog, QByteArray("4.0.0")));
        QVERIFY(!unsupportedBridge.isEmpty());
        createService(unsupportedBridge, {});
        const int vaultCalls = vault_->calls.load();
        QSignalSpy failed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->BeginProtonBridgeEmail(requestId(), {}, mailbox, password,
            1143, QStringLiteral("implicit-tls"), 1025,
            QStringLiteral("starttls-required"), fingerprint));
        QTRY_COMPARE(failed.size(), 1);
        QCOMPARE(failed[0][2].toString(), QStringLiteral("unsupported-version"));
        QVERIFY(accounts().isEmpty());
        QCOMPARE(vault_->calls.load(), vaultCalls);

        service_.reset();
        path_ = directory_.filePath(requestId() + QStringLiteral("/accounts.json"));
        const auto cancelLog = companionDirectory_->filePath(QStringLiteral("bridge-cancel.log"));
        const auto heldBridge = writeCompanionExecutable(companionDirectory_->path(),
            QStringLiteral("protonmail-bridge-core"), bridgeScript(cancelLog, QByteArray("3.27.0"), true));
        QVERIFY(!heldBridge.isEmpty());
        createService(heldBridge, {});
        const auto operation = requestId();
        QSignalSpy cancelled(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->BeginProtonBridgeEmail(operation, {}, mailbox, password,
            1143, QStringLiteral("implicit-tls"), 1025,
            QStringLiteral("starttls-required"), fingerprint));
        QTRY_VERIFY(protonBridge_->busy());
        QVERIFY(service_->Cancel(operation));
        QTRY_COMPARE(cancelled.size(), 1);
        QCOMPARE(cancelled[0][2].toString(), QStringLiteral("cancelled"));
        QVERIFY(accounts().isEmpty());
        QCOMPARE(vault_->size(), 0);
        QVERIFY(!containsSessionMutation(commandLog(cancelLog)));
        QVERIFY(!containsSessionMutation(commandLog(errorLog)));

        service_.reset();
        path_ = directory_.filePath(requestId() + QStringLiteral("/accounts.json"));
        createService({}, {});
        QVERIFY(!service_->BeginProtonBridgeEmail(requestId(), {}, mailbox, password,
            1143, QStringLiteral("implicit-tls"), 1025,
            QStringLiteral("starttls-required"), fingerprint));
    }

    void protonDriveConnectCheckRestartDisconnectIsGrantlessAndIdentityBound() {
        const auto logPath = companionDirectory_->filePath(QStringLiteral("drive-commands.log"));
        const auto drivePath = writeCompanionExecutable(companionDirectory_->path(),
            QStringLiteral("proton-drive"), driveScript(logPath));
        QVERIFY(!drivePath.isEmpty());
        createService({}, drivePath);

        const int vaultCalls = vault_->calls.load();
        QSignalSpy connected(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->BeginProtonDriveFiles(requestId(), {}));
        QTRY_COMPARE(connected.size(), 1);
        QCOMPARE(connected[0][2].toString(), QString());
        QCOMPARE(vault_->calls.load(), vaultCalls);
        QCOMPARE(vault_->size(), 0);

        const auto saved = AccountStore(path_).load().snapshot;
        QVERIFY(validAccountSnapshot(saved));
        QCOMPARE(saved.accounts.size(), 1);
        QVERIFY(saved.grants.isEmpty());
        QCOMPARE(saved.serviceConnections.size(), 1);
        QVERIFY(saved.accounts.constFirst().primaryGrantId.isEmpty());
        const auto account = resolved(saved, 0);
        QCOMPARE(account.providerId, QStringLiteral("proton"));
        QCOMPARE(account.identity, QString::fromLatin1(protonDriveRoot));
        QVERIFY(account.companionFiles.has_value());
        QVERIFY(!account.companionEmail.has_value());
        const auto *connection = findFilesConnection(saved, account.id);
        QVERIFY(connection && connection->companion);
        QCOMPARE(connection->adapter, QStringLiteral("proton-drive-cli"));
        QVERIFY(connection->grantIds.isEmpty());
        QVERIFY(!connection->files.has_value());
        QCOMPARE(connection->companion->version, QStringLiteral("0.8.0"));
        QCOMPARE(connection->companion->sessionOwnerUid, QString::number(::geteuid()));
        QCOMPARE(connection->companion->sessionSlot, QStringLiteral("auth-session"));
        QCOMPARE(connection->companion->credentialOwner, QStringLiteral("external-companion"));
        QCOMPARE(connection->companion->resourceId, QString::fromLatin1(protonDriveRoot));

        const auto snapshotText = service_->GetSnapshot();
        QVERIFY(!snapshotText.contains(QStringLiteral("PRIVATE NAME")));
        QVERIFY(!snapshotText.contains(QStringLiteral("private@example.test")));
        QVERIFY(!snapshotText.contains(QStringLiteral("credentialGeneration")));
        const auto files = accounts().first().toObject().value(QStringLiteral("files")).toObject();
        QCOMPARE(files.value(QStringLiteral("connectionMethod")).toString(),
                 QStringLiteral("official-companion"));
        QCOMPARE(files.value(QStringLiteral("accountBinding")).toString(),
                 QStringLiteral("identity-unavailable"));
        QCOMPARE(files.value(QStringLiteral("credentialOwner")).toString(),
                 QStringLiteral("external-companion"));
        QCOMPARE(files.value(QStringLiteral("resourceId")).toString(),
                 QString::fromLatin1(protonDriveRoot));

        service_.reset();
        createService({}, drivePath);
        QCOMPARE(vault_->calls.load(), vaultCalls);
        QSignalSpy checked(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->CheckAccount(requestId(), account.id));
        QTRY_COMPARE(checked.size(), 1);
        QCOMPARE(checked[0][2].toString(), QString());
        QCOMPARE(vault_->calls.load(), vaultCalls);
        const auto checkedSnapshot = AccountStore(path_).load().snapshot;
        QVERIFY(validAccountSnapshot(checkedSnapshot));
        QCOMPARE(checkedSnapshot.accounts.constFirst().id, saved.accounts.constFirst().id);
        QCOMPARE(checkedSnapshot.accounts.constFirst().identity,
                 saved.accounts.constFirst().identity);
        QVERIFY(checkedSnapshot.grants.isEmpty());
        QCOMPARE(findFilesConnection(checkedSnapshot, account.id)->companion,
                 findFilesConnection(saved, account.id)->companion);

        const auto loggedOutLog = companionDirectory_->filePath(QStringLiteral("drive-logged-out.log"));
        const auto loggedOutDrive = writeCompanionExecutable(companionDirectory_->path(),
            QStringLiteral("proton-drive"), driveScript(loggedOutLog, protonDriveRoot, true));
        QVERIFY(!loggedOutDrive.isEmpty());
        service_.reset();
        createService({}, loggedOutDrive);
        QSignalSpy unavailable(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->CheckFiles(requestId(), account.id));
        QTRY_COMPARE(unavailable.size(), 1);
        QCOMPARE(unavailable[0][2].toString(), QStringLiteral("session-not-connected"));
        QCOMPARE(AccountStore(path_).load().snapshot, checkedSnapshot);
        QCOMPARE(vault_->calls.load(), vaultCalls);

        const auto mismatchLog = companionDirectory_->filePath(QStringLiteral("drive-mismatch.log"));
        const QByteArray otherRoot = "ABCDEFGHIJKLMNOPQRSTUV~abcdefghijklmnopqrstuW";
        const auto mismatchDrive = writeCompanionExecutable(companionDirectory_->path(),
            QStringLiteral("proton-drive"), driveScript(mismatchLog, otherRoot));
        QVERIFY(!mismatchDrive.isEmpty());
        service_.reset();
        createService({}, mismatchDrive);
        QSignalSpy mismatched(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->BeginProtonDriveFiles(requestId(), account.id));
        QTRY_COMPARE(mismatched.size(), 1);
        QCOMPARE(mismatched[0][2].toString(), QStringLiteral("identity-mismatch"));
        QCOMPARE(AccountStore(path_).load().snapshot, checkedSnapshot);
        QCOMPARE(vault_->calls.load(), vaultCalls);

        service_.reset();
        createService({}, drivePath);
        QSignalSpy disconnected(service_.get(), &AccountsService::operationCompleted);
        const auto commandsBeforeDisconnect = commandLog(logPath);
        QVERIFY(service_->DisconnectFiles(requestId(), account.id));
        QTRY_COMPARE(disconnected.size(), 1);
        QCOMPARE(disconnected[0][2].toString(), QString());
        QVERIFY(AccountStore(path_).load().snapshot.accounts.isEmpty());
        QCOMPARE(vault_->calls.load(), vaultCalls);
        QCOMPARE(commandLog(logPath), commandsBeforeDisconnect);

        for (const auto &commands : {commandLog(logPath), commandLog(loggedOutLog), commandLog(mismatchLog)}) {
            QVERIFY(!containsSessionMutation(commands));
            for (const auto &command : commands)
                QVERIFY(command == QStringLiteral("version")
                    || command == QStringLiteral("filesystem info /my-files --json"));
        }
    }

    void protonDriveRemoveCancelAndErrorsNeverTouchVaultOrCompanionCredentials() {
        const auto removeLog = companionDirectory_->filePath(QStringLiteral("drive-remove.log"));
        const auto removeDrive = writeCompanionExecutable(companionDirectory_->path(),
            QStringLiteral("proton-drive"), driveScript(removeLog));
        QVERIFY(!removeDrive.isEmpty());
        createService({}, removeDrive);
        const int vaultCalls = vault_->calls.load();
        QSignalSpy added(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->BeginProtonDriveFiles(requestId(), {}));
        QTRY_COMPARE(added.size(), 1);
        QCOMPARE(added[0][2].toString(), QString());
        QCOMPARE(vault_->calls.load(), vaultCalls);
        const auto accountId = AccountStore(path_).load().snapshot.accounts.constFirst().id;
        const auto commandsBeforeRemove = commandLog(removeLog);
        QSignalSpy removed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->RemoveAccount(requestId(), accountId));
        QTRY_COMPARE(removed.size(), 1);
        QCOMPARE(removed[0][2].toString(), QString());
        QVERIFY(AccountStore(path_).load().snapshot.accounts.isEmpty());
        QCOMPARE(vault_->calls.load(), vaultCalls);
        QCOMPARE(vault_->size(), 0);
        QCOMPARE(commandLog(removeLog), commandsBeforeRemove);

        service_.reset();
        path_ = directory_.filePath(requestId() + QStringLiteral("/accounts.json"));
        const auto loggedOutLog = companionDirectory_->filePath(QStringLiteral("drive-error.log"));
        const auto loggedOutDrive = writeCompanionExecutable(companionDirectory_->path(),
            QStringLiteral("proton-drive"), driveScript(loggedOutLog, protonDriveRoot, true));
        QVERIFY(!loggedOutDrive.isEmpty());
        createService({}, loggedOutDrive);
        QSignalSpy failed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->BeginProtonDriveFiles(requestId(), {}));
        QTRY_COMPARE(failed.size(), 1);
        QCOMPARE(failed[0][2].toString(), QStringLiteral("session-not-connected"));
        QVERIFY(accounts().isEmpty());
        QCOMPARE(vault_->calls.load(), vaultCalls);

        service_.reset();
        path_ = directory_.filePath(requestId() + QStringLiteral("/accounts.json"));
        const auto cancelLog = companionDirectory_->filePath(QStringLiteral("drive-cancel.log"));
        const auto heldDrive = writeCompanionExecutable(companionDirectory_->path(),
            QStringLiteral("proton-drive"), driveScript(cancelLog, protonDriveRoot, false, true));
        QVERIFY(!heldDrive.isEmpty());
        createService({}, heldDrive);
        const auto operation = requestId();
        QSignalSpy cancelled(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->BeginProtonDriveFiles(operation, {}));
        QTRY_VERIFY(protonDrive_->busy());
        QVERIFY(service_->Cancel(operation));
        QTRY_COMPARE(cancelled.size(), 1);
        QCOMPARE(cancelled[0][2].toString(), QStringLiteral("cancelled"));
        QVERIFY(accounts().isEmpty());
        QCOMPARE(vault_->calls.load(), vaultCalls);
        QCOMPARE(vault_->size(), 0);
        QVERIFY(!containsSessionMutation(commandLog(removeLog)));
        QVERIFY(!containsSessionMutation(commandLog(loggedOutLog)));
        QVERIFY(!containsSessionMutation(commandLog(cancelLog)));

        service_.reset();
        path_ = directory_.filePath(requestId() + QStringLiteral("/accounts.json"));
        createService({}, {});
        QVERIFY(!service_->BeginProtonDriveFiles(requestId(), {}));
        QCOMPARE(vault_->calls.load(), vaultCalls);
    }

    void experimentalICloudDriveAttachCheckRetainedReconnectAndForgetStayIsolated() {
        addCalendar(QStringLiteral("icloud"));
        const auto before = AccountStore(path_).load().snapshot;
        const auto account = resolved(before, 0);
        const auto primaryGrantId = before.accounts.constFirst().primaryGrantId;
        const auto primaryReference = findGrant(before, primaryGrantId)->credential;
        const auto calendarBefore = *findCalendarConnection(before, account.id);
        const auto rclonePath = writeCompanionExecutable(companionDirectory_->path(),
            QStringLiteral("rclone"), QByteArrayLiteral("while :; do /usr/bin/sleep 1; done\n"));
        QVERIFY(!rclonePath.isEmpty());
        createService({}, {}, rclonePath);
        const auto available = QJsonDocument::fromJson(service_->GetSnapshot().toUtf8()).object();
        QCOMPARE(available.value(QStringLiteral("serviceModelVersion")).toInt(), 6);
        QVERIFY(available.value(QStringLiteral("icloudDriveAvailable")).toBool());

        const QString appleAccount = QStringLiteral("calendar-login@example.test");
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QSignalSpy challenge(service_.get(), &AccountsService::icloudDriveChallengeRequested);
        QSignalSpy adapterFailures(icloudDrive_.get(), &ICloudDriveAdapter::failed);
        const auto connectId = requestId();
        QVERIFY(service_->BeginICloudDriveFiles(connectId, account.id, appleAccount,
            QStringLiteral("sentinel-primary-password"), false));
        QTRY_VERIFY(icloudDrive_->busy());
        icloudDrive_->cancel();
        emit icloudDrive_->challengeRequested(
            {ICloudDriveChallengeKind::TwoFactor, true});
        QCOMPARE(challenge.size(), 1);
        QCOMPARE(challenge.constFirst().at(0).toString(), QStringLiteral("local"));
        QCOMPARE(challenge.constFirst().at(1).toString(), connectId);
        QCOMPARE(challenge.constFirst().at(2).toString(), QStringLiteral("two-factor"));
        QCOMPARE(challenge.constFirst().at(3).toString(), QStringLiteral("sms-available"));
        QVERIFY(!service_->SubmitICloudDriveChallenge(QStringLiteral("wrong-request"),
            QStringLiteral("123456")));
        QVERIFY(service_->SubmitICloudDriveChallenge(connectId, QStringLiteral("sms")));
        emit icloudDrive_->challengeRequested({ICloudDriveChallengeKind::Sms, false});
        QCOMPARE(challenge.size(), 2);
        QCOMPARE(challenge.at(1).at(2).toString(), QStringLiteral("sms"));
        QVERIFY(service_->SubmitICloudDriveChallenge(connectId, QStringLiteral("123456")));
        emit icloudDrive_->completed(icloudResult(appleAccount, QByteArrayLiteral("session-one")));
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed.constFirst().at(2).toString(), QString());

        auto attached = AccountStore(path_).load().snapshot;
        QVERIFY(validAccountSnapshot(attached));
        QCOMPARE(attached.accounts.size(), 1);
        QCOMPARE(attached.accounts.constFirst().primaryGrantId, primaryGrantId);
        QCOMPARE(*findCalendarConnection(attached, account.id), calendarBefore);
        const auto *attachedFiles = findFilesConnection(attached, account.id);
        QVERIFY(attachedFiles && attachedFiles->experimental);
        QCOMPARE(attachedFiles->adapter, QStringLiteral("rclone-icloud-drive"));
        const auto publicResourceId = attachedFiles->experimental->resourceId;
        static const QRegularExpression opaqueResource(QStringLiteral("\\A[0-9a-f]{64}\\z"));
        QVERIFY(opaqueResource.match(publicResourceId).hasMatch());
        QVERIFY(publicResourceId != icloudBinding(appleAccount));
        QCOMPARE(attachedFiles->experimental->retentionMode, QStringLiteral("session-only"));
        QVERIFY(!attachedFiles->experimental->retainedPasswordGeneration);
        QCOMPARE(attachedFiles->experimental->authorizedOperations,
            QStringList{QStringLiteral("drive-service-validation")});
        QCOMPARE(attachedFiles->experimental->accountBinding,
            QStringLiteral("apple-account-verified"));
        QCOMPARE(attachedFiles->grantIds.size(), 1);
        const auto firstDriveReference = findGrant(attached,
            attachedFiles->grantIds.constFirst())->credential;
        {
            QMutexLocker lock(&vault_->mutex);
            const auto stored = vault_->items.value(FakeVault::key(firstDriveReference));
            QCOMPARE(stored.providerId, QStringLiteral("icloud-drive-session"));
            QCOMPARE(stored.loginName, appleAccount);
            QVERIFY(stored.password.isEmpty());
            QCOMPARE(stored.rootBinding, icloudBinding(appleAccount));
            QVERIFY(stored.sessionState.contains("session-one"));
            QVERIFY(!stored.sessionState.contains("password"));
            QVERIFY(!stored.sessionState.contains("_auth_session"));
            QVERIFY(vault_->items.contains(FakeVault::key(primaryReference)));
        }
        const auto publicState = service_->GetSnapshot();
        QVERIFY(!publicState.contains(QStringLiteral("sentinel-primary-password")));
        QVERIFY(!publicState.contains(QStringLiteral("session-one")));
        QVERIFY(!publicState.contains(QStringLiteral("retainedPasswordGeneration")));
        QVERIFY(!publicState.contains(icloudBinding(appleAccount)));
        const auto attachedRow = accounts().first().toObject();
        QCOMPARE(attachedRow.value(QStringLiteral("calendar")).toObject()
            .value(QStringLiteral("principal")).toString(), calendarBefore.calendar->principalUrl);
        const auto projectedFiles = attachedRow.value(QStringLiteral("files")).toObject();
        QCOMPARE(projectedFiles.value(QStringLiteral("connectionMethod")).toString(),
            QStringLiteral("experimental-adapter"));
        QCOMPARE(projectedFiles.value(QStringLiteral("authorizedOperations")).toArray(),
            QJsonArray{QStringLiteral("drive-service-validation")});
        QCOMPARE(projectedFiles.value(QStringLiteral("accountBinding")).toString(),
            QStringLiteral("apple-account-verified"));
        QCOMPARE(attachedRow.value(QStringLiteral("services")).toObject()
            .value(QStringLiteral("files")).toObject()
            .value(QStringLiteral("implementation")).toString(), QStringLiteral("experimental"));

        const auto retainId = requestId();
        QVERIFY(service_->BeginICloudDriveFiles(retainId, account.id, appleAccount,
            QStringLiteral("sentinel-retained-primary"), true));
        QTRY_VERIFY(icloudDrive_->busy());
        icloudDrive_->cancel();
        emit icloudDrive_->completed(icloudResult(appleAccount, QByteArrayLiteral("session-two")));
        QTRY_COMPARE(completed.size(), 2);
        attached = AccountStore(path_).load().snapshot;
        const auto *retainedFiles = findFilesConnection(attached, account.id);
        QCOMPARE(retainedFiles->experimental->resourceId, publicResourceId);
        QCOMPARE(retainedFiles->experimental->retentionMode,
                 QStringLiteral("primary-password-retained"));
        QVERIFY(retainedFiles->experimental->retainedPasswordGeneration);
        const auto retainedReference = findGrant(attached,
            retainedFiles->grantIds.constFirst())->credential;
        const CredentialReference retainedPasswordReference{account.id,
            *retainedFiles->experimental->retainedPasswordGeneration};
        QVERIFY(retainedReference != firstDriveReference);
        {
            QMutexLocker lock(&vault_->mutex);
            const auto session = vault_->items.value(FakeVault::key(retainedReference));
            QCOMPARE(session.providerId, QStringLiteral("icloud-drive-session"));
            QVERIFY(session.password.isEmpty());
            const auto password = vault_->items.value(
                FakeVault::key(retainedPasswordReference));
            QCOMPARE(password.providerId,
                     QStringLiteral("icloud-drive-reconnect-password"));
            QCOMPARE(password.password,
                     QByteArrayLiteral("sentinel-retained-primary"));
            QVERIFY(password.sessionState.isEmpty());
            QCOMPARE(vault_->removalCounts.value(FakeVault::key(firstDriveReference)), 1);
        }

        vault_->lastReadAllowedPrompt = false;
        {
            QMutexLocker lock(&vault_->mutex);
            vault_->reads.clear();
        }
        const auto retainedReconnectId = requestId();
        QVERIFY(service_->BeginICloudDriveFiles(retainedReconnectId, account.id, appleAccount,
            QString(), true));
        QTRY_VERIFY(icloudDrive_->busy() || completed.size() >= 3);
        const auto reconnectFailure = completed.size() >= 3
            ? completed.at(2).at(2).toString() : QStringLiteral("adapter did not start");
        const auto adapterFailure = adapterFailures.isEmpty() ? QString()
            : QString::number(int(qvariant_cast<ICloudDriveError>(adapterFailures.last().at(0))));
        QVERIFY2(icloudDrive_->busy(), qPrintable(reconnectFailure + u'/' + adapterFailure));
        QVERIFY(vault_->lastReadAllowedPrompt.load());
        icloudDrive_->cancel();
        emit icloudDrive_->completed(icloudResult(appleAccount, QByteArrayLiteral("session-three")));
        QTRY_COMPARE(completed.size(), 3);
        attached = AccountStore(path_).load().snapshot;
        const auto *reconnectedFiles = findFilesConnection(attached, account.id);
        QCOMPARE(reconnectedFiles->experimental->resourceId, publicResourceId);
        const auto reconnectedReference = findGrant(attached,
            reconnectedFiles->grantIds.constFirst())->credential;
        QVERIFY(reconnectedFiles->experimental->retainedPasswordGeneration);
        const CredentialReference reconnectedPasswordReference{account.id,
            *reconnectedFiles->experimental->retainedPasswordGeneration};
        QVERIFY(reconnectedReference != retainedReference);
        QVERIFY(reconnectedPasswordReference != retainedPasswordReference);
        {
            QMutexLocker lock(&vault_->mutex);
            QCOMPARE(vault_->reads,
                (QList<QPair<CredentialReference, bool>>{{primaryReference, true},
                    {retainedPasswordReference, true}}));
            QVERIFY(vault_->items.value(FakeVault::key(reconnectedReference)).password.isEmpty());
            QCOMPARE(vault_->items.value(FakeVault::key(reconnectedReference)).providerId,
                QStringLiteral("icloud-drive-session"));
            QCOMPARE(vault_->items.value(FakeVault::key(reconnectedPasswordReference)).password,
                QByteArrayLiteral("sentinel-retained-primary"));
            QCOMPARE(vault_->items.value(FakeVault::key(reconnectedPasswordReference)).providerId,
                QStringLiteral("icloud-drive-reconnect-password"));
            QCOMPARE(vault_->removalCounts.value(FakeVault::key(retainedReference)), 1);
            QCOMPARE(vault_->removalCounts.value(FakeVault::key(retainedPasswordReference)), 1);
        }

        // Health checks operate only on the passwordless session reference.
        // A failed check preserves both retained credentials and every other
        // service; a successful check rotates only the session generation.
        const auto retainedBeforeFailure = attached;
        QHash<QString, Credential> retainedCredentialsBeforeFailure;
        {
            QMutexLocker lock(&vault_->mutex);
            retainedCredentialsBeforeFailure = vault_->items;
            vault_->reads.clear();
        }
        QVERIFY(service_->CheckFiles(requestId(), account.id));
        QTRY_VERIFY(icloudDrive_->busy());
        icloudDrive_->cancel();
        emit icloudDrive_->failed(ICloudDriveError::AuthenticationFailed);
        QTRY_COMPARE(completed.size(), 4);
        QCOMPARE(AccountStore(path_).load().snapshot, retainedBeforeFailure);
        {
            QMutexLocker lock(&vault_->mutex);
            QCOMPARE(vault_->reads,
                (QList<QPair<CredentialReference, bool>>{{reconnectedReference, false}}));
            QCOMPARE(vault_->items, retainedCredentialsBeforeFailure);
        }

        {
            QMutexLocker lock(&vault_->mutex);
            vault_->reads.clear();
        }
        QVERIFY(service_->CheckFiles(requestId(), account.id));
        QTRY_VERIFY(icloudDrive_->busy());
        icloudDrive_->cancel();
        emit icloudDrive_->completed(
            icloudResult(appleAccount, QByteArrayLiteral("session-retained-check")));
        QTRY_COMPARE(completed.size(), 5);
        attached = AccountStore(path_).load().snapshot;
        const auto *checkedRetainedFiles = findFilesConnection(attached, account.id);
        QVERIFY(checkedRetainedFiles->experimental->retainedPasswordGeneration);
        QCOMPARE(*checkedRetainedFiles->experimental->retainedPasswordGeneration,
                 reconnectedPasswordReference.generation);
        const auto checkedRetainedReference = findGrant(attached,
            checkedRetainedFiles->grantIds.constFirst())->credential;
        QVERIFY(checkedRetainedReference != reconnectedReference);
        {
            QMutexLocker lock(&vault_->mutex);
            QCOMPARE(vault_->reads,
                (QList<QPair<CredentialReference, bool>>{{reconnectedReference, false}}));
            QVERIFY(vault_->items.contains(FakeVault::key(reconnectedPasswordReference)));
            QCOMPARE(vault_->items.value(FakeVault::key(reconnectedPasswordReference)).password,
                     QByteArrayLiteral("sentinel-retained-primary"));
            QCOMPARE(vault_->removalCounts.value(FakeVault::key(reconnectedReference)), 1);
            QCOMPARE(vault_->removalCounts.value(FakeVault::key(reconnectedPasswordReference)), 0);
        }

        // An explicit reconnect may consume the previously retained password
        // while simultaneously opting back out of retention. The replacement
        // keeps only the passwordless session, and the old retained generation
        // is removed after the registry commit.
        vault_->lastReadAllowedPrompt = false;
        {
            QMutexLocker lock(&vault_->mutex);
            vault_->reads.clear();
        }
        const auto sessionOnlyReconnectId = requestId();
        QVERIFY(service_->BeginICloudDriveFiles(sessionOnlyReconnectId, account.id,
            appleAccount, QString(), false));
        QTRY_VERIFY(icloudDrive_->busy() || completed.size() >= 6);
        const auto sessionOnlyReconnectFailure = completed.size() >= 6
            ? completed.at(5).at(2).toString() : QStringLiteral("adapter did not start");
        QVERIFY2(icloudDrive_->busy(), qPrintable(sessionOnlyReconnectFailure));
        QVERIFY(vault_->lastReadAllowedPrompt.load());
        icloudDrive_->cancel();
        emit icloudDrive_->completed(
            icloudResult(appleAccount, QByteArrayLiteral("session-session-only")));
        QTRY_COMPARE(completed.size(), 6);
        attached = AccountStore(path_).load().snapshot;
        const auto *sessionOnlyFiles = findFilesConnection(attached, account.id);
        QCOMPARE(sessionOnlyFiles->experimental->resourceId, publicResourceId);
        QCOMPARE(sessionOnlyFiles->experimental->retentionMode, QStringLiteral("session-only"));
        QVERIFY(!sessionOnlyFiles->experimental->retainedPasswordGeneration);
        const auto sessionOnlyReference = findGrant(attached,
            sessionOnlyFiles->grantIds.constFirst())->credential;
        QVERIFY(sessionOnlyReference != reconnectedReference);
        {
            QMutexLocker lock(&vault_->mutex);
            QCOMPARE(vault_->reads,
                (QList<QPair<CredentialReference, bool>>{{primaryReference, true},
                    {reconnectedPasswordReference, true}}));
            const auto stored = vault_->items.value(FakeVault::key(sessionOnlyReference));
            QVERIFY(stored.password.isEmpty());
            QCOMPARE(stored.providerId, QStringLiteral("icloud-drive-session"));
            QVERIFY(stored.sessionState.contains("session-session-only"));
            QVERIFY(!stored.sessionState.contains("password"));
            QVERIFY(!stored.sessionState.contains("_auth_session"));
            QVERIFY(!vault_->items.contains(FakeVault::key(checkedRetainedReference)));
            QVERIFY(!vault_->items.contains(FakeVault::key(reconnectedPasswordReference)));
            QCOMPARE(vault_->removalCounts.value(FakeVault::key(checkedRetainedReference)), 1);
            QCOMPARE(vault_->removalCounts.value(FakeVault::key(reconnectedPasswordReference)), 1);
        }

        const auto beforeFailure = AccountStore(path_).load().snapshot;
        const auto accountStatusBefore = accounts().first().toObject()
            .value(QStringLiteral("status")).toString();
        vault_->lastReadAllowedPrompt = true;
        QVERIFY(service_->CheckFiles(requestId(), account.id));
        QTRY_VERIFY(!vault_->lastReadAllowedPrompt.load());
        QTRY_VERIFY(icloudDrive_->busy());
        icloudDrive_->cancel();
        emit icloudDrive_->failed(ICloudDriveError::AuthenticationFailed);
        QTRY_COMPARE(completed.size(), 7);
        QCOMPARE(completed.at(6).at(2).toString(), QStringLiteral("authentication-rejected"));
        QCOMPARE(AccountStore(path_).load().snapshot, beforeFailure);
        const auto failureRow = accounts().first().toObject();
        QCOMPARE(failureRow.value(QStringLiteral("status")).toString(), accountStatusBefore);
        QCOMPARE(failureRow.value(QStringLiteral("services")).toObject()
            .value(QStringLiteral("files")).toObject()
            .value(QStringLiteral("connectionErrorCode")).toString(),
            QStringLiteral("authentication-rejected"));
        QVERIFY(!failureRow.value(QStringLiteral("calendar")).isNull());

        vault_->lastReadAllowedPrompt = true;
        QVERIFY(service_->CheckFiles(requestId(), account.id));
        QTRY_VERIFY(!vault_->lastReadAllowedPrompt.load());
        QTRY_VERIFY(icloudDrive_->busy());
        icloudDrive_->cancel();
        emit icloudDrive_->completed(icloudResult(appleAccount, QByteArrayLiteral("session-four")));
        QTRY_COMPARE(completed.size(), 8);
        const auto checked = AccountStore(path_).load().snapshot;
        const auto *checkedFiles = findFilesConnection(checked, account.id);
        QCOMPARE(checkedFiles->experimental->resourceId, publicResourceId);
        const auto checkedReference = findGrant(checked,
            checkedFiles->grantIds.constFirst())->credential;
        QVERIFY(checkedReference != sessionOnlyReference);
        {
            QMutexLocker lock(&vault_->mutex);
            QCOMPARE(vault_->removalCounts.value(FakeVault::key(sessionOnlyReference)), 1);
            QCOMPARE(vault_->items.size(), 2);
        }
        QCOMPARE(*findCalendarConnection(checked, account.id), calendarBefore);

        QVERIFY(service_->DisconnectFiles(requestId(), account.id));
        QTRY_COMPARE(completed.size(), 9);
        const auto forgotten = AccountStore(path_).load().snapshot;
        QVERIFY(validAccountSnapshot(forgotten));
        QCOMPARE(forgotten.accounts.size(), 1);
        QVERIFY(findCalendarConnection(forgotten, account.id));
        QVERIFY(!findFilesConnection(forgotten, account.id));
        QCOMPARE(forgotten.accounts.constFirst().primaryGrantId, primaryGrantId);
        {
            QMutexLocker lock(&vault_->mutex);
            QCOMPARE(vault_->items.size(), 1);
            QVERIFY(vault_->items.contains(FakeVault::key(primaryReference)));
            QVERIFY(!vault_->items.contains(FakeVault::key(checkedReference)));
            QCOMPARE(vault_->removalCounts.value(FakeVault::key(checkedReference)), 1);
        }
    }

    void experimentalICloudDriveSplitStagingFailureRemovesBothNewItems() {
        addCalendar(QStringLiteral("icloud"));
        const auto before = AccountStore(path_).load().snapshot;
        QHash<QString, Credential> credentialsBefore;
        {
            QMutexLocker lock(&vault_->mutex);
            credentialsBefore = vault_->items;
        }
        const auto account = resolved(before, 0);
        const auto rclonePath = writeCompanionExecutable(companionDirectory_->path(),
            QStringLiteral("rclone"), QByteArrayLiteral("while :; do /usr/bin/sleep 1; done\n"));
        QVERIFY(!rclonePath.isEmpty());
        createService({}, {}, rclonePath);
        vault_->failWriteAt = vault_->writes.load() + 2;
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->BeginICloudDriveFiles(requestId(), account.id,
            QStringLiteral("calendar-login@example.test"),
            QStringLiteral("retained-password-sentinel"), true));
        QTRY_VERIFY(icloudDrive_->busy());
        icloudDrive_->cancel();
        emit icloudDrive_->completed(icloudResult(
            QStringLiteral("calendar-login@example.test"), QByteArrayLiteral("new-session")));
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed.constFirst().at(2).toString(), QStringLiteral("vault-error"));
        QCOMPARE(AccountStore(path_).load().snapshot, before);
        {
            QMutexLocker lock(&vault_->mutex);
            QCOMPARE(vault_->items, credentialsBefore);
            QCOMPARE(vault_->removalCounts.size(), 2);
            for (auto count : vault_->removalCounts) QCOMPARE(count, 1);
        }
    }

    void experimentalICloudDriveDisconnectCleansSessionAndReconnectPassword() {
        addCalendar(QStringLiteral("icloud"));
        const auto before = AccountStore(path_).load().snapshot;
        const auto account = resolved(before, 0);
        const auto primaryReference = findGrant(before,
            before.accounts.constFirst().primaryGrantId)->credential;
        const auto rclonePath = writeCompanionExecutable(companionDirectory_->path(),
            QStringLiteral("rclone"), QByteArrayLiteral("while :; do /usr/bin/sleep 1; done\n"));
        QVERIFY(!rclonePath.isEmpty());
        createService({}, {}, rclonePath);
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->BeginICloudDriveFiles(requestId(), account.id,
            QStringLiteral("calendar-login@example.test"),
            QStringLiteral("retained-password-sentinel"), true));
        QTRY_VERIFY(icloudDrive_->busy());
        icloudDrive_->cancel();
        emit icloudDrive_->completed(icloudResult(
            QStringLiteral("calendar-login@example.test"), QByteArrayLiteral("new-session")));
        QTRY_COMPARE(completed.size(), 1);
        const auto attached = AccountStore(path_).load().snapshot;
        const auto *files = findFilesConnection(attached, account.id);
        QVERIFY(files && files->experimental
            && files->experimental->retainedPasswordGeneration);
        const auto sessionReference = findGrant(attached,
            files->grantIds.constFirst())->credential;
        const CredentialReference passwordReference{account.id,
            *files->experimental->retainedPasswordGeneration};

        QVERIFY(service_->DisconnectFiles(requestId(), account.id));
        QTRY_COMPARE(completed.size(), 2);
        const auto disconnected = AccountStore(path_).load().snapshot;
        QVERIFY(findCalendarConnection(disconnected, account.id));
        QVERIFY(!findFilesConnection(disconnected, account.id));
        {
            QMutexLocker lock(&vault_->mutex);
            QCOMPARE(vault_->items.size(), 1);
            QVERIFY(vault_->items.contains(FakeVault::key(primaryReference)));
            QCOMPARE(vault_->removalCounts.value(FakeVault::key(sessionReference)), 1);
            QCOMPARE(vault_->removalCounts.value(FakeVault::key(passwordReference)), 1);
        }
    }

    void experimentalICloudDriveBlocksRemovingTheOnlyIdentityService() {
        addICloudMail();
        const auto mailOnly = AccountStore(path_).load().snapshot;
        const auto account = resolved(mailOnly, 0);
        const auto rclonePath = writeCompanionExecutable(companionDirectory_->path(),
            QStringLiteral("rclone"), QByteArrayLiteral("while :; do /usr/bin/sleep 1; done\n"));
        QVERIFY(!rclonePath.isEmpty());
        createService({}, {}, rclonePath);

        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->BeginICloudDriveFiles(requestId(), account.id,
            QStringLiteral("calendar-login@example.test"),
            QStringLiteral("sentinel-primary-password"), true));
        QTRY_VERIFY(icloudDrive_->busy());
        icloudDrive_->cancel();
        emit icloudDrive_->completed(icloudResult(
            QStringLiteral("calendar-login@example.test"), QByteArrayLiteral("stable-session")));
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed.constFirst().at(2).toString(), QString());

        const auto beforeDisconnect = AccountStore(path_).load().snapshot;
        QHash<QString, Credential> credentialsBefore;
        QHash<QString, int> removalsBefore;
        {
            QMutexLocker lock(&vault_->mutex);
            credentialsBefore = vault_->items;
            removalsBefore = vault_->removalCounts;
        }
        QVERIFY(findEmailConnection(beforeDisconnect, account.id));
        QVERIFY(findFilesConnection(beforeDisconnect, account.id));

        QVERIFY(!service_->DisconnectEmail(requestId(), account.id));
        QCOMPARE(completed.size(), 1);
        QCOMPARE(AccountStore(path_).load().snapshot, beforeDisconnect);
        {
            QMutexLocker lock(&vault_->mutex);
            QCOMPARE(vault_->items, credentialsBefore);
            QCOMPARE(vault_->removalCounts, removalsBefore);
        }

        QVERIFY(service_->DisconnectFiles(requestId(), account.id));
        QTRY_COMPARE(completed.size(), 2);
        QCOMPARE(completed.at(1).at(2).toString(), QString());
        const auto filesDisconnected = AccountStore(path_).load().snapshot;
        QVERIFY(findEmailConnection(filesDisconnected, account.id));
        QVERIFY(!findFilesConnection(filesDisconnected, account.id));
    }

    void experimentalICloudDrivePrimaryDisconnectRejectsUnverifiedReplacement() {
        addCalendar(QStringLiteral("icloud"));
        auto saved = AccountStore(path_).load().snapshot;
        const auto account = resolved(saved, 0);
        addICloudMail(account.id);
        saved = AccountStore(path_).load().snapshot;
        const auto *calendar = findCalendarConnection(saved, account.id);
        QVERIFY(calendar && calendar->grantIds.size() == 1);
        const auto calendarReference = findGrant(saved,
            calendar->grantIds.constFirst())->credential;
        const auto *email = findEmailConnection(saved, account.id);
        QVERIFY(email && !email->grantIds.isEmpty());
        const auto emailPrimaryGrantId = email->grantIds.constFirst();
        auto *seededAccount = findAccount(saved, account.id);
        QVERIFY(seededAccount);
        seededAccount->primaryGrantId = emailPrimaryGrantId;
        seededAccount->server.clear();
        seededAccount->identity = email->email->incoming.loginName;
        seededAccount->lastCheckedUtc = email->lastCheckedUtc;
        QVERIFY(validAccountSnapshot(saved));
        QCOMPARE(AccountStore(path_).save(saved), StoreStatus::Ready);
        {
            QMutexLocker lock(&vault_->mutex);
            auto replacement = vault_->items.value(FakeVault::key(calendarReference));
            replacement.loginName = QStringLiteral("different-calendar@example.test");
            vault_->items.insert(FakeVault::key(calendarReference), replacement);
        }

        const auto rclonePath = writeCompanionExecutable(companionDirectory_->path(),
            QStringLiteral("rclone"), QByteArrayLiteral("while :; do /usr/bin/sleep 1; done\n"));
        QVERIFY(!rclonePath.isEmpty());
        createService({}, {}, rclonePath);
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->BeginICloudDriveFiles(requestId(), account.id,
            QStringLiteral("calendar-login@example.test"),
            QStringLiteral("sentinel-primary-password"), false));
        QTRY_VERIFY(icloudDrive_->busy());
        icloudDrive_->cancel();
        emit icloudDrive_->completed(icloudResult(
            QStringLiteral("calendar-login@example.test"), QByteArrayLiteral("stable-session")));
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed.constFirst().at(2).toString(), QString());

        const auto beforeDisconnect = AccountStore(path_).load().snapshot;
        QHash<QString, Credential> credentialsBefore;
        QHash<QString, int> removalsBefore;
        {
            QMutexLocker lock(&vault_->mutex);
            credentialsBefore = vault_->items;
            removalsBefore = vault_->removalCounts;
        }
        const auto vaultCalls = vault_->calls.load();

        QVERIFY(!service_->DisconnectEmail(requestId(), account.id));
        QCOMPARE(completed.size(), 1);
        QCOMPARE(vault_->calls.load(), vaultCalls);
        QCOMPARE(AccountStore(path_).load().snapshot, beforeDisconnect);
        {
            QMutexLocker lock(&vault_->mutex);
            QCOMPARE(vault_->items, credentialsBefore);
            QCOMPARE(vault_->removalCounts, removalsBefore);
        }

    }

    void experimentalICloudDriveAmbiguousCommitKeepsBothLiveSplitItems() {
        addCalendar(QStringLiteral("icloud"));
        const auto before = AccountStore(path_).load().snapshot;
        const auto account = resolved(before, 0);
        const auto rclonePath = writeCompanionExecutable(companionDirectory_->path(),
            QStringLiteral("rclone"), QByteArrayLiteral("while :; do /usr/bin/sleep 1; done\n"));
        QVERIFY(!rclonePath.isEmpty());
        createService({}, {}, rclonePath);
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->BeginICloudDriveFiles(requestId(), account.id,
            QStringLiteral("calendar-login@example.test"),
            QStringLiteral("retained-password-sentinel"), true));
        QTRY_VERIFY(icloudDrive_->busy());
        icloudDrive_->cancel();
        vault_->writing = false;
        vault_->holdWrite = true;
        emit icloudDrive_->completed(icloudResult(
            QStringLiteral("calendar-login@example.test"), QByteArrayLiteral("new-session")));
        QTRY_VERIFY(vault_->writing.load());
        const auto staged = AccountStore(path_).load().snapshot;
        QCOMPARE(staged.accounts, before.accounts);
        QCOMPARE(staged.grants, before.grants);
        QCOMPARE(staged.serviceConnections, before.serviceConnections);
        QCOMPARE(staged.consumerBindings, before.consumerBindings);
        QCOMPARE(staged.cleanupRecords.size(), 2);

        failNextDirectorySync = true;
        vault_->holdWrite = false;
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed.constFirst().at(2).toString(), QStringLiteral("storage-error"));
        QCOMPARE(injectedDirectoryFailures.load(), 1);
        const auto visible = AccountStore(path_).load();
        QCOMPARE(visible.status, StoreStatus::Ready);
        QVERIFY(validAccountSnapshot(visible.snapshot));
        const auto *files = findFilesConnection(visible.snapshot, account.id);
        QVERIFY(files && files->experimental
            && files->experimental->retainedPasswordGeneration);
        const auto sessionReference = findGrant(visible.snapshot,
            files->grantIds.constFirst())->credential;
        const CredentialReference passwordReference{account.id,
            *files->experimental->retainedPasswordGeneration};
        {
            QMutexLocker lock(&vault_->mutex);
            QCOMPARE(vault_->items.value(FakeVault::key(sessionReference)).providerId,
                     QStringLiteral("icloud-drive-session"));
            QCOMPARE(vault_->items.value(FakeVault::key(passwordReference)).providerId,
                     QStringLiteral("icloud-drive-reconnect-password"));
            QCOMPARE(vault_->items.value(FakeVault::key(passwordReference)).password,
                     QByteArrayLiteral("retained-password-sentinel"));
        }
    }

    void experimentalICloudDriveRejectsPrimaryMailIdentityChangeBeforeAdmission() {
        addICloudMail();
        const auto account = resolved(AccountStore(path_).load().snapshot, 0);
        const auto rclonePath = writeCompanionExecutable(companionDirectory_->path(),
            QStringLiteral("rclone"), QByteArrayLiteral("while :; do /usr/bin/sleep 1; done\n"));
        QVERIFY(!rclonePath.isEmpty());
        createService({}, {}, rclonePath);
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->BeginICloudDriveFiles(requestId(), account.id,
            QStringLiteral("calendar-login@example.test"),
            QStringLiteral("sentinel-primary-password"), true));
        QTRY_VERIFY(icloudDrive_->busy());
        icloudDrive_->cancel();
        emit icloudDrive_->completed(icloudResult(
            QStringLiteral("calendar-login@example.test"), QByteArrayLiteral("stable-session")));
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed.constFirst().at(2).toString(), QString());

        const auto before = AccountStore(path_).load().snapshot;
        QHash<QString, Credential> credentialsBefore;
        {
            QMutexLocker lock(&vault_->mutex);
            credentialsBefore = vault_->items;
        }
        const auto vaultCalls = vault_->calls.load();
        QVERIFY(!service_->BeginMailPassword(requestId(), account.id, QStringLiteral("icloud"),
            QStringLiteral("imap.mail.me.com"), 993, QStringLiteral("implicit-tls"),
            QStringLiteral("different@example.test"), QStringLiteral("new-mail-password"),
            QStringLiteral("smtp.mail.me.com"), 587, QStringLiteral("starttls-required"),
            QStringLiteral("different@example.test"), QStringLiteral("new-mail-password")));
        QCOMPARE(completed.size(), 1);
        QCOMPARE(vault_->calls.load(), vaultCalls);
        QCOMPARE(AccountStore(path_).load().snapshot, before);
        {
            QMutexLocker lock(&vault_->mutex);
            QCOMPARE(vault_->items, credentialsBefore);
        }
        QVERIFY(!service_->GetSnapshot().contains(QStringLiteral("new-mail-password")));
    }

    void experimentalICloudDriveCalendarIdentityGuardAndSecondaryEmailPreserveStatus() {
        addCalendar(QStringLiteral("icloud"));
        const auto account = resolved(AccountStore(path_).load().snapshot, 0);
        const auto rclonePath = writeCompanionExecutable(companionDirectory_->path(),
            QStringLiteral("rclone"), QByteArrayLiteral("while :; do /usr/bin/sleep 1; done\n"));
        QVERIFY(!rclonePath.isEmpty());
        createService({}, {}, rclonePath);
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->BeginICloudDriveFiles(requestId(), account.id,
            QStringLiteral("calendar-login@example.test"),
            QStringLiteral("sentinel-primary-password"), false));
        QTRY_VERIFY(icloudDrive_->busy());
        icloudDrive_->cancel();
        emit icloudDrive_->completed(icloudResult(
            QStringLiteral("calendar-login@example.test"), QByteArrayLiteral("stable-session")));
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed.constFirst().at(2).toString(), QString());

        const auto before = AccountStore(path_).load().snapshot;
        QHash<QString, Credential> credentialsBefore;
        {
            QMutexLocker lock(&vault_->mutex);
            credentialsBefore = vault_->items;
        }
        const auto vaultCalls = vault_->calls.load();
        QVERIFY(!service_->BeginCalDav(requestId(), QStringLiteral("icloud"), {},
            QStringLiteral("different@example.test"), QStringLiteral("new-calendar-password"),
            account.id));
        QCOMPARE(completed.size(), 1);
        QCOMPARE(vault_->calls.load(), vaultCalls);
        QCOMPARE(AccountStore(path_).load().snapshot, before);
        {
            QMutexLocker lock(&vault_->mutex);
            QCOMPARE(vault_->items, credentialsBefore);
        }

        QVERIFY(service_->CheckCalendars(requestId(), account.id));
        QTRY_VERIFY(caldav_->busy());
        caldav_->cancel();
        emit caldav_->failed(QStringLiteral("credentials-rejected"));
        QTRY_COMPARE(completed.size(), 2);
        QCOMPARE(accounts().first().toObject().value(QStringLiteral("status")),
            QJsonValue(QStringLiteral("reconnect-required")));

        addICloudMail(account.id);
        QTRY_COMPARE(completed.size(), 3);
        QCOMPARE(accounts().first().toObject().value(QStringLiteral("status")),
            QJsonValue(QStringLiteral("reconnect-required")));

        QVERIFY(service_->DisconnectEmail(requestId(), account.id));
        QTRY_COMPARE(completed.size(), 4);
        QCOMPARE(accounts().first().toObject().value(QStringLiteral("status")),
            QJsonValue(QStringLiteral("reconnect-required")));
        QVERIFY(findFilesConnection(AccountStore(path_).load().snapshot, account.id));
    }

    void experimentalICloudDriveAdmissionAndBindingFailuresHaveNoCrossServiceEffects() {
        const auto rclonePath = writeCompanionExecutable(companionDirectory_->path(),
            QStringLiteral("rclone"), QByteArrayLiteral("while :; do /usr/bin/sleep 1; done\n"));
        QVERIFY(!rclonePath.isEmpty());
        add();
        auto saved = AccountStore(path_).load().snapshot;
        const auto nextcloud = resolved(saved, 0);
        createService({}, {}, rclonePath);
        const auto calls = vault_->calls.load();
        QVERIFY(!service_->BeginICloudDriveFiles(requestId(), nextcloud.id,
            QStringLiteral("user@example.test"), QStringLiteral("primary-password"), false));
        QCOMPARE(vault_->calls.load(), calls);
        QCOMPARE(AccountStore(path_).load().snapshot, saved);

        service_.reset();
        path_ = directory_.filePath(requestId() + QStringLiteral("/accounts.json"));
        createService({}, {}, rclonePath);
        addCalendar(QStringLiteral("icloud"));
        saved = AccountStore(path_).load().snapshot;
        const auto icloud = resolved(saved, 0);
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->BeginICloudDriveFiles(requestId(), icloud.id,
            QStringLiteral("different@example.test"), QStringLiteral("primary-password"), false));
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed.constFirst().at(2).toString(), QStringLiteral("identity-mismatch"));
        QCOMPARE(AccountStore(path_).load().snapshot, saved);
        QVERIFY(!icloudDrive_->busy());
        QVERIFY(!service_->BeginICloudDriveFiles(requestId(), icloud.id,
            QStringLiteral("calendar-login@example.test"), QString(), true));
        QCOMPARE(AccountStore(path_).load().snapshot, saved);
    }

    void experimentalICloudDriveCompletionBindingMismatchPreservesExistingServices() {
        const QString appleAccount = QStringLiteral("calendar-login@example.test");
        addCalendar(QStringLiteral("icloud"));
        auto saved = AccountStore(path_).load().snapshot;
        const auto account = resolved(saved, 0);

        QSignalSpy mailCompleted(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->BeginMailPassword(requestId(), account.id, QStringLiteral("icloud"),
            QStringLiteral("imap.mail.me.com"), 993, QStringLiteral("implicit-tls"),
            appleAccount, QStringLiteral("sentinel-mail-password"),
            QStringLiteral("smtp.mail.me.com"), 587, QStringLiteral("starttls-required"),
            appleAccount, QStringLiteral("sentinel-mail-password")));
        QTRY_COMPARE(mailCompleted.size(), 1);
        QCOMPARE(mailCompleted.constFirst().at(2).toString(), QString());

        const auto rclonePath = writeCompanionExecutable(companionDirectory_->path(),
            QStringLiteral("rclone"), QByteArrayLiteral("while :; do /usr/bin/sleep 1; done\n"));
        QVERIFY(!rclonePath.isEmpty());
        createService({}, {}, rclonePath);
        QSignalSpy completed(service_.get(), &AccountsService::operationCompleted);
        QVERIFY(service_->BeginICloudDriveFiles(requestId(), account.id, appleAccount,
            QStringLiteral("sentinel-primary-password"), true));
        QTRY_VERIFY(icloudDrive_->busy());
        icloudDrive_->cancel();
        emit icloudDrive_->completed(
            icloudResult(appleAccount, QByteArrayLiteral("stable-session")));
        QTRY_COMPARE(completed.size(), 1);
        QCOMPARE(completed.constFirst().at(2).toString(), QString());

        const auto attached = AccountStore(path_).load().snapshot;
        QVERIFY(validAccountSnapshot(attached));
        QVERIFY(findCalendarConnection(attached, account.id));
        QVERIFY(findEmailConnection(attached, account.id));
        const auto *files = findFilesConnection(attached, account.id);
        QVERIFY(files && files->experimental && files->grantIds.size() == 1
            && files->experimental->retainedPasswordGeneration);
        const auto filesReference = findGrant(attached,
            files->grantIds.constFirst())->credential;
        const CredentialReference passwordReference{account.id,
            *files->experimental->retainedPasswordGeneration};
        const auto beforeRow = accounts().first().toObject();
        QHash<QString, Credential> credentialsBefore;
        QHash<QString, int> removalsBefore;
        {
            QMutexLocker lock(&vault_->mutex);
            credentialsBefore = vault_->items;
            removalsBefore = vault_->removalCounts;
            QVERIFY(vault_->items.contains(FakeVault::key(filesReference)));
            QVERIFY(vault_->items.contains(FakeVault::key(passwordReference)));
        }

        QVERIFY(service_->BeginICloudDriveFiles(requestId(), account.id, appleAccount,
            QStringLiteral("replacement-primary-password"), false));
        QTRY_VERIFY(icloudDrive_->busy());
        icloudDrive_->cancel();
        emit icloudDrive_->completed(icloudResult(
            QStringLiteral("different@example.test"), QByteArrayLiteral("foreign-session")));
        QTRY_COMPARE(completed.size(), 2);
        QCOMPARE(completed.at(1).at(2).toString(),
            QStringLiteral("apple-account-binding-mismatch"));

        QCOMPARE(AccountStore(path_).load().snapshot, attached);
        const auto afterRow = accounts().first().toObject();
        QCOMPARE(afterRow.value(QStringLiteral("status")),
            beforeRow.value(QStringLiteral("status")));
        QCOMPARE(afterRow.value(QStringLiteral("calendar")),
            beforeRow.value(QStringLiteral("calendar")));
        QCOMPARE(afterRow.value(QStringLiteral("email")),
            beforeRow.value(QStringLiteral("email")));
        QCOMPARE(afterRow.value(QStringLiteral("files")),
            beforeRow.value(QStringLiteral("files")));
        QCOMPARE(afterRow.value(QStringLiteral("services")).toObject()
            .value(QStringLiteral("files")).toObject()
            .value(QStringLiteral("connectionErrorCode")).toString(),
            QStringLiteral("apple-account-binding-mismatch"));
        {
            QMutexLocker lock(&vault_->mutex);
            QCOMPARE(vault_->items, credentialsBefore);
            QCOMPARE(vault_->removalCounts, removalsBefore);
            QVERIFY(vault_->items.contains(FakeVault::key(filesReference)));
            QVERIFY(vault_->items.contains(FakeVault::key(passwordReference)));
        }
    }
};
QTEST_GUILESS_MAIN(AccountsServiceTest)
#include "accounts_service_test.moc"
