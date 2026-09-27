#include "accountsd/proton_drive_companion.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <unistd.h>

using HyprShelld::ProtonDriveCompanion;
using HyprShelld::ProtonDriveCompanionResult;

namespace {

constexpr auto rootUid = "ABCDEFGHIJKLMNOPQRSTUV~abcdefghijklmnopqrstuv";

QByteArray versionBranch(const QByteArray &version = "0.8.0", const QByteArray &sdkVersion = "0.21.0",
                         const QByteArray &status = {})
{
    return "if [ \"$#\" -eq 1 ] && [ \"$1\" = version ]; then\n"
           "  printf '%s\\n' 'Proton Drive CLI cli-drive@"
           + version
           + "'\n"
             "  printf '%s\\n' 'Proton Drive SDK js@"
           + sdkVersion + "'\n" + status
           + "  exit 0\n"
             "fi\n";
}

QByteArray environmentChecks()
{
    return "[ \"${PROTON_DRIVE_CREDENTIALS_STORE-}\" = keychain ] || exit 81\n"
           "[ \"${PROTON_DRIVE_LOG_LEVEL-}\" = ERROR ] || exit 82\n"
           "[ \"${PROTON_DRIVE_CACHE_DIR+x}\" != x ] || exit 83\n"
           "[ \"${LD_PRELOAD+x}\" != x ] || exit 84\n"
           "[ \"${LD_LIBRARY_PATH+x}\" != x ] || exit 85\n"
           "[ \"${NODE_OPTIONS+x}\" != x ] || exit 86\n"
           "[ \"${SSLKEYLOGFILE+x}\" != x ] || exit 87\n"
           "[ \"${NODE_TLS_REJECT_UNAUTHORIZED+x}\" != x ] || exit 89\n"
           "[ \"${NODE_EXTRA_CA_CERTS+x}\" != x ] || exit 90\n"
           "[ \"${NODE_DEBUG+x}\" != x ] || exit 91\n"
           "[ \"${NODE_V8_COVERAGE+x}\" != x ] || exit 92\n"
           "[ \"${NODE_REDIRECT_WARNINGS+x}\" != x ] || exit 93\n"
           "[ \"${SSL_CERT_FILE+x}\" != x ] || exit 94\n"
           "[ \"${SSL_CERT_DIR+x}\" != x ] || exit 95\n"
           "[ \"${OPENSSL_CONF+x}\" != x ] || exit 96\n"
           "[ \"${OPENSSL_MODULES+x}\" != x ] || exit 97\n"
           "[ \"${PATH-}\" = /usr/bin ] || exit 98\n";
}

QByteArray successfulScript()
{
    return "#!/bin/sh\nset -eu\n" + environmentChecks() + versionBranch()
           + "if [ \"$#\" -eq 4 ] && [ \"$1\" = filesystem ] && "
             "[ \"$2\" = info ] && [ \"$3\" = /my-files ] && "
             "[ \"$4\" = --json ]; then\n"
             "  printf '%s\\n' '{\"uid\":\""
           + QByteArray(rootUid)
           + "\",\"type\":\"folder\",\"name\":{\"ok\":true,\"value\":\"PRIVATE "
             "NAME\"},"
             "\"ownedBy\":{\"email\":\"private@example.test\"}}'\n"
             "  exit 0\n"
             "fi\n"
             "exit 88\n";
}

class FakeCli final {
  public:
    explicit FakeCli(const QByteArray &script)
        : directory_(QDir::currentPath() + QStringLiteral("/proton-drive-test-XXXXXX"))
    {
        if (!directory_.isValid())
            return;
        path_ = directory_.filePath(QStringLiteral("proton-drive"));
        QFile file(path_);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) || file.write(script) != script.size()
            || !file.flush()) {
            path_.clear();
            return;
        }
        file.close();
        if (!QFile::setPermissions(path_, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner))
            path_.clear();
    }

    [[nodiscard]] bool valid() const { return !path_.isEmpty(); }
    [[nodiscard]] QString path() const { return path_; }
    [[nodiscard]] QString directoryPath() const { return directory_.path(); }

    bool append(const QByteArray &bytes)
    {
        QFile file(path_);
        return file.open(QIODevice::WriteOnly | QIODevice::Append) && file.write(bytes) == bytes.size() && file.flush();
    }

  private:
    QTemporaryDir directory_;
    QString path_;
};

