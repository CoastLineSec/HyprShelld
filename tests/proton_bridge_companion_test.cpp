#include "accountsd/proton_bridge_companion.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

#include <unistd.h>

using namespace HyprShelld::Accounts;

namespace {

QString temporaryDirectoryTemplate() { return QDir::currentPath() + QStringLiteral("/proton-bridge-companion-XXXXXX"); }

QString writeExecutable(const QString &directory, const QByteArray &body, QFileDevice::Permissions extra = {})
{
    const auto path = directory + QStringLiteral("/protonmail-bridge-core");
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) || file.write("#!/bin/sh\n") != 10
        || file.write(body) != body.size() || !file.flush())
        return {};
    file.close();
    const auto permissions = QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner | extra;
    if (!QFile::setPermissions(path, permissions))
        return {};
    return path;
}

ProtonBridgeCompanionResult takeResult(QSignalSpy &spy, int timeout = 3000)
{
    if (spy.isEmpty() && !spy.wait(timeout))
        return {};
    const auto arguments = spy.takeFirst();
    if (arguments.size() != 1)
        return {};
    return qvariant_cast<ProtonBridgeCompanionResult>(arguments.constFirst());
}

} // namespace

class ProtonBridgeCompanionTest final : public QObject {
    Q_OBJECT

  private slots:
    void supportedVersions_data()
    {
        QTest::addColumn<QString>("version");
        QTest::newRow("arch-local") << QStringLiteral("3.26.0");
        QTest::newRow("patch-release") << QStringLiteral("3.27.3");
        QTest::newRow("later-minor") << QStringLiteral("3.28.0");
        QTest::newRow("three-digit-minor") << QStringLiteral("3.100.1");
        QTest::newRow("arch-current") << QStringLiteral("3.27.0");
    }

    void supportedVersions()
    {
        QFETCH(QString, version);
        QTemporaryDir directory(temporaryDirectoryTemplate());
        QVERIFY(directory.isValid());
        const auto executable = writeExecutable(
            directory.path(), QByteArray("[ \"$1\" = \"--version\" ] || exit 64\nprintf '")
                                  + QByteArray("Proton Mail Bridge ") + version.toLatin1() + QByteArray("\\n'\n"));
        QVERIFY(!executable.isEmpty());

        ProtonBridgeCompanion companion(executable);
        QSignalSpy spy(&companion, &ProtonBridgeCompanion::qualificationFinished);
        QVERIFY(spy.isValid());
        QVERIFY(companion.available());
        companion.qualify(static_cast<uint>(geteuid()));
        const auto result = takeResult(spy);

        QCOMPARE(result.error, ProtonBridgeCompanionError::None);
        QCOMPARE(result.version, version);
        QCOMPARE(result.sessionOwnerUid, static_cast<uint>(geteuid()));
        QCOMPARE(result.sessionSlot, QStringLiteral("default"));
        QCOMPARE(result.displayName, QStringLiteral("Proton Mail Bridge"));
        QVERIFY(companion.available());
        QCOMPARE(companion.qualifiedVersion(), version);
        QVERIFY(!companion.busy());
    }

    void missingAndUnsafeExecutablesFailBeforeDispatch()
    {
        QTemporaryDir directory(temporaryDirectoryTemplate());
        QVERIFY(directory.isValid());
        {
            ProtonBridgeCompanion companion(directory.path() + QStringLiteral("/missing"));
            QSignalSpy spy(&companion, &ProtonBridgeCompanion::qualificationFinished);
            companion.qualify(static_cast<uint>(geteuid()));
            const auto result = takeResult(spy);
            QCOMPARE(result.error, ProtonBridgeCompanionError::NotInstalled);
            QVERIFY(result.version.isEmpty());
            QCOMPARE(result.sessionOwnerUid, 0U);
            QVERIFY(result.sessionSlot.isEmpty());
            QVERIFY(result.displayName.isEmpty());
        }

        const auto executable = writeExecutable(directory.path(), QByteArray("printf 'Proton Mail Bridge 3.27.0\\n'\n"),
                                                QFileDevice::WriteGroup);
        QVERIFY(!executable.isEmpty());
        ProtonBridgeCompanion companion(executable);
        QSignalSpy spy(&companion, &ProtonBridgeCompanion::qualificationFinished);
        companion.qualify(static_cast<uint>(geteuid()));
        QCOMPARE(takeResult(spy).error, ProtonBridgeCompanionError::UnsafeExecutable);
    }

