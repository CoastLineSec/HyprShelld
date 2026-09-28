#include "accountsd/icloud_drive_adapter.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <cstdio>
#include <memory>
#include <utility>

#include <fcntl.h>
#include <linux/magic.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/vfs.h>
#include <unistd.h>

using HyprShelld::ICloudDriveAdapter;
using HyprShelld::ICloudDriveChallenge;
using HyprShelld::ICloudDriveChallengeKind;
using HyprShelld::ICloudDriveError;
using HyprShelld::ICloudDriveResult;

namespace {

QByteArray shellQuote(const QString &value) {
  auto encoded = value.toUtf8();
  encoded.replace("'", "'\"'\"'");
  return '\'' + encoded + '\'';
}

QString operationPrefixPath() {
  return QFile::decodeName(qgetenv("XDG_RUNTIME_DIR")) +
         QStringLiteral("/hyprshelld-accountsd-icloud/operation-");
}

QByteArray operationPattern(const QString &suffix) {
  return shellQuote(operationPrefixPath()) + '*' + shellQuote(suffix);
}

QString memoryBackedRuntimeTemplate() {
  QStringList candidates{QStringLiteral("/tmp")};
  const auto current = QFile::decodeName(qgetenv("XDG_RUNTIME_DIR"));
  if (!current.isEmpty())
    candidates.append(current);
  candidates.append(QStringLiteral("/dev/shm"));
  candidates.removeDuplicates();
  for (const auto &candidate : std::as_const(candidates)) {
    struct statfs filesystem{};
    const auto encoded = QFile::encodeName(candidate);
    if (::statfs(encoded.constData(), &filesystem) == 0 &&
        static_cast<unsigned long>(filesystem.f_type) ==
            static_cast<unsigned long>(TMPFS_MAGIC) &&
        QFileInfo(candidate).isDir())
      return candidate + QStringLiteral("/hsd-icloud-runtime-test-XXXXXX");
  }
  return {};
}

QByteArray versionOutput(const QByteArray &version = "1.75.1") {
  return "  printf '%s\\n' 'rclone v" + version +
         "' '- os/type: linux' '- os/arch: amd64' '- go/version: go1.25.1'\n";
}

QByteArray authenticatedState(const QByteArray &extra = {}) {
  return QByteArrayLiteral("[hsd-icloud]\n"
                           "type = iclouddrive\n"
                           "service = drive\n"
                           "apple_id = user@example.test\n"
                           "trust_token = trusted-token\n"
                           "cookies = session-cookie\n") +
         extra;
}

bool writeExecutable(const QString &path, const QByteArray &script) {
  QFile file(path);
  if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) ||
      file.write(script) != script.size() || !file.flush())
    return false;
  file.close();
  return QFile::setPermissions(path, QFileDevice::ReadOwner |
                                         QFileDevice::WriteOwner |
                                         QFileDevice::ExeOwner);
}

QByteArray scriptPreamble(const QString &argumentLog = {},
                          const QString &environmentLog = {},
                          const QString &homeLog = {}) {
  QByteArray script =
      QByteArrayLiteral("#!/bin/sh\n"
                        "set -eu\n"
                        "[ \"${PATH-}\" = /usr/bin ] || exit 70\n"
                        "[ \"${LANG-}\" = C.UTF-8 ] || exit 71\n"
                        "[ \"${LC_ALL-}\" = C.UTF-8 ] || exit 72\n"
                        "[ \"${RCLONE_CONFIG+x}\" != x ] || exit 73\n"
                        "[ \"${RCLONE_CONFIG_PASS+x}\" != x ] || exit 74\n"
                        "[ \"${LD_PRELOAD+x}\" != x ] || exit 75\n"
                        "[ \"${SSLKEYLOGFILE+x}\" != x ] || exit 76\n");
  script += "case \"${HOME-}\" in " + operationPattern("/home") +
            ") ;; *) exit 77 ;; esac\n";
  script += "case \"${XDG_CONFIG_HOME-}\" in " +
            operationPattern("/xdg-config") + ") ;; *) exit 78 ;; esac\n";
  script += "case \"${XDG_CACHE_HOME-}\" in " + operationPattern("/cache") +
            ") ;; *) exit 79 ;; esac\n";
  script += "case \"${TMPDIR-}\" in " + operationPattern("/tmp") +
            ") ;; *) exit 80 ;; esac\n";
  script += QByteArrayLiteral("check_common() {\n"
                              "  [ \"$#\" -eq 6 ] || exit 81\n"
                              "  [ \"$1\" = --config ] || exit 82\n"
                              "  config=$2\n"
                              "  [ \"$3\" = --cache-dir ] || exit 83\n"
                              "  cache=$4\n"
                              "  [ \"$5\" = --ask-password=false ] || exit 84\n"
                              "  [ \"$6\" = --color=NEVER ] || exit 85\n");
  script += "  case \"$config\" in " + operationPattern("/config/rclone.conf") +
            ") ;; *) exit 86 ;; esac\n";
  script += "  case \"$cache\" in " + operationPattern("/cache") +
            ") ;; *) exit 87 ;; esac\n"
            "}\n";
  if (!argumentLog.isEmpty()) {
    script += "for argument in \"$@\"; do printf '%s\\n' \"$argument\" >> " +
              shellQuote(argumentLog) + "; done\n";
  }
  if (!environmentLog.isEmpty())
    script += "/usr/bin/env >> " + shellQuote(environmentLog) + "\n";
  if (!homeLog.isEmpty())
    script += "printf '%s\\n' \"$HOME\" > " + shellQuote(homeLog) + "\n";
  return script;
}