class EnvironmentGuard final {
  public:
    explicit EnvironmentGuard(const QByteArray &name)
        : name_(name), existed_(qEnvironmentVariableIsSet(name.constData())), value_(qgetenv(name.constData()))
    {
    }
    ~EnvironmentGuard()
    {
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

QString failureCode(QSignalSpy &failed)
{
    return failed.isEmpty() ? QString{} : failed.constFirst().constFirst().toString();
}

} // namespace

class ProtonDriveCompanionTest final : public QObject {
    Q_OBJECT
  private slots:
    void qualifiesAndChecksExistingSessionWithoutLeakingMetadata()
    {
        EnvironmentGuard credentialStore("PROTON_DRIVE_CREDENTIALS_STORE");
        EnvironmentGuard cacheDirectory("PROTON_DRIVE_CACHE_DIR");
        EnvironmentGuard preload("LD_PRELOAD");
        EnvironmentGuard libraryPath("LD_LIBRARY_PATH");
        EnvironmentGuard nodeOptions("NODE_OPTIONS");
        EnvironmentGuard keyLog("SSLKEYLOGFILE");
        EnvironmentGuard tlsDisabled("NODE_TLS_REJECT_UNAUTHORIZED");
        EnvironmentGuard extraCa("NODE_EXTRA_CA_CERTS");
        EnvironmentGuard nodeDebug("NODE_DEBUG");
        EnvironmentGuard coverage("NODE_V8_COVERAGE");
        EnvironmentGuard warnings("NODE_REDIRECT_WARNINGS");
        EnvironmentGuard certificateFile("SSL_CERT_FILE");
        EnvironmentGuard certificateDirectory("SSL_CERT_DIR");
        EnvironmentGuard opensslConfiguration("OPENSSL_CONF");
        EnvironmentGuard opensslModules("OPENSSL_MODULES");
        EnvironmentGuard path("PATH");
        qputenv("PROTON_DRIVE_CREDENTIALS_STORE", "unsafe_file");
        qputenv("PROTON_DRIVE_CACHE_DIR", "/private/cache");
        qputenv("LD_PRELOAD", "/private/library.so");
        qputenv("LD_LIBRARY_PATH", "/private/libraries");
        qputenv("NODE_OPTIONS", "--require=/private/hook.js");
        qputenv("SSLKEYLOGFILE", "/private/tls.keys");
        qputenv("NODE_TLS_REJECT_UNAUTHORIZED", "0");
        qputenv("NODE_EXTRA_CA_CERTS", "/private/attacker-ca.pem");
        qputenv("NODE_DEBUG", "http,tls");
        qputenv("NODE_V8_COVERAGE", "/private/coverage");
        qputenv("NODE_REDIRECT_WARNINGS", "/private/warnings");
        qputenv("SSL_CERT_FILE", "/private/attacker-ca.pem");
        qputenv("SSL_CERT_DIR", "/private/attacker-ca-directory");
        qputenv("OPENSSL_CONF", "/private/openssl.cnf");
        qputenv("OPENSSL_MODULES", "/private/modules");
        qputenv("PATH", "/private/bin");

        FakeCli cli(successfulScript());
        QVERIFY(cli.valid());
        ProtonDriveCompanion companion(cli.path());
        QVERIFY(companion.available());
        QVERIFY(companion.qualifiedVersion().isEmpty());
        QSignalSpy checked(&companion, &ProtonDriveCompanion::checked);
        QSignalSpy failed(&companion, &ProtonDriveCompanion::failed);
        companion.checkSession();
        QVERIFY(companion.busy());
        QTRY_COMPARE_WITH_TIMEOUT(checked.size(), 1, 3000);
        QCOMPARE(failed.size(), 0);
        QVERIFY(!companion.busy());
        QCOMPARE(companion.qualifiedVersion(), QStringLiteral("0.8.0"));

        const auto result = qvariant_cast<ProtonDriveCompanionResult>(checked.constFirst().constFirst());
        QCOMPARE(result.version, QStringLiteral("0.8.0"));
        QCOMPARE(result.sessionOwnerUid, quint64(::geteuid()));
        QCOMPARE(result.sessionSlot, QStringLiteral("auth-session"));
        QCOMPARE(result.displayName, QStringLiteral("Proton Drive"));
        QCOMPARE(result.resourceId, QString::fromLatin1(rootUid));
        const auto projected = result.version + result.sessionSlot + result.displayName + result.resourceId;
        QVERIFY(!projected.contains(QStringLiteral("PRIVATE NAME")));
        QVERIFY(!projected.contains(QStringLiteral("private@example.test")));
    }