    void writableParentIsNeverTrustedOrExecuted()
    {
        QTemporaryDir directory(temporaryDirectoryTemplate());
        QVERIFY(directory.isValid());
        const auto marker = directory.path() + QStringLiteral("/started");
        const auto executable =
            writeExecutable(directory.path(), QByteArray("touch '") + QFile::encodeName(marker)
                                                  + QByteArray("'\nprintf 'Proton Mail Bridge 3.27.0\\n'\n"));
        QVERIFY(!executable.isEmpty());
        QVERIFY(QFile::setPermissions(directory.path(), QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                                            | QFileDevice::ExeOwner | QFileDevice::WriteGroup));

        ProtonBridgeCompanion companion(executable);
        QSignalSpy spy(&companion, &ProtonBridgeCompanion::qualificationFinished);
        QVERIFY(!companion.available());
        companion.qualify(static_cast<uint>(geteuid()));
        QCOMPARE(takeResult(spy).error, ProtonBridgeCompanionError::UnsafeExecutable);
        QVERIFY(!QFileInfo::exists(marker));
    }

    void symlinkIsNeverExecuted()
    {
        QTemporaryDir directory(temporaryDirectoryTemplate());
        QVERIFY(directory.isValid());
        const auto executable =
            writeExecutable(directory.path(), QByteArray("printf 'Proton Mail Bridge 3.27.0\\n'\n"));
        QVERIFY(!executable.isEmpty());
        const auto link = directory.path() + QStringLiteral("/bridge-link");
        QVERIFY(::symlink(QFile::encodeName(executable).constData(), QFile::encodeName(link).constData()) == 0);

        ProtonBridgeCompanion companion(link);
        QSignalSpy spy(&companion, &ProtonBridgeCompanion::qualificationFinished);
        companion.qualify(static_cast<uint>(geteuid()));
        QCOMPARE(takeResult(spy).error, ProtonBridgeCompanionError::UnsafeExecutable);
    }

    void sessionOwnerMismatchNeverRunsTheExecutable()
    {
        QTemporaryDir directory(temporaryDirectoryTemplate());
        QVERIFY(directory.isValid());
        const auto marker = directory.path() + QStringLiteral("/started");
        const auto executable =
            writeExecutable(directory.path(), QByteArray("touch '") + QFile::encodeName(marker)
                                                  + QByteArray("'\nprintf 'Proton Mail Bridge 3.27.0\\n'\n"));
        QVERIFY(!executable.isEmpty());

        ProtonBridgeCompanion companion(executable);
        QSignalSpy spy(&companion, &ProtonBridgeCompanion::qualificationFinished);
        companion.qualify(static_cast<uint>(geteuid()) ^ 1U);
        QCOMPARE(takeResult(spy).error, ProtonBridgeCompanionError::SessionOwnerMismatch);
        QVERIFY(!QFileInfo::exists(marker));
    }

    void outputAndVersionGrammarAreClosed_data()
    {
        QTest::addColumn<QByteArray>("output");
        QTest::addColumn<ProtonBridgeCompanionError>("expected");
        QTest::newRow("older") << QByteArray("Proton Mail Bridge 3.25.99\\n")
                               << ProtonBridgeCompanionError::UnsupportedVersion;
        QTest::newRow("candidate") << QByteArray("Proton Mail Bridge 3.27.3-rc1\\n")
                                   << ProtonBridgeCompanionError::MalformedVersion;
        QTest::newRow("unsupported") << QByteArray("Proton Mail Bridge 4.0.0\\n")
                                     << ProtonBridgeCompanionError::UnsupportedVersion;
        QTest::newRow("new-major-with-matching-minor") << QByteArray("Proton Mail Bridge 4.26.0\\n")
                                                       << ProtonBridgeCompanionError::UnsupportedVersion;
        QTest::newRow("prefix") << QByteArray("Bridge 3.27.0\\n") << ProtonBridgeCompanionError::MalformedVersion;
        QTest::newRow("suffix") << QByteArray("Proton Mail Bridge 3.27.0 extra\\n")
                                << ProtonBridgeCompanionError::MalformedVersion;
        QTest::newRow("multiple-lines") << QByteArray("Proton Mail Bridge 3.27.0\\nsecret\\n")
                                        << ProtonBridgeCompanionError::MalformedVersion;
        QTest::newRow("leading-zero") << QByteArray("Proton Mail Bridge 03.27.0\\n")
                                      << ProtonBridgeCompanionError::MalformedVersion;
    }

    void outputAndVersionGrammarAreClosed()
    {
        QFETCH(QByteArray, output);
        QFETCH(ProtonBridgeCompanionError, expected);
        QTemporaryDir directory(temporaryDirectoryTemplate());
        QVERIFY(directory.isValid());
        QByteArray escaped = output;
        escaped.replace("'", "'\\''");
        const auto executable = writeExecutable(directory.path(), QByteArray("printf '") + escaped + QByteArray("'\n"));
        QVERIFY(!executable.isEmpty());

        ProtonBridgeCompanion companion(executable);
        QSignalSpy spy(&companion, &ProtonBridgeCompanion::qualificationFinished);
        companion.qualify(static_cast<uint>(geteuid()));
        QCOMPARE(takeResult(spy).error, expected);
        QVERIFY(companion.available());
        QVERIFY(companion.qualifiedVersion().isEmpty());
    }