QByteArray successfulScript(const QString &argumentLog = {},
                            const QString &environmentLog = {},
                            const QString &homeLog = {},
                            const QString &descendantMarker = {}) {
  auto script = scriptPreamble(argumentLog, environmentLog, homeLog);
  script += QByteArrayLiteral(
      "if [ \"$1\" = version ]; then\n  shift\n  check_common \"$@\"\n");
  script += versionOutput();
  script += QByteArrayLiteral(
      "  exit 0\n"
      "fi\n"
      "if [ \"$1\" = obscure ] && [ \"$2\" = - ]; then\n"
      "  shift 2\n"
      "  check_common \"$@\"\n"
      "  IFS= read -r private_password\n"
      "  [ -n \"$private_password\" ] || exit 88\n"
      "  printf '%s\\n' abcdefghijklmnop\n"
      "  exit 0\n"
      "fi\n"
      "if [ \"$1\" = config ] && [ \"$2\" = reconnect ] && "
      "[ \"$3\" = hsd-icloud: ]; then\n"
      "  shift 3\n"
      "  check_common \"$@\"\n"
      "  [ \"$(/usr/bin/stat -c %a \"$config\")\" = 600 ] || exit 89\n"
      "  /usr/bin/grep -q '^password = abcdefghijklmnop$' \"$config\" || "
      "exit 93\n"
      "  printf '%s' 'Two-factor authentication: enter your 2FA code or type "
      "'\''sms'\'' "
      "for a text message config_2fa> '\n"
      "  IFS= read -r answer\n"
      "  if [ \"$answer\" = sms ]; then\n"
      "    printf '%s' 'Text message sent config_2fa_sms> '\n"
      "    IFS= read -r answer\n"
      "  fi\n"
      "  [ \"$answer\" = 123456 ] || exit 90\n"
      "  printf '%s\\n' 'trust_token = trusted-token' 'cookies = "
      "session-cookie' >> \"$config\"\n"
      "  exit 0\n"
      "fi\n"
      "if [ \"$1\" = backend ] && [ \"$2\" = features ] && "
      "[ \"$3\" = hsd-icloud: ] && [ \"$4\" = --json ]; then\n"
      "  shift 4\n"
      "  check_common \"$@\"\n"
      "  [ \"$(/usr/bin/stat -c %a \"$config\")\" = 600 ] || exit 91\n"
      "  ! /usr/bin/grep -q '^password[[:space:]]*=' \"$config\" || exit "
      "94\n"
      "  ! /usr/bin/grep -q '^_auth_session[[:space:]]*=' \"$config\" || "
      "exit 95\n");
  if (!descendantMarker.isEmpty()) {
    script += "  ( /usr/bin/sleep 0.25; /usr/bin/touch " +
              shellQuote(descendantMarker) + " ) >/dev/null 2>&1 &\n";
  }
  script += QByteArrayLiteral(
      "  printf '%s\\n' "
      "'{\"Name\":\"hsd-icloud\",\"Root\":\"\",\"Features\":{}}'\n"
      "  exit 0\n"
      "fi\n"
      "exit 92\n");
  return script;
}

QByteArray checkFailureScript(const QByteArray &diagnostic,
                              const QByteArray &version = "1.75.1") {
  auto script = scriptPreamble();
  script += QByteArrayLiteral(
      "if [ \"$1\" = version ]; then\n  shift\n  check_common \"$@\"\n");
  script += versionOutput(version);
  script += QByteArrayLiteral(
                "  exit 0\n"
                "fi\n"
                "if [ \"$1\" = backend ] && [ \"$2\" = features ] && "
                "[ \"$3\" = hsd-icloud: ] && [ \"$4\" = --json ]; then\n"
                "  shift 4\n"
                "  check_common \"$@\"\n"
                "  printf '%s\\n' '") +
            diagnostic + QByteArrayLiteral("' >&2\n  exit 1\nfi\nexit 93\n");
  return script;
}

class FakeRclone final {
public:
  explicit FakeRclone(const QByteArray &script)
      : directory_(QDir::currentPath() +
                   QStringLiteral("/icloud-drive-test-XXXXXX")) {
    if (!directory_.isValid())
      return;
    path_ = directory_.filePath(QStringLiteral("rclone"));
    QFile file(path_);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) ||
        file.write(script) != script.size() || !file.flush()) {
      path_.clear();
      return;
    }
    file.close();
    if (!QFile::setPermissions(path_, QFileDevice::ReadOwner |
                                          QFileDevice::WriteOwner |
                                          QFileDevice::ExeOwner))
      path_.clear();
  }

  [[nodiscard]] bool valid() const { return !path_.isEmpty(); }
  [[nodiscard]] QString path() const { return path_; }
  [[nodiscard]] QString directoryPath() const { return directory_.path(); }

  bool append(const QByteArray &bytes) {
    QFile file(path_);
    return file.open(QIODevice::WriteOnly | QIODevice::Append) &&
           file.write(bytes) == bytes.size() && file.flush();
  }

private:
  QTemporaryDir directory_;
  QString path_;
};

class EnvironmentGuard final {
public:
  explicit EnvironmentGuard(const QByteArray &name)
      : name_(name), existed_(qEnvironmentVariableIsSet(name.constData())),
        value_(qgetenv(name.constData())) {}
  ~EnvironmentGuard() {
    if (existed_)
      qputenv(name_.constData(), value_);
    else
      qunsetenv(name_.constData());
  }

private:
  QByteArray name_;
  bool existed_ = false;
  QByteArray value_;
};

ICloudDriveError failure(QSignalSpy &spy) {
  return spy.isEmpty()
             ? ICloudDriveError::None
             : qvariant_cast<ICloudDriveError>(spy.constFirst().constFirst());
}

} // namespace

class ICloudDriveAdapterTest final : public QObject {
  Q_OBJECT
private slots:
  void initTestCase() {
    runtimeWasSet_ = qEnvironmentVariableIsSet("XDG_RUNTIME_DIR");
    originalRuntime_ = qgetenv("XDG_RUNTIME_DIR");
    const auto runtimeTemplate = memoryBackedRuntimeTemplate();
    QVERIFY2(!runtimeTemplate.isEmpty(),
             "The adapter security tests require a tmpfs runtime root");
    runtime_ = std::make_unique<QTemporaryDir>(runtimeTemplate);
    QVERIFY(runtime_->isValid());
    QVERIFY(QFile::setPermissions(
        runtime_->path(), QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                              QFileDevice::ExeOwner));
    qputenv("XDG_RUNTIME_DIR", QFile::encodeName(runtime_->path()));
  }