    void acceptsTheOfficialBoundedBuildIdentifiers()
    {
        FakeCli cli("#!/bin/sh\nset -eu\n" + versionBranch("0.8.0+06e8c605", "0.21.0+06e8c605")
                    + "if [ \"$1\" = filesystem ]; then\n"
                      "  printf '%s\\n' '{\"uid\":\""
                    + QByteArray(rootUid)
                    + "\",\"type\":\"folder\"}'\n"
                      "  exit 0\n"
                      "fi\n"
                      "exit 88\n");
        QVERIFY(cli.valid());
        ProtonDriveCompanion companion(cli.path());
        QSignalSpy checked(&companion, &ProtonDriveCompanion::checked);
        QSignalSpy failed(&companion, &ProtonDriveCompanion::failed);
        companion.checkSession();
        QTRY_COMPARE_WITH_TIMEOUT(checked.size(), 1, 3000);
        QCOMPARE(failed.size(), 0);
        QCOMPARE(companion.qualifiedVersion(), QStringLiteral("0.8.0"));
    }

    void acceptsOnlyOfficialVersionStatusForms_data()
    {
        QTest::addColumn<QByteArray>("status");
        QTest::newRow("latest") << QByteArray("  printf '%s\\n' 'You are running the latest version.'\n");
        QTest::newRow("update-available")
            << QByteArray("  printf '%s\\n' 'A newer version is available: 0.9.0 (you have 0.8.0).'\n"
                          "  printf '%s\\n' 'Download at https://proton.me/download/drive/cli/index.html'\n");
    }

    void acceptsOnlyOfficialVersionStatusForms()
    {
        QFETCH(QByteArray, status);
        FakeCli cli("#!/bin/sh\nset -eu\n" + versionBranch("0.8.0", "0.21.0", status)
                    + "if [ \"$1\" = filesystem ]; then\n"
                      "  printf '%s\\n' '{\"uid\":\""
                    + QByteArray(rootUid)
                    + "\",\"type\":\"folder\"}'\n"
                      "  exit 0\n"
                      "fi\n"
                      "exit 88\n");
        QVERIFY(cli.valid());
        ProtonDriveCompanion companion(cli.path());
        QSignalSpy checked(&companion, &ProtonDriveCompanion::checked);
        QSignalSpy failed(&companion, &ProtonDriveCompanion::failed);
        companion.checkSession();
        QTRY_COMPARE_WITH_TIMEOUT(checked.size(), 1, 3000);
        QCOMPARE(failed.size(), 0);
    }

    void rejectsUnknownVersionOutputAndStandardError()
    {
        FakeCli unknown("#!/bin/sh\nset -eu\n" + versionBranch("0.8.0", "0.21.0", "  printf '%s\\n' 'unknown status'\n")
                        + "exit 88\n");
        QVERIFY(unknown.valid());
        ProtonDriveCompanion unknownCompanion(unknown.path());
        QSignalSpy unknownFailure(&unknownCompanion, &ProtonDriveCompanion::failed);
        unknownCompanion.checkSession();
        QTRY_COMPARE_WITH_TIMEOUT(unknownFailure.size(), 1, 2000);
        QCOMPARE(failureCode(unknownFailure), QStringLiteral("unsupported-version"));

        FakeCli warning("#!/bin/sh\nset -eu\n"
                        "if [ \"$1\" = version ]; then\n"
                        "  printf '%s\\n' 'Proton Drive CLI cli-drive@0.8.0'\n"
                        "  printf '%s\\n' 'Proton Drive SDK js@0.21.0'\n"
                        "  printf '%s\\n' 'warning' >&2\n"
                        "  exit 0\n"
                        "fi\n"
                        "exit 88\n");
        QVERIFY(warning.valid());
        ProtonDriveCompanion warningCompanion(warning.path());
        QSignalSpy warningFailure(&warningCompanion, &ProtonDriveCompanion::failed);
        warningCompanion.checkSession();
        QTRY_COMPARE_WITH_TIMEOUT(warningFailure.size(), 1, 2000);
        QCOMPARE(failureCode(warningFailure), QStringLiteral("unsupported-version"));
    }