    void nonzeroExitAndStandardErrorFailClosed()
    {
        QTemporaryDir directory(temporaryDirectoryTemplate());
        QVERIFY(directory.isValid());
        auto executable =
            writeExecutable(directory.path(), QByteArray("printf 'Proton Mail Bridge 3.27.0\\n'\nexit 9\n"));
        QVERIFY(!executable.isEmpty());
        ProtonBridgeCompanion companion(executable);
        QSignalSpy spy(&companion, &ProtonBridgeCompanion::qualificationFinished);
        companion.qualify(static_cast<uint>(geteuid()));
        QCOMPARE(takeResult(spy).error, ProtonBridgeCompanionError::FailedToStart);

        executable = writeExecutable(directory.path(),
                                     QByteArray("printf 'warning' >&2\nprintf 'Proton Mail Bridge 3.27.0\\n'\n"));
        QVERIFY(!executable.isEmpty());
        ProtonBridgeCompanion second(executable);
        QSignalSpy secondSpy(&second, &ProtonBridgeCompanion::qualificationFinished);
        second.qualify(static_cast<uint>(geteuid()));
        QCOMPARE(takeResult(secondSpy).error, ProtonBridgeCompanionError::MalformedVersion);
    }

    void cancellationIsBoundedAndDoesNotQualify()
    {
        QTemporaryDir directory(temporaryDirectoryTemplate());
        QVERIFY(directory.isValid());
        const auto executable = writeExecutable(directory.path(), QByteArray("while :; do :; done\n"));
        QVERIFY(!executable.isEmpty());

        ProtonBridgeCompanion companion(executable);
        QSignalSpy spy(&companion, &ProtonBridgeCompanion::qualificationFinished);
        companion.qualify(static_cast<uint>(geteuid()));
        QVERIFY(companion.busy());
        QTimer::singleShot(25, &companion, &ProtonBridgeCompanion::cancel);
        QCOMPARE(takeResult(spy, 1000).error, ProtonBridgeCompanionError::Cancelled);
        QVERIFY(companion.available());
        QVERIFY(!companion.busy());
    }

    void cancellationTerminatesDescendants()
    {
        QTemporaryDir directory(temporaryDirectoryTemplate());
        QVERIFY(directory.isValid());
        const auto marker = directory.path() + QStringLiteral("/descendant-survived");
        const auto executable =
            writeExecutable(directory.path(), QByteArray("( sleep 0.25; touch '") + QFile::encodeName(marker)
                                                  + QByteArray("' ) &\nwait\n"));
        QVERIFY(!executable.isEmpty());

        ProtonBridgeCompanion companion(executable);
        QSignalSpy spy(&companion, &ProtonBridgeCompanion::qualificationFinished);
        companion.qualify(static_cast<uint>(geteuid()));
        QVERIFY(companion.busy());
        QTimer::singleShot(25, &companion, &ProtonBridgeCompanion::cancel);
        QCOMPARE(takeResult(spy, 1000).error, ProtonBridgeCompanionError::Cancelled);
        QTest::qWait(400);
        QVERIFY(!QFileInfo::exists(marker));
    }

    void successfulQualificationTerminatesDescendants()
    {
        QTemporaryDir directory(temporaryDirectoryTemplate());
        QVERIFY(directory.isValid());
        const auto marker = directory.path() + QStringLiteral("/descendant-survived");
        const auto executable = writeExecutable(
            directory.path(), QByteArray("( sleep 0.25; touch '") + QFile::encodeName(marker)
                                  + QByteArray("' ) >/dev/null 2>&1 &\nprintf 'Proton Mail Bridge 3.27.0\\n'\n"));
        QVERIFY(!executable.isEmpty());

        ProtonBridgeCompanion companion(executable);
        QSignalSpy spy(&companion, &ProtonBridgeCompanion::qualificationFinished);
        companion.qualify(static_cast<uint>(geteuid()));
        QCOMPARE(takeResult(spy, 1000).error, ProtonBridgeCompanionError::None);
        QTest::qWait(400);
        QVERIFY(!QFileInfo::exists(marker));
    }

    void concurrentQualificationIsRejectedWithoutReplacingTheFirst()
    {
        QTemporaryDir directory(temporaryDirectoryTemplate());
        QVERIFY(directory.isValid());
        const auto executable = writeExecutable(directory.path(), QByteArray("while :; do :; done\n"));
        QVERIFY(!executable.isEmpty());

        ProtonBridgeCompanion companion(executable);
        QSignalSpy spy(&companion, &ProtonBridgeCompanion::qualificationFinished);
        companion.qualify(static_cast<uint>(geteuid()));
        companion.qualify(static_cast<uint>(geteuid()));
        QCOMPARE(takeResult(spy).error, ProtonBridgeCompanionError::Busy);
        QVERIFY(companion.busy());
        companion.cancel();
        QCOMPARE(takeResult(spy, 1000).error, ProtonBridgeCompanionError::Cancelled);
    }
};

QTEST_GUILESS_MAIN(ProtonBridgeCompanionTest)
#include "proton_bridge_companion_test.moc"