  void cleanupTestCase() {
    runtime_.reset();
    if (runtimeWasSet_)
      qputenv("XDG_RUNTIME_DIR", originalRuntime_);
    else
      qunsetenv("XDG_RUNTIME_DIR");
  }

  void trustedDeviceAuthenticationIsIsolatedAndSecret() {
    EnvironmentGuard rcloneConfig("RCLONE_CONFIG");
    EnvironmentGuard rclonePassword("RCLONE_CONFIG_PASS");
    EnvironmentGuard preload("LD_PRELOAD");
    EnvironmentGuard keyLog("SSLKEYLOGFILE");
    qputenv("RCLONE_CONFIG", "/private/global.conf");
    qputenv("RCLONE_CONFIG_PASS", "private-environment-secret");
    qputenv("LD_PRELOAD", "/private/library.so");
    qputenv("SSLKEYLOGFILE", "/private/tls.keys");

    QTemporaryDir records(QDir::currentPath() +
                          QStringLiteral("/icloud-records-XXXXXX"));
    QVERIFY(records.isValid());
    const auto arguments = records.filePath(QStringLiteral("arguments"));
    const auto environment = records.filePath(QStringLiteral("environment"));
    const auto operationHome = records.filePath(QStringLiteral("home"));
    const auto descendant = records.filePath(QStringLiteral("descendant"));
    FakeRclone rclone(
        successfulScript(arguments, environment, operationHome, descendant));
    QVERIFY(rclone.valid());

    ICloudDriveAdapter adapter(rclone.path());
    QCOMPARE(adapter.availability().available, true);
    QSignalSpy challenges(&adapter, &ICloudDriveAdapter::challengeRequested);
    QSignalSpy completed(&adapter, &ICloudDriveAdapter::completed);
    QSignalSpy failed(&adapter, &ICloudDriveAdapter::failed);
    adapter.begin(QStringLiteral("user@example.test"),
                  QByteArrayLiteral("top-secret-password"));
    QTRY_COMPARE_WITH_TIMEOUT(challenges.size(), 1, 3000);
    const auto challenge = qvariant_cast<ICloudDriveChallenge>(
        challenges.constFirst().constFirst());
    QCOMPARE(challenge.kind, ICloudDriveChallengeKind::TwoFactor);
    QVERIFY(challenge.smsAlternativeAvailable);
    adapter.submitChallenge(ICloudDriveChallengeKind::TwoFactor,
                            QStringLiteral("123456"));
    QTRY_COMPARE_WITH_TIMEOUT(completed.size(), 1, 3000);
    QCOMPARE(failed.size(), 0);
    QVERIFY(!adapter.busy());
    QCOMPARE(adapter.qualifiedVersion(), QStringLiteral("1.75.1"));

    const auto result =
        qvariant_cast<ICloudDriveResult>(completed.constFirst().constFirst());
    QCOMPARE(result.version, QStringLiteral("1.75.1"));
    QCOMPARE(result.rootLabel, QStringLiteral("iCloud Drive"));
    QCOMPARE(result.rootBinding.size(), 64);
    QCOMPARE(result.rootBinding,
             QString::fromLatin1(QCryptographicHash::hash(
                                     QByteArrayLiteral("user@example.test"),
                                     QCryptographicHash::Sha256)
                                     .toHex()));
    QVERIFY(
        result.protectedConfigState.contains("trust_token = trusted-token"));
    QVERIFY(result.protectedConfigState.contains("cookies = session-cookie"));
    QVERIFY(!result.protectedConfigState.contains("top-secret-password"));
    QVERIFY(!result.protectedConfigState.contains("password"));
    QVERIFY(!result.protectedConfigState.contains("abcdefghijklmnop"));
    QVERIFY(!result.protectedConfigState.contains("_auth_session"));
    QVERIFY(result.protectedConfigState.size() <= 16 * 1024);

    QFile argumentFile(arguments);
    QVERIFY(argumentFile.open(QIODevice::ReadOnly));
    const auto recordedArguments = argumentFile.readAll();
    QVERIFY(!recordedArguments.contains("top-secret-password"));
    QVERIFY(!recordedArguments.contains("123456"));
    QVERIFY(!recordedArguments.contains("user@example.test"));
    QVERIFY(
        recordedArguments.contains("backend\nfeatures\nhsd-icloud:\n--json\n"));
    QVERIFY(!recordedArguments.contains("ls\n"));
    QVERIFY(!recordedArguments.contains("copy\n"));

    QFile environmentFile(environment);
    QVERIFY(environmentFile.open(QIODevice::ReadOnly));
    const auto recordedEnvironment = environmentFile.readAll();
    QVERIFY(!recordedEnvironment.contains("top-secret-password"));
    QVERIFY(!recordedEnvironment.contains("123456"));
    QVERIFY(!recordedEnvironment.contains("private-environment-secret"));
    QVERIFY(!recordedEnvironment.contains("RCLONE_CONFIG="));
    QVERIFY(!recordedEnvironment.contains("LD_PRELOAD="));

    QFile homeFile(operationHome);
    QVERIFY(homeFile.open(QIODevice::ReadOnly));
    const auto privateHome = QString::fromUtf8(homeFile.readAll()).trimmed();
    QVERIFY(privateHome.startsWith(operationPrefixPath()));
    QVERIFY(!QFileInfo::exists(privateHome));
    QTest::qWait(400);
    QVERIFY(!QFileInfo::exists(descendant));
  }

  void supportsTheClosedSingleNumberSmsFlow() {
    FakeRclone rclone(successfulScript());
    QVERIFY(rclone.valid());
    ICloudDriveAdapter adapter(rclone.path());
    QSignalSpy challenges(&adapter, &ICloudDriveAdapter::challengeRequested);
    QSignalSpy completed(&adapter, &ICloudDriveAdapter::completed);
    QSignalSpy failed(&adapter, &ICloudDriveAdapter::failed);
    adapter.begin(QStringLiteral("user@example.test"),
                  QByteArrayLiteral("top-secret-password"));
    QTRY_COMPARE_WITH_TIMEOUT(challenges.size(), 1, 3000);
    adapter.submitChallenge(ICloudDriveChallengeKind::Sms);
    QTRY_COMPARE_WITH_TIMEOUT(challenges.size(), 2, 3000);
    const auto sms =
        qvariant_cast<ICloudDriveChallenge>(challenges.at(1).constFirst());
    QCOMPARE(sms.kind, ICloudDriveChallengeKind::Sms);
    QVERIFY(!sms.smsAlternativeAvailable);
    adapter.submitChallenge(ICloudDriveChallengeKind::Sms,
                            QStringLiteral("123456"));
    QTRY_COMPARE_WITH_TIMEOUT(completed.size(), 1, 3000);
    QCOMPARE(failed.size(), 0);
  }