    void rejectsMissingUnsafeAndChangedExecutables()
    {
        FakeCli safe(successfulScript());
        QVERIFY(safe.valid());

        ProtonDriveCompanion missing(safe.directoryPath() + QStringLiteral("/does-not-exist"));
        QVERIFY(!missing.available());
        QSignalSpy missingFailure(&missing, &ProtonDriveCompanion::failed);
        missing.checkSession();
        QTRY_COMPARE_WITH_TIMEOUT(missingFailure.size(), 1, 1000);
        QCOMPARE(failureCode(missingFailure), QStringLiteral("companion-unavailable"));

        FakeCli unsafe(successfulScript());
        QVERIFY(unsafe.valid());
        QVERIFY(QFile::setPermissions(unsafe.path(), QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                                         | QFileDevice::ExeOwner | QFileDevice::WriteGroup));
        ProtonDriveCompanion rejected(unsafe.path());
        QVERIFY(!rejected.available());
        QSignalSpy rejectedFailure(&rejected, &ProtonDriveCompanion::failed);
        rejected.checkSession();
        QTRY_COMPARE_WITH_TIMEOUT(rejectedFailure.size(), 1, 1000);
        QCOMPARE(failureCode(rejectedFailure), QStringLiteral("unsafe-executable"));

        ProtonDriveCompanion changed(safe.path());
        QVERIFY(changed.available());
        QVERIFY(safe.append("# replaced after qualification\n"));
        QVERIFY(!changed.available());
        QSignalSpy changedFailure(&changed, &ProtonDriveCompanion::failed);
        changed.checkSession();
        QTRY_COMPARE_WITH_TIMEOUT(changedFailure.size(), 1, 1000);
        QCOMPARE(failureCode(changedFailure), QStringLiteral("executable-changed"));
    }

    void rejectsExecutablesChangedDuringEitherCommand()
    {
        FakeCli versionChanged("#!/bin/sh\nset -eu\n"
                               "if [ \"$1\" = version ]; then\n"
                               "  touch \"$0\"\n"
                               "  printf '%s\\n' 'Proton Drive CLI cli-drive@0.8.0'\n"
                               "  printf '%s\\n' 'Proton Drive SDK js@0.21.0'\n"
                               "  exit 0\n"
                               "fi\n"
                               "exit 88\n");
        QVERIFY(versionChanged.valid());
        ProtonDriveCompanion changedDuringVersion(versionChanged.path());
        QSignalSpy versionFailure(&changedDuringVersion, &ProtonDriveCompanion::failed);
        changedDuringVersion.checkSession();
        QTRY_COMPARE_WITH_TIMEOUT(versionFailure.size(), 1, 2000);
        QCOMPARE(failureCode(versionFailure), QStringLiteral("executable-changed"));

        FakeCli rootChanged("#!/bin/sh\nset -eu\n" + versionBranch()
                            + "if [ \"$1\" = filesystem ]; then\n"
                              "  touch \"$0\"\n"
                              "  printf '%s\\n' '{\"uid\":\""
                            + QByteArray(rootUid)
                            + "\",\"type\":\"folder\"}'\n"
                              "  exit 0\n"
                              "fi\n"
                              "exit 88\n");
        QVERIFY(rootChanged.valid());
        ProtonDriveCompanion changedDuringRoot(rootChanged.path());
        QSignalSpy rootFailure(&changedDuringRoot, &ProtonDriveCompanion::failed);
        changedDuringRoot.checkSession();
        QTRY_COMPARE_WITH_TIMEOUT(rootFailure.size(), 1, 2000);
        QCOMPARE(failureCode(rootFailure), QStringLiteral("executable-changed"));
    }

    void rejectsUnsupportedVersionAndMalformedRootMetadata()
    {
        FakeCli future("#!/bin/sh\nset -eu\n" + versionBranch("0.8.1") + "exit 88\n");
        QVERIFY(future.valid());
        ProtonDriveCompanion unsupported(future.path());
        QSignalSpy unsupportedFailure(&unsupported, &ProtonDriveCompanion::failed);
        unsupported.checkSession();
        QTRY_COMPARE_WITH_TIMEOUT(unsupportedFailure.size(), 1, 2000);
        QCOMPARE(failureCode(unsupportedFailure), QStringLiteral("unsupported-version"));
        QVERIFY(unsupported.qualifiedVersion().isEmpty());

        FakeCli unboundedBuild("#!/bin/sh\nset -eu\n" + versionBranch("0.8.0+PRIVATE", "0.21.0+PRIVATE") + "exit 88\n");
        QVERIFY(unboundedBuild.valid());
        ProtonDriveCompanion rejectedBuild(unboundedBuild.path());
        QSignalSpy rejectedBuildFailure(&rejectedBuild, &ProtonDriveCompanion::failed);
        rejectedBuild.checkSession();
        QTRY_COMPARE_WITH_TIMEOUT(rejectedBuildFailure.size(), 1, 2000);
        QCOMPARE(failureCode(rejectedBuildFailure), QStringLiteral("unsupported-version"));

        FakeCli malformed("#!/bin/sh\nset -eu\n" + versionBranch()
                          + "if [ \"$1\" = filesystem ]; then\n"
                            "  printf '%s\\n' '{\"uid\":\"PRIVATE\",\"type\":\"folder\"}'\n"
                            "  exit 0\n"
                            "fi\n"
                            "exit 88\n");
        QVERIFY(malformed.valid());
        ProtonDriveCompanion invalid(malformed.path());
        QSignalSpy invalidFailure(&invalid, &ProtonDriveCompanion::failed);
        invalid.checkSession();
        QTRY_COMPARE_WITH_TIMEOUT(invalidFailure.size(), 1, 2000);
        QCOMPARE(failureCode(invalidFailure), QStringLiteral("invalid-response"));
    }

    void classifiesOnlyTheExactLoggedOutDiagnostic()
    {
        const auto loggedOut = [](const QByteArray &diagnostic) {
            return "#!/bin/sh\nset -eu\n" + versionBranch()
                   + "if [ \"$1\" = filesystem ]; then\n"
                     "  printf '%s\\n' '"
                   + diagnostic
                   + "' >&2\n"
                     "  exit 1\n"
                     "fi\n"
                     "exit 88\n";
        };

        FakeCli exact(loggedOut("You need to login first"));
        QVERIFY(exact.valid());
        ProtonDriveCompanion disconnected(exact.path());
        QSignalSpy disconnectedFailure(&disconnected, &ProtonDriveCompanion::failed);
        disconnected.checkSession();
        QTRY_COMPARE_WITH_TIMEOUT(disconnectedFailure.size(), 1, 2000);
        QCOMPARE(failureCode(disconnectedFailure), QStringLiteral("session-not-connected"));
        QCOMPARE(disconnected.qualifiedVersion(), QStringLiteral("0.8.0"));

        FakeCli unknown(loggedOut("You need to login first: PRIVATE FAILURE"));
        QVERIFY(unknown.valid());
        ProtonDriveCompanion unavailable(unknown.path());
        QSignalSpy unavailableFailure(&unavailable, &ProtonDriveCompanion::failed);
        unavailable.checkSession();
        QTRY_COMPARE_WITH_TIMEOUT(unavailableFailure.size(), 1, 2000);
        QCOMPARE(failureCode(unavailableFailure), QStringLiteral("session-unavailable"));
        QVERIFY(!failureCode(unavailableFailure).contains(QStringLiteral("PRIVATE")));
    }