  void checksExistingStateWithoutPromptingOrListingChildren() {
    QTemporaryDir records(QDir::currentPath() +
                          QStringLiteral("/icloud-check-records-XXXXXX"));
    QVERIFY(records.isValid());
    const auto arguments = records.filePath(QStringLiteral("arguments"));
    FakeRclone rclone(successfulScript(arguments));
    QVERIFY(rclone.valid());
    ICloudDriveAdapter adapter(rclone.path());
    QSignalSpy challenges(&adapter, &ICloudDriveAdapter::challengeRequested);
    QSignalSpy completed(&adapter, &ICloudDriveAdapter::completed);
    QSignalSpy failed(&adapter, &ICloudDriveAdapter::failed);
    adapter.check(authenticatedState());
    QTRY_COMPARE_WITH_TIMEOUT(completed.size(), 1, 3000);
    QCOMPARE(challenges.size(), 0);
    QCOMPARE(failed.size(), 0);
    QFile file(arguments);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const auto recorded = file.readAll();
    QVERIFY(recorded.contains("version\n--config\n"));
    QVERIFY(recorded.contains("backend\nfeatures\nhsd-icloud:\n--json\n"));
    QVERIFY(!recorded.contains("reconnect\n"));
    QVERIFY(!recorded.contains("ls\n"));
  }