    void successfulStagesTerminateDescendants()
    {
        QTemporaryDir markers(QDir::currentPath() + QStringLiteral("/proton-drive-markers-XXXXXX"));
        QVERIFY(markers.isValid());
        const auto versionMarker = markers.filePath(QStringLiteral("version-survived"));
        const auto rootMarker = markers.filePath(QStringLiteral("root-survived"));
        FakeCli cli("#!/bin/sh\nset -eu\n"
                    "if [ \"$1\" = version ]; then\n"
                    "  ( sleep 0.25; touch '"
                    + QFile::encodeName(versionMarker) + "' ) >/dev/null 2>&1 &\n" + versionBranch()
                    + "fi\n"
                      "if [ \"$1\" = filesystem ]; then\n"
                      "  ( sleep 0.25; touch '"
                    + QFile::encodeName(rootMarker)
                    + "' ) >/dev/null 2>&1 &\n"
                      "  printf '%s\\n' '{\"uid\":\""
                    + QByteArray(rootUid)
                    + "\",\"type\":\"folder\"}'\n"
                      "  exit 0\n"
                      "fi\n"
                      "exit 88\n");
        QVERIFY(cli.valid());

        ProtonDriveCompanion companion(cli.path());
        QSignalSpy checked(&companion, &ProtonDriveCompanion::checked);
        QSignalSpy failed(&companion, &ProtonDriveCompanion::failed);
        companion.checkSession();
        QTRY_COMPARE_WITH_TIMEOUT(checked.size(), 1, 3000);
        QCOMPARE(failed.size(), 0);
        QTest::qWait(400);
        QVERIFY(!QFileInfo::exists(versionMarker));
        QVERIFY(!QFileInfo::exists(rootMarker));
    }

    void boundsOutputTimesOutAndCancelsWithoutCompletion()
    {
        FakeCli flood("#!/bin/sh\nset -eu\n"
                      "i=0\n"
                      "while [ \"$i\" -lt 2048 ]; do printf X; i=$((i + 1)); done\n");
        QVERIFY(flood.valid());
        ProtonDriveCompanion bounded({.executablePath = flood.path(),
                                      .versionTimeoutMs = 1000,
                                      .sessionTimeoutMs = 1000,
                                      .maximumOutputBytes = 128});
        QSignalSpy boundedFailure(&bounded, &ProtonDriveCompanion::failed);
        bounded.checkSession();
        QTRY_COMPARE_WITH_TIMEOUT(boundedFailure.size(), 1, 2000);
        QCOMPARE(failureCode(boundedFailure), QStringLiteral("invalid-response"));

        FakeCli stalled("#!/bin/sh\nset -eu\nsleep 5\n");
        QVERIFY(stalled.valid());
        ProtonDriveCompanion timedOut({.executablePath = stalled.path(),
                                       .versionTimeoutMs = 40,
                                       .sessionTimeoutMs = 40,
                                       .maximumOutputBytes = 1024});
        QSignalSpy timeoutFailure(&timedOut, &ProtonDriveCompanion::failed);
        timedOut.checkSession();
        QTRY_COMPARE_WITH_TIMEOUT(timeoutFailure.size(), 1, 1500);
        QCOMPARE(failureCode(timeoutFailure), QStringLiteral("timed-out"));

        ProtonDriveCompanion cancelled({.executablePath = stalled.path(),
                                        .versionTimeoutMs = 1000,
                                        .sessionTimeoutMs = 1000,
                                        .maximumOutputBytes = 1024});
        QSignalSpy cancelledFailure(&cancelled, &ProtonDriveCompanion::failed);
        QSignalSpy cancelledSuccess(&cancelled, &ProtonDriveCompanion::checked);
        cancelled.checkSession();
        QVERIFY(cancelled.busy());
        cancelled.cancel();
        QVERIFY(!cancelled.busy());
        QTest::qWait(150);
        QCOMPARE(cancelledFailure.size(), 0);
        QCOMPARE(cancelledSuccess.size(), 0);
    }
};

QTEST_GUILESS_MAIN(ProtonDriveCompanionTest)
#include "proton_drive_companion_test.moc"