  void rejectsWrongVersionsUnsafePathsAndExecutableReplacement() {
    QTemporaryDir records(QDir::currentPath() +
                          QStringLiteral("/icloud-version-records-XXXXXX"));
    QVERIFY(records.isValid());
    const auto prematureConfig =
        records.filePath(QStringLiteral("protected-config-was-visible"));
    auto wrongVersionScript = scriptPreamble();
    wrongVersionScript +=
        QByteArrayLiteral("if [ \"$1\" = version ]; then\n"
                          "  shift\n"
                          "  check_common \"$@\"\n"
                          "  if [ -e \"$config\" ]; then /usr/bin/touch ") +
        shellQuote(prematureConfig) + QByteArrayLiteral("; fi\n");
    wrongVersionScript += versionOutput("1.75.0");
    wrongVersionScript += QByteArrayLiteral("  exit 0\nfi\nexit 93\n");
    FakeRclone old(wrongVersionScript);
    QVERIFY(old.valid());
    ICloudDriveAdapter unsupported(old.path());
    QSignalSpy versionFailure(&unsupported, &ICloudDriveAdapter::failed);
    unsupported.check(authenticatedState());
    QTRY_COMPARE_WITH_TIMEOUT(versionFailure.size(), 1, 2000);
    QCOMPARE(failure(versionFailure), ICloudDriveError::UnsupportedVersion);
    QVERIFY2(!QFileInfo::exists(prematureConfig),
             "Protected adapter state must not be written before exact-version "
             "qualification");

    const auto lateInstallPath =
        old.directoryPath() + QStringLiteral("/missing");
    ICloudDriveAdapter missing(lateInstallPath);
    QCOMPARE(missing.availability().error,
             ICloudDriveError::CompanionUnavailable);
    QVERIFY(writeExecutable(lateInstallPath, successfulScript()));
    QVERIFY(missing.availability().available);
    QSignalSpy lateInstallCompleted(&missing, &ICloudDriveAdapter::completed);
    QSignalSpy lateInstallFailed(&missing, &ICloudDriveAdapter::failed);
    missing.check(authenticatedState());
    QTRY_COMPARE_WITH_TIMEOUT(lateInstallCompleted.size(), 1, 3000);
    QCOMPARE(lateInstallFailed.size(), 0);

    FakeRclone unsafe(successfulScript());
    QVERIFY(unsafe.valid());
    QVERIFY(QFile::setPermissions(
        unsafe.path(), QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                           QFileDevice::ExeOwner | QFileDevice::WriteGroup));
    ICloudDriveAdapter rejected(unsafe.path());
    QCOMPARE(rejected.availability().error, ICloudDriveError::UnsafeExecutable);
    QVERIFY(QFile::setPermissions(unsafe.path(), QFileDevice::ReadOwner |
                                                     QFileDevice::WriteOwner |
                                                     QFileDevice::ExeOwner));
    QVERIFY(rejected.availability().available);

    QTemporaryDir unsafeAncestor(
        QDir::currentPath() + QStringLiteral("/icloud-unsafe-ancestor-XXXXXX"));
    QVERIFY(unsafeAncestor.isValid());
    const auto unsafeAncestorExecutable =
        unsafeAncestor.filePath(QStringLiteral("rclone"));
    QVERIFY(writeExecutable(unsafeAncestorExecutable, successfulScript()));
    QVERIFY(QFile::setPermissions(
        unsafeAncestor.path(),
        QFileDevice::ReadOwner | QFileDevice::WriteOwner |
            QFileDevice::ExeOwner | QFileDevice::WriteGroup));
    ICloudDriveAdapter rejectedAncestor(unsafeAncestorExecutable);
    QCOMPARE(rejectedAncestor.availability().error,
             ICloudDriveError::UnsafeExecutable);
    QVERIFY(QFile::setPermissions(unsafeAncestor.path(),
                                  QFileDevice::ReadOwner |
                                      QFileDevice::WriteOwner |
                                      QFileDevice::ExeOwner));

    FakeRclone linkTarget(successfulScript());
    QVERIFY(linkTarget.valid());
    const auto linkPath =
        linkTarget.directoryPath() + QStringLiteral("/rclone-link");
    QVERIFY(::symlink(QFile::encodeName(linkTarget.path()).constData(),
                      QFile::encodeName(linkPath).constData()) == 0);
    ICloudDriveAdapter symlinked(linkPath);
    QCOMPARE(symlinked.availability().error,
             ICloudDriveError::UnsafeExecutable);

    FakeRclone changed(successfulScript());
    QVERIFY(changed.valid());
    ICloudDriveAdapter replaced(changed.path());
    QVERIFY(replaced.availability().available);
    QVERIFY(changed.append("# changed\n"));
    QVERIFY(replaced.availability().available);
    QSignalSpy replacementCompleted(&replaced, &ICloudDriveAdapter::completed);
    QSignalSpy replacementFailure(&replaced, &ICloudDriveAdapter::failed);
    replaced.check(authenticatedState());
    QTRY_COMPARE_WITH_TIMEOUT(replacementCompleted.size(), 1, 3000);
    QCOMPARE(replacementFailure.size(), 0);

    QTemporaryDir activeReplacement(
        QDir::currentPath() +
        QStringLiteral("/icloud-active-replacement-XXXXXX"));
    QVERIFY(activeReplacement.isValid());
    const auto activePath =
        activeReplacement.filePath(QStringLiteral("rclone"));
    const auto replacementPath =
        activeReplacement.filePath(QStringLiteral("rclone-new"));
    const auto started = activeReplacement.filePath(QStringLiteral("started"));
    auto delayedVersion = scriptPreamble();
    delayedVersion +=
        QByteArrayLiteral(
            "if [ \"$1\" = version ]; then shift; check_common \"$@\"; "
            "/usr/bin/touch ") +
        shellQuote(started) + QByteArrayLiteral("; /usr/bin/sleep 1;\n");
    delayedVersion += versionOutput();
    delayedVersion += QByteArrayLiteral("exit 0; fi\nexit 93\n");
    QVERIFY(writeExecutable(activePath, delayedVersion));
    ICloudDriveAdapter changedDuringOperation(activePath);
    QSignalSpy activeFailure(&changedDuringOperation,
                             &ICloudDriveAdapter::failed);
    changedDuringOperation.check(authenticatedState());
    QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(started), 1000);
    QVERIFY(writeExecutable(replacementPath, successfulScript()));
    QVERIFY(::rename(QFile::encodeName(replacementPath).constData(),
                     QFile::encodeName(activePath).constData()) == 0);
    QTRY_COMPARE_WITH_TIMEOUT(activeFailure.size(), 1, 3000);
    QCOMPARE(failure(activeFailure), ICloudDriveError::ExecutableChanged);
    QVERIFY(changedDuringOperation.availability().available);
  }

  void rejectsUnknownAndUnboundedProtectedState() {
    FakeRclone rclone(successfulScript());
    QVERIFY(rclone.valid());
    ICloudDriveAdapter adapter(rclone.path());
    QSignalSpy failed(&adapter, &ICloudDriveAdapter::failed);
    adapter.check(
        authenticatedState(QByteArrayLiteral("unknown = rejected\n")));
    QTRY_COMPARE_WITH_TIMEOUT(failed.size(), 1, 1000);
    QCOMPARE(failure(failed), ICloudDriveError::InvalidState);

    QSignalSpy reversiblePasswordFailure(&adapter, &ICloudDriveAdapter::failed);
    adapter.check(
        authenticatedState(QByteArrayLiteral("password = abcdefghijklmnop\n")));
    QTRY_COMPARE_WITH_TIMEOUT(reversiblePasswordFailure.size(), 1, 1000);
    QCOMPARE(failure(reversiblePasswordFailure),
             ICloudDriveError::InvalidState);

    ICloudDriveAdapter bounded(
        {.executablePath = rclone.path(), .maximumStateBytes = 1024});
    QSignalSpy boundedFailure(&bounded, &ICloudDriveAdapter::failed);
    bounded.check(QByteArray(1025, 'X'));
    QTRY_COMPARE_WITH_TIMEOUT(boundedFailure.size(), 1, 1000);
    QCOMPARE(failure(boundedFailure), ICloudDriveError::InvalidState);
  }

  void rejectsMultiplePhoneSelectionRatherThanParsingPersonalLabels() {
    auto script = scriptPreamble();
    script += QByteArrayLiteral(
        "if [ \"$1\" = version ]; then shift; check_common \"$@\";\n");
    script += versionOutput();
    script += QByteArrayLiteral(
        "exit 0; fi\n"
        "if [ \"$1\" = obscure ]; then shift 2; check_common \"$@\"; "
        "IFS= read -r ignored; printf '%s\\n' abcdefghijklmnop; exit 0; fi\n"
        "if [ \"$1\" = config ]; then shift 3; check_common \"$@\"; "
        "printf '%s' 'Choose a private phone number config_2fa_phone> '; "
        "/usr/bin/sleep 5; fi\nexit 94\n");
    FakeRclone rclone(script);
    QVERIFY(rclone.valid());
    ICloudDriveAdapter adapter(
        {.executablePath = rclone.path(), .authenticationTimeoutMs = 1000});
    QSignalSpy challenges(&adapter, &ICloudDriveAdapter::challengeRequested);
    QSignalSpy failed(&adapter, &ICloudDriveAdapter::failed);
    adapter.begin(QStringLiteral("user@example.test"),
                  QByteArrayLiteral("top-secret-password"));
    QTRY_COMPARE_WITH_TIMEOUT(failed.size(), 1, 3000);
    QCOMPARE(failure(failed), ICloudDriveError::UnsupportedChallenge);
    QCOMPARE(challenges.size(), 0);
  }

  void rejectsProtocolDriftAndUnknownInteractivePrompts() {
    auto wrongRootScript = scriptPreamble();
    wrongRootScript += QByteArrayLiteral(
        "if [ \"$1\" = version ]; then shift; check_common \"$@\";\n");
    wrongRootScript += versionOutput();
    wrongRootScript += QByteArrayLiteral(
        "exit 0; fi\n"
        "if [ \"$1\" = backend ]; then shift 4; check_common \"$@\"; "
        "printf '%s\\n' "
        "'{\"Name\":\"other\",\"Root\":\"\",\"Features\":{}}'; "
        "exit 0; fi\nexit 96\n");
    FakeRclone wrongRoot(wrongRootScript);
    QVERIFY(wrongRoot.valid());
    ICloudDriveAdapter drifted(wrongRoot.path());
    QSignalSpy driftFailure(&drifted, &ICloudDriveAdapter::failed);
    drifted.check(authenticatedState());
    QTRY_COMPARE_WITH_TIMEOUT(driftFailure.size(), 1, 3000);
    QCOMPARE(failure(driftFailure), ICloudDriveError::InvalidResponse);

    auto unknownPromptScript = scriptPreamble();
    unknownPromptScript += QByteArrayLiteral(
        "if [ \"$1\" = version ]; then shift; check_common \"$@\";\n");
    unknownPromptScript += versionOutput();
    unknownPromptScript += QByteArrayLiteral(
        "exit 0; fi\n"
        "if [ \"$1\" = obscure ]; then shift 2; check_common \"$@\"; "
        "IFS= read -r ignored; printf '%s\\n' abcdefghijklmnop; exit 0; fi\n"
        "if [ \"$1\" = config ]; then shift 3; check_common \"$@\"; "
        "printf '%s' 'Unqualified private challenge config_other> '; "
        "/usr/bin/sleep 5; fi\nexit 97\n");
    FakeRclone unknownPrompt(unknownPromptScript);
    QVERIFY(unknownPrompt.valid());
    ICloudDriveAdapter closed({.executablePath = unknownPrompt.path(),
                               .authenticationTimeoutMs = 1000});
    QSignalSpy promptFailure(&closed, &ICloudDriveAdapter::failed);
    closed.begin(QStringLiteral("user@example.test"),
                 QByteArrayLiteral("top-secret-password"));
    QTRY_COMPARE_WITH_TIMEOUT(promptFailure.size(), 1, 3000);
    QCOMPARE(failure(promptFailure), ICloudDriveError::UnsupportedChallenge);
  }

  void mapsClosedFailureClasses_data() {
    QTest::addColumn<QByteArray>("diagnostic");
    QTest::addColumn<ICloudDriveError>("expected");
    QTest::newRow("advanced-data-protection")
        << QByteArray("Missing PCS cookies: requestPCS approval required")
        << ICloudDriveError::AdpWebApprovalRequired;
    QTest::newRow("advanced-data-protection-web-token")
        << QByteArray("Missing X-APPLE-WEBAUTH-TOKEN cookie")
        << ICloudDriveError::AdpWebApprovalRequired;
    QTest::newRow("terms") << QByteArray("Accept the terms and conditions")
                           << ICloudDriveError::TermsRequired;
    QTest::newRow("security-key")
        << QByteArray("WebAuthn security key required")
        << ICloudDriveError::SecurityKeyUnsupported;
    QTest::newRow("rate-limit") << QByteArray("HTTP 429 Too Many Requests")
                                << ICloudDriveError::RateLimited;
    QTest::newRow("authentication")
        << QByteArray("authentication failed: invalid password")
        << ICloudDriveError::AuthenticationFailed;
    QTest::newRow("reconnect")
        << QByteArray("trust token expired, please reauth")
        << ICloudDriveError::ReconnectRequired;
    QTest::newRow("unknown") << QByteArray("private unknown backend failure")
                             << ICloudDriveError::ProtocolError;
  }

  void mapsClosedFailureClasses() {
    QFETCH(QByteArray, diagnostic);
    QFETCH(ICloudDriveError, expected);
    FakeRclone rclone(checkFailureScript(diagnostic));
    QVERIFY(rclone.valid());
    ICloudDriveAdapter adapter(rclone.path());
    QSignalSpy failed(&adapter, &ICloudDriveAdapter::failed);
    adapter.check(authenticatedState());
    QTRY_COMPARE_WITH_TIMEOUT(failed.size(), 1, 3000);
    QCOMPARE(failure(failed), expected);
  }

  void removesOnlyUnlockedOwnedStaleRuntimeOperations() {
    const auto base =
        runtime_->filePath(QStringLiteral("hyprshelld-accountsd-icloud"));
    QVERIFY(QDir().mkpath(base));
    QVERIFY(QFile::setPermissions(base, QFileDevice::ReadOwner |
                                            QFileDevice::WriteOwner |
                                            QFileDevice::ExeOwner));
    const auto makeOperation = [&](const QString &name) {
      const auto path = QDir(base).filePath(name);
      if (!QDir().mkpath(path) ||
          !QFile::setPermissions(path, QFileDevice::ReadOwner |
                                           QFileDevice::WriteOwner |
                                           QFileDevice::ExeOwner))
        return QString{};
      QFile lease(QDir(path).filePath(QStringLiteral(".lease")));
      if (!lease.open(QIODevice::WriteOnly | QIODevice::NewOnly))
        return QString{};
      lease.close();
      if (!QFile::setPermissions(lease.fileName(), QFileDevice::ReadOwner |
                                                       QFileDevice::WriteOwner))
        return QString{};
      return path;
    };

    const auto stale = makeOperation(QStringLiteral("operation-Ab12Cd"));
    QVERIFY(!stale.isEmpty());
    const auto staleConfig = QDir(stale).filePath(QStringLiteral("config"));
    QVERIFY(QDir().mkdir(staleConfig));
    QVERIFY(QFile::setPermissions(staleConfig, QFileDevice::ReadOwner |
                                                   QFileDevice::WriteOwner |
                                                   QFileDevice::ExeOwner));
    QFile passwordFile(
        QDir(staleConfig).filePath(QStringLiteral("rclone.conf")));
    QVERIFY(passwordFile.open(QIODevice::WriteOnly | QIODevice::NewOnly));
    const QByteArray strandedPassword =
        QByteArrayLiteral("password = reversible-obscured-value\n");
    QCOMPARE(passwordFile.write(strandedPassword),
             qint64(strandedPassword.size()));
    passwordFile.close();
    QVERIFY(QFile::setPermissions(passwordFile.fileName(),
                                  QFileDevice::ReadOwner |
                                      QFileDevice::WriteOwner));

    const auto outside = runtime_->filePath(QStringLiteral("outside-sentinel"));
    QFile outsideFile(outside);
    QVERIFY(outsideFile.open(QIODevice::WriteOnly | QIODevice::NewOnly));
    QCOMPARE(outsideFile.write("keep"), qint64(4));
    outsideFile.close();
    const auto link = QDir(stale).filePath(QStringLiteral("outside-link"));
    QVERIFY(::symlink(QFile::encodeName(outside).constData(),
                      QFile::encodeName(link).constData()) == 0);

    const auto outsideDirectory =
        runtime_->filePath(QStringLiteral("outside-directory"));
    QVERIFY(QDir().mkdir(outsideDirectory));
    const auto topLevelLink =
        QDir(base).filePath(QStringLiteral("operation-Mn78Op"));
    QVERIFY(::symlink(QFile::encodeName(outsideDirectory).constData(),
                      QFile::encodeName(topLevelLink).constData()) == 0);

    const auto active = makeOperation(QStringLiteral("operation-Ef34Gh"));
    QVERIFY(!active.isEmpty());
    QFile activeLease(QDir(active).filePath(QStringLiteral(".lease")));
    QVERIFY(activeLease.open(QIODevice::ReadWrite));
    QVERIFY(::flock(activeLease.handle(), LOCK_EX | LOCK_NB) == 0);
    QFile activeSentinel(QDir(active).filePath(QStringLiteral("active")));
    QVERIFY(activeSentinel.open(QIODevice::WriteOnly | QIODevice::NewOnly));
    activeSentinel.close();

    const auto unrelated =
        makeOperation(QStringLiteral("operation-not-a-six-character-suffix"));
    QVERIFY(!unrelated.isEmpty());

    const auto bounded = makeOperation(QStringLiteral("operation-Ij56Kl"));
    QVERIFY(!bounded.isEmpty());
    auto nested = bounded;
    for (auto depth = 0; depth < 33; ++depth) {
      nested = QDir(nested).filePath(QStringLiteral("level-%1").arg(depth));
      QVERIFY(QDir().mkdir(nested));
      QVERIFY(QFile::setPermissions(nested, QFileDevice::ReadOwner |
                                                QFileDevice::WriteOwner |
                                                QFileDevice::ExeOwner));
    }

    FakeRclone rclone(successfulScript());
    QVERIFY(rclone.valid());
    ICloudDriveAdapter adapter(rclone.path());
    QSignalSpy completed(&adapter, &ICloudDriveAdapter::completed);
    QSignalSpy failed(&adapter, &ICloudDriveAdapter::failed);
    adapter.check(authenticatedState());
    QTRY_COMPARE_WITH_TIMEOUT(completed.size(), 1, 3000);
    QCOMPARE(failed.size(), 0);
    QVERIFY(!QFileInfo::exists(stale));
    QVERIFY(QFileInfo::exists(outside));
    QVERIFY(QFileInfo::exists(outsideDirectory));
    QVERIFY(QFileInfo(topLevelLink).isSymLink());
    QVERIFY(QFileInfo::exists(active));
    QVERIFY(QFileInfo::exists(unrelated));
    QVERIFY(
        QFileInfo::exists(QDir(bounded).filePath(QStringLiteral(".lease"))));

    activeLease.close();
    adapter.check(authenticatedState());
    QTRY_COMPARE_WITH_TIMEOUT(completed.size(), 2, 3000);
    QCOMPARE(failed.size(), 0);
    QVERIFY(!QFileInfo::exists(active));
    QVERIFY(QFileInfo::exists(outsideDirectory));
    QVERIFY(QFileInfo(topLevelLink).isSymLink());
    QVERIFY(QFileInfo::exists(unrelated));
    QVERIFY(
        QFileInfo::exists(QDir(bounded).filePath(QStringLiteral(".lease"))));
  }

  void refusesMissingOrNonTmpfsRuntimeRoots() {
    EnvironmentGuard runtimeGuard("XDG_RUNTIME_DIR");
    qunsetenv("XDG_RUNTIME_DIR");
    FakeRclone missingRuntimeRclone(successfulScript());
    QVERIFY(missingRuntimeRclone.valid());
    ICloudDriveAdapter missingRuntime(missingRuntimeRclone.path());
    QSignalSpy missingFailure(&missingRuntime, &ICloudDriveAdapter::failed);
    missingRuntime.check(authenticatedState());
    QTRY_COMPARE_WITH_TIMEOUT(missingFailure.size(), 1, 1000);
    QCOMPARE(failure(missingFailure), ICloudDriveError::InvalidState);

    const auto unsafeParent =
        runtime_->filePath(QStringLiteral("group-writable-parent"));
    const auto nestedRuntime =
        QDir(unsafeParent).filePath(QStringLiteral("runtime"));
    QVERIFY(QDir().mkpath(nestedRuntime));
    QVERIFY(QFile::setPermissions(
        unsafeParent, QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                          QFileDevice::ExeOwner | QFileDevice::WriteGroup |
                          QFileDevice::ExeGroup));
    QVERIFY(QFile::setPermissions(nestedRuntime, QFileDevice::ReadOwner |
                                                     QFileDevice::WriteOwner |
                                                     QFileDevice::ExeOwner));
    qputenv("XDG_RUNTIME_DIR", QFile::encodeName(nestedRuntime));
    FakeRclone unsafeAncestorRclone(successfulScript());
    QVERIFY(unsafeAncestorRclone.valid());
    ICloudDriveAdapter unsafeAncestor(unsafeAncestorRclone.path());
    QSignalSpy unsafeAncestorFailure(&unsafeAncestor,
                                     &ICloudDriveAdapter::failed);
    unsafeAncestor.check(authenticatedState());
    QTRY_COMPARE_WITH_TIMEOUT(unsafeAncestorFailure.size(), 1, 1000);
    QCOMPARE(failure(unsafeAncestorFailure), ICloudDriveError::InvalidState);

    QVERIFY(QFile::setPermissions(unsafeParent, QFileDevice::ReadOwner |
                                                    QFileDevice::WriteOwner |
                                                    QFileDevice::ExeOwner));
    QVERIFY(QFile::setPermissions(
        nestedRuntime, QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                           QFileDevice::ExeOwner | QFileDevice::ReadGroup |
                           QFileDevice::ExeGroup));
    FakeRclone unsafeModeRclone(successfulScript());
    QVERIFY(unsafeModeRclone.valid());
    ICloudDriveAdapter unsafeMode(unsafeModeRclone.path());
    QSignalSpy unsafeModeFailure(&unsafeMode, &ICloudDriveAdapter::failed);
    unsafeMode.check(authenticatedState());
    QTRY_COMPARE_WITH_TIMEOUT(unsafeModeFailure.size(), 1, 1000);
    QCOMPARE(failure(unsafeModeFailure), ICloudDriveError::InvalidState);

    QTemporaryDir diskRuntime(QDir::currentPath() +
                              QStringLiteral("/icloud-disk-runtime-XXXXXX"));
    QVERIFY(diskRuntime.isValid());
    QVERIFY(QFile::setPermissions(
        diskRuntime.path(), QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                                QFileDevice::ExeOwner));
    struct statfs filesystem{};
    const auto encoded = QFile::encodeName(diskRuntime.path());
    QVERIFY(::statfs(encoded.constData(), &filesystem) == 0);
    if (static_cast<unsigned long>(filesystem.f_type) ==
        static_cast<unsigned long>(TMPFS_MAGIC))
      QSKIP(
          "The source checkout is on tmpfs; no non-tmpfs fixture is available");
    qputenv("XDG_RUNTIME_DIR", encoded);
    FakeRclone diskRuntimeRclone(successfulScript());
    QVERIFY(diskRuntimeRclone.valid());
    ICloudDriveAdapter diskBacked(diskRuntimeRclone.path());
    QSignalSpy diskFailure(&diskBacked, &ICloudDriveAdapter::failed);
    diskBacked.check(authenticatedState());
    QTRY_COMPARE_WITH_TIMEOUT(diskFailure.size(), 1, 1000);
    QCOMPARE(failure(diskFailure), ICloudDriveError::InvalidState);
  }

  void boundsOutputTimesOutAndCancelsWithoutCompletion() {
    FakeRclone flood("#!/bin/sh\nset -eu\ni=0\nwhile [ \"$i\" -lt 2048 ]; do "
                     "printf X; i=$((i + 1)); done\n");
    QVERIFY(flood.valid());
    ICloudDriveAdapter bounded({.executablePath = flood.path(),
                                .versionTimeoutMs = 1000,
                                .maximumOutputBytes = 256});
    QSignalSpy boundedFailure(&bounded, &ICloudDriveAdapter::failed);
    bounded.check(authenticatedState());
    QTRY_COMPARE_WITH_TIMEOUT(boundedFailure.size(), 1, 2000);
    QCOMPARE(failure(boundedFailure), ICloudDriveError::InvalidResponse);

    FakeRclone stalled("#!/bin/sh\nset -eu\n/usr/bin/sleep 5\n");
    QVERIFY(stalled.valid());
    ICloudDriveAdapter timedOut(
        {.executablePath = stalled.path(), .versionTimeoutMs = 40});
    QSignalSpy timeoutFailure(&timedOut, &ICloudDriveAdapter::failed);
    timedOut.check(authenticatedState());
    QTRY_COMPARE_WITH_TIMEOUT(timeoutFailure.size(), 1, 1500);
    QCOMPARE(failure(timeoutFailure), ICloudDriveError::TimedOut);

    ICloudDriveAdapter cancelled(
        {.executablePath = stalled.path(), .versionTimeoutMs = 1000});
    QSignalSpy cancelledFailure(&cancelled, &ICloudDriveAdapter::failed);
    QSignalSpy cancelledSuccess(&cancelled, &ICloudDriveAdapter::completed);
    cancelled.check(authenticatedState());
    QVERIFY(cancelled.busy());
    cancelled.cancel();
    QVERIFY(!cancelled.busy());
    QTest::qWait(150);
    QCOMPARE(cancelledFailure.size(), 0);
    QCOMPARE(cancelledSuccess.size(), 0);

    QTemporaryDir cancellationRecords(
        QDir::currentPath() + QStringLiteral("/icloud-cancel-records-XXXXXX"));
    QVERIFY(cancellationRecords.isValid());
    const auto startedMarker =
        cancellationRecords.filePath(QStringLiteral("started"));
    const auto descendantMarker =
        cancellationRecords.filePath(QStringLiteral("descendant"));
    const auto privateHomeRecord =
        cancellationRecords.filePath(QStringLiteral("home"));
    const auto cancellationScript =
        QByteArrayLiteral("#!/bin/sh\nset -eu\nprintf '%s\\n' \"$HOME\" > ") +
        shellQuote(privateHomeRecord) + QByteArrayLiteral("\n/usr/bin/touch ") +
        shellQuote(startedMarker) +
        QByteArrayLiteral("\n( /usr/bin/sleep 0.25; /usr/bin/touch ") +
        shellQuote(descendantMarker) +
        QByteArrayLiteral(" ) &\n/usr/bin/sleep 5\n");
    FakeRclone descendant(cancellationScript);
    QVERIFY(descendant.valid());
    ICloudDriveAdapter contained(
        {.executablePath = descendant.path(), .versionTimeoutMs = 2000});
    contained.check(authenticatedState());
    QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(startedMarker), 1000);
    contained.cancel();
    QFile privateHomeFile(privateHomeRecord);
    QVERIFY(privateHomeFile.open(QIODevice::ReadOnly));
    const auto privateHome =
        QString::fromUtf8(privateHomeFile.readAll()).trimmed();
    QTest::qWait(400);
    QVERIFY(!QFileInfo::exists(descendantMarker));
    QVERIFY(!QFileInfo::exists(privateHome));
  }

private:
  bool runtimeWasSet_ = false;
  QByteArray originalRuntime_;
  std::unique_ptr<QTemporaryDir> runtime_;
};

QTEST_GUILESS_MAIN(ICloudDriveAdapterTest)
#include "icloud_drive_adapter_test.moc"
