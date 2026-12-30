#include "lock_login/lock_process.h"
#include "lock_login/lock_admission.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QLocalServer>
#include <QLocalSocket>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTemporaryDir>
#include <QtTest>

#include <csignal>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {
bool writeFile(const QString &path, const QByteArray &bytes, mode_t mode = 0600)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size()) return false;
    file.close();
    return ::chmod(QFile::encodeName(path).constData(), mode) == 0;
}
QByteArray readFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    return file.readAll();
}
}

class LockProcessTest final : public QObject {
    Q_OBJECT
private slots:
    void init()
    {
        temporary_ = std::make_unique<QTemporaryDir>(QStringLiteral("/tmp/hsd-lock-test-XXXXXX"));
        QVERIFY(temporary_->isValid());
        root_ = temporary_->path();
        QVERIFY(QDir().mkpath(root_ + QStringLiteral("/hypr/fixture")));
        QVERIFY(QDir().mkpath(root_ + QStringLiteral("/hyprshelld-lock")));
        QVERIFY(::chmod(QFile::encodeName(root_ + QStringLiteral("/hyprshelld-lock")).constData(), 0700) == 0);
        reply_ = "{\"locked\":false}\n";
        server_ = std::make_unique<QLocalServer>();
        QVERIFY(server_->listen(root_ + QStringLiteral("/hypr/fixture/.socket.sock")));
        wayland_ = std::make_unique<QLocalServer>();
        QVERIFY(wayland_->listen(root_ + QStringLiteral("/wayland-fixture")));
        connect(wayland_.get(), &QLocalServer::newConnection, this, [this] {
            auto *socket = wayland_->nextPendingConnection();
            socket->deleteLater();
        });
        connect(server_.get(), &QLocalServer::newConnection, this, [this] {
            auto *socket = server_->nextPendingConnection();
            connect(socket, &QLocalSocket::readyRead, socket, [this, socket] {
                const auto command = socket->readAll();
                if (command != QByteArray("j/locked")) {
                    socket->abort();
                    return;
                }
                socket->write(reply_);
                socket->disconnectFromServer();
            });
            connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
        });
        generation_ = root_ + QStringLiteral("/hyprshelld-lock/presentation-aB12cD");
        QVERIFY(QDir().mkpath(generation_));
        QVERIFY(::chmod(QFile::encodeName(generation_).constData(), 0700) == 0);
        config_ = generation_ + QStringLiteral("/hyprlock.conf");
        QVERIFY(writeFile(config_, "background { color=rgb(101218) }\n"));
        QVERIFY(writeFile(generation_ + QStringLiteral("/config.sha256"),
            QCryptographicHash::hash(readFile(config_), QCryptographicHash::Sha256).toHex() + '\n'));
        QVERIFY(writeFile(root_ + QStringLiteral("/fallback.conf"), "opaque fallback\n"));
        QVERIFY(writeFile(root_ + QStringLiteral("/prepare"),
            "#!/bin/sh\nprintf '%s\\n' \"$FIXTURE_CONFIG\"\n", 0700));
        QVERIFY(writeFile(root_ + QStringLiteral("/native"),
            "#!/bin/sh\nprintf '%s\\n' \"$@\" > \"$FIXTURE_RESULT\"\n", 0700));
        environment_ = QProcessEnvironment::systemEnvironment();
        environment_.insert(QStringLiteral("XDG_RUNTIME_DIR"), root_);
        environment_.insert(QStringLiteral("HYPRLAND_INSTANCE_SIGNATURE"), QStringLiteral("fixture"));
        environment_.insert(QStringLiteral("WAYLAND_DISPLAY"), QStringLiteral("wayland-fixture"));
        environment_.insert(QStringLiteral("FIXTURE_ROOT"), root_);
        environment_.insert(QStringLiteral("FIXTURE_CONFIG"), config_);
        environment_.insert(QStringLiteral("FIXTURE_RESULT"), root_ + QStringLiteral("/result"));
    }
    void cleanup()
    {
        server_.reset();
        wayland_.reset();
        temporary_.reset();
    }
    void currentPresentation()
    {
        QProcess process;
        start(process);
        QTRY_COMPARE_WITH_TIMEOUT(process.state(), QProcess::NotRunning, 2500);
        QCOMPARE(process.exitCode(), 0);
        QCOMPARE(readFile(root_ + QStringLiteral("/result")),
            QByteArray("--grace\n0\n--immediate-render\n--config\n") + config_.toUtf8() + '\n');
    }
    void failedPreparationRetainsLastGood()
    {
        QVERIFY(writeFile(root_ + QStringLiteral("/prepare"), "#!/bin/sh\nexit 1\n", 0700));
        QVERIFY(writeFile(root_ + QStringLiteral("/hyprshelld-lock/last-good"), config_.toUtf8() + '\n'));
        QProcess process;
        start(process);
        QTRY_COMPARE_WITH_TIMEOUT(process.state(), QProcess::NotRunning, 2500);
        QCOMPARE(process.exitCode(), 0);
        QVERIFY(readFile(root_ + QStringLiteral("/result")).endsWith(config_.toUtf8() + '\n'));
    }
    void qualifiedControlsUseNativeDerivative()
    {
        const auto native = root_ + QStringLiteral("/controls");
        QVERIFY(writeFile(native, "#!/bin/sh\nif [ \"$1\" = --hsd-controls-version ]; then printf 'hyprshelld-native-controls-v1\\n/fixture/control\\n'; exit 0; fi\n{ printf 'controls\\n'; printf '%s\\n' \"$@\"; } > \"$FIXTURE_RESULT\"\n", 0700));
        QVERIFY(writeFile(root_ + QStringLiteral("/prepare"),
            "#!/bin/sh\nprintf '%s' \"$1\" > \"$FIXTURE_ROOT/prepare-mode\"\nprintf '%s\\n' \"$FIXTURE_CONFIG\"\n", 0700));
        environment_.insert(QStringLiteral("FIXTURE_CONTROLS"), native);
        QProcess process;
        start(process);
        QTRY_COMPARE_WITH_TIMEOUT(process.state(), QProcess::NotRunning, 2500);
        QCOMPARE(process.exitCode(), 0);
        QVERIFY(readFile(root_ + QStringLiteral("/result")).startsWith("controls\n--grace\n0\n"));
        QCOMPARE(readFile(root_ + QStringLiteral("/prepare-mode")), QByteArray("--native-controls"));
    }
    void incompatibleDerivativeUsesStockAndRejectsExtensionCache()
    {
        const auto native = root_ + QStringLiteral("/controls");
        QVERIFY(writeFile(native, "#!/bin/sh\nprintf 'wrong-version\\n'\n", 0700));
        environment_.insert(QStringLiteral("FIXTURE_CONTROLS"), native);
        QVERIFY(writeFile(config_, "background { color=rgb(101218) }\nhsd-controls {\n}\n"));
        QVERIFY(writeFile(generation_ + QStringLiteral("/config.sha256"),
            QCryptographicHash::hash(readFile(config_), QCryptographicHash::Sha256).toHex() + '\n'));
        QVERIFY(writeFile(root_ + QStringLiteral("/hyprshelld-lock/last-good"), config_.toUtf8() + '\n'));
        QProcess process;
        start(process);
        QTRY_COMPARE_WITH_TIMEOUT(process.state(), QProcess::NotRunning, 2500);
        QCOMPARE(process.exitCode(), 0);
        QVERIFY(readFile(root_ + QStringLiteral("/result")).endsWith((root_ + QStringLiteral("/fallback.conf\n")).toUtf8()));
    }
    void wrongHelperPathUsesStock()
    {
        const auto native = root_ + QStringLiteral("/controls");
        QVERIFY(writeFile(native, "#!/bin/sh\nprintf 'hyprshelld-native-controls-v1\\n/wrong/control\\n'\n", 0700));
        environment_.insert(QStringLiteral("FIXTURE_CONTROLS"), native);
        QProcess process;
        start(process);
        QTRY_COMPARE_WITH_TIMEOUT(process.state(), QProcess::NotRunning, 2500);
        QCOMPARE(process.exitCode(), 0);
        QVERIFY(readFile(root_ + QStringLiteral("/result")).startsWith("--grace\n0\n"));
    }
    void disappearedDerivativeUsesPackagedStockFallback()
    {
        const auto native = root_ + QStringLiteral("/controls");
        QVERIFY(writeFile(native, "#!/bin/sh\nprintf 'hyprshelld-native-controls-v1\\n/fixture/control\\n'\n", 0700));
        // Simulate replacement between the bounded identity probe and exec.
        // Preparation removes only this fixture executable, never product files.
        QVERIFY(writeFile(root_ + QStringLiteral("/prepare"),
            "#!/bin/sh\nrm -- \"$FIXTURE_CONTROLS\"\nprintf '%s\\n' \"$FIXTURE_CONFIG\"\n", 0700));
        environment_.insert(QStringLiteral("FIXTURE_CONTROLS"), native);
        QProcess process;
        start(process);
        QTRY_COMPARE_WITH_TIMEOUT(process.state(), QProcess::NotRunning, 2500);
        QCOMPARE(process.exitCode(), 0);
        QCOMPARE(readFile(root_ + QStringLiteral("/result")),
            QByteArray("--grace\n0\n--immediate-render\n--config\n") + root_.toUtf8() + "/fallback.conf\n");
    }
    void missingPreparationUsesOpaqueFallback()
    {
        environment_.insert(QStringLiteral("FIXTURE_PREPARE"), root_ + QStringLiteral("/missing"));
        QProcess process;
        start(process);
        QTRY_COMPARE_WITH_TIMEOUT(process.state(), QProcess::NotRunning, 2500);
        QCOMPARE(process.exitCode(), 0);
        QVERIFY(readFile(root_ + QStringLiteral("/result")).endsWith((root_ + QStringLiteral("/fallback.conf\n")).toUtf8()));
    }
    void timedOutPreparationStillAttemptsLock()
    {
        QVERIFY(writeFile(root_ + QStringLiteral("/prepare"),
            "#!/bin/sh\nsleep 30 &\nprintf '%s\\n' \"$!\" > \"$FIXTURE_ROOT/worker.pid\"\nwait\n", 0700));
        QElapsedTimer elapsed;
        elapsed.start();
        QProcess process;
        start(process);
        QTRY_COMPARE_WITH_TIMEOUT(process.state(), QProcess::NotRunning, 2800);
        QCOMPARE(process.exitCode(), 0);
        QVERIFY(elapsed.elapsed() < 2600);
        QVERIFY(readFile(root_ + QStringLiteral("/result")).endsWith((root_ + QStringLiteral("/fallback.conf\n")).toUtf8()));
        const auto worker = readFile(root_ + QStringLiteral("/worker.pid")).trimmed().toInt();
        QVERIFY(worker > 0);
        const auto state = readFile(QStringLiteral("/proc/%1/stat").arg(worker));
        QVERIFY(state.isEmpty() || state.sliced(state.lastIndexOf(')') + 2).startsWith('Z'));
    }
    void malformedPresentationUsesFallback_data()
    {
        QTest::addColumn<QString>("path");
        QTest::newRow("outside") << QStringLiteral("/tmp/foreign.conf");
        QTest::newRow("traversal") << QStringLiteral("@ROOT@/hyprshelld-lock/../foreign.conf");
        QTest::newRow("newline") << QStringLiteral("@CONFIG@\nsource=foreign");
        QTest::newRow("wrong-generation") << QStringLiteral("@ROOT@/hyprshelld-lock/presentation-not-a-hash/hyprlock.conf");
    }
    void malformedPresentationUsesFallback()
    {
        QFETCH(QString, path);
        path.replace(QStringLiteral("@ROOT@"), root_);
        path.replace(QStringLiteral("@CONFIG@"), config_);
        environment_.insert(QStringLiteral("FIXTURE_CONFIG"), path);
        QProcess process;
        start(process);
        QTRY_COMPARE_WITH_TIMEOUT(process.state(), QProcess::NotRunning, 2500);
        QCOMPARE(process.exitCode(), 0);
        QVERIFY(readFile(root_ + QStringLiteral("/result")).endsWith((root_ + QStringLiteral("/fallback.conf\n")).toUtf8()));
    }
    void symlinkPresentationUsesFallback()
    {
        QVERIFY(QFile::remove(config_));
        QVERIFY(QFile::link(root_ + QStringLiteral("/fallback.conf"), config_));
        QProcess process;
        start(process);
        QTRY_COMPARE_WITH_TIMEOUT(process.state(), QProcess::NotRunning, 2500);
        QCOMPARE(process.exitCode(), 0);
        QVERIFY(readFile(root_ + QStringLiteral("/result")).endsWith((root_ + QStringLiteral("/fallback.conf\n")).toUtf8()));
    }
    void publicPresentationUsesFallback()
    {
        QVERIFY(::chmod(QFile::encodeName(config_).constData(), 0644) == 0);
        QProcess process;
        start(process);
        QTRY_COMPARE_WITH_TIMEOUT(process.state(), QProcess::NotRunning, 2500);
        QCOMPARE(process.exitCode(), 0);
        QVERIFY(readFile(root_ + QStringLiteral("/result")).endsWith((root_ + QStringLiteral("/fallback.conf\n")).toUtf8()));
    }
    void corruptLastGoodUsesOpaqueFallback()
    {
        QVERIFY(writeFile(root_ + QStringLiteral("/prepare"), "#!/bin/sh\nexit 1\n", 0700));
        QVERIFY(writeFile(root_ + QStringLiteral("/hyprshelld-lock/last-good"), config_.toUtf8() + '\n'));
        QVERIFY(writeFile(config_, "damaged configuration\n"));
        QProcess process;
        start(process);
        QTRY_COMPARE_WITH_TIMEOUT(process.state(), QProcess::NotRunning, 2500);
        QCOMPARE(process.exitCode(), 0);
        QVERIFY(readFile(root_ + QStringLiteral("/result")).endsWith((root_ + QStringLiteral("/fallback.conf\n")).toUtf8()));
    }
    void missingChecksumUsesOpaqueFallback()
    {
        QVERIFY(QFile::remove(generation_ + QStringLiteral("/config.sha256")));
        QProcess process;
        start(process);
        QTRY_COMPARE_WITH_TIMEOUT(process.state(), QProcess::NotRunning, 2500);
        QCOMPARE(process.exitCode(), 0);
        QVERIFY(readFile(root_ + QStringLiteral("/result")).endsWith((root_ + QStringLiteral("/fallback.conf\n")).toUtf8()));
    }
    void existingLockIsNotReplaced()
    {
        reply_ = "{\"locked\":true}\n";
        QProcess process;
        start(process);
        QTRY_COMPARE_WITH_TIMEOUT(process.state(), QProcess::NotRunning, 2500);
        QCOMPARE(process.exitCode(), 1);
        QVERIFY(readFile(root_ + QStringLiteral("/result")).isEmpty());
        QVERIFY(process.readAllStandardError().contains("will not replace"));
    }
    void unknownObservationDoesNotClaimLock()
    {
        reply_ = "{\"locked\":\"false\"}\n";
        QProcess process;
        start(process);
        QTRY_COMPARE_WITH_TIMEOUT(process.state(), QProcess::NotRunning, 2500);
        QCOMPARE(process.exitCode(), 1);
        QVERIFY(readFile(root_ + QStringLiteral("/result")).isEmpty());
        QVERIFY(process.readAllStandardError().contains("no lock was started"));
    }
    void duplicateRunIsCoalesced()
    {
        const auto path = QFile::encodeName(root_ + QStringLiteral("/hyprshelld-lock/run.lock"));
        const int lease = ::open(path.constData(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
        QVERIFY(lease >= 0);
        QVERIFY(::flock(lease, LOCK_EX | LOCK_NB) == 0);
        QProcess process;
        start(process);
        QTRY_COMPARE_WITH_TIMEOUT(process.state(), QProcess::NotRunning, 2500);
        QCOMPARE(process.exitCode(), 0);
        QVERIFY(readFile(root_ + QStringLiteral("/result")).isEmpty());
        QVERIFY(process.readAllStandardOutput().contains("not independently confirmed"));
        ::close(lease);
    }
    void runtimeSymlinkRejected()
    {
        const auto alias = root_ + QStringLiteral("/alias");
        QVERIFY(QFile::link(root_, alias));
        environment_.insert(QStringLiteral("XDG_RUNTIME_DIR"), alias);
        QProcess process;
        start(process);
        QTRY_COMPARE_WITH_TIMEOUT(process.state(), QProcess::NotRunning, 2500);
        QCOMPARE(process.exitCode(), 1);
        QVERIFY(readFile(root_ + QStringLiteral("/result")).isEmpty());
    }
    void missingHyprlockFailsExplicitly()
    {
        environment_.insert(QStringLiteral("FIXTURE_NATIVE"), root_ + QStringLiteral("/absent-native"));
        QProcess process;
        start(process);
        QTRY_COMPARE_WITH_TIMEOUT(process.state(), QProcess::NotRunning, 2500);
        QCOMPARE(process.exitCode(), 1);
        QVERIFY(process.readAllStandardError().contains("required dependency"));
    }
    void staleWaylandEnvironmentRefused()
    {
        environment_.insert(QStringLiteral("WAYLAND_DISPLAY"), QStringLiteral("wayland-missing"));
        QProcess process;
        start(process);
        QTRY_COMPARE_WITH_TIMEOUT(process.state(), QProcess::NotRunning, 2500);
        QCOMPARE(process.exitCode(), 1);
        QVERIFY(readFile(root_ + QStringLiteral("/result")).isEmpty());
    }
    void retiredGeneratedCacheIsPrunedButUnknownFilesRemain()
    {
        const auto old = root_ + QStringLiteral("/hyprshelld-lock/presentation-Zx98yV");
        const auto unknown = root_ + QStringLiteral("/hyprshelld-lock/presentation-Xy12zA");
        QVERIFY(QDir().mkpath(old));
        QVERIFY(QDir().mkpath(unknown));
        QVERIFY(::chmod(QFile::encodeName(old).constData(), 0700) == 0);
        QVERIFY(::chmod(QFile::encodeName(unknown).constData(), 0700) == 0);
        QVERIFY(writeFile(old + QStringLiteral("/hyprlock.conf"), "old\n"));
        QVERIFY(writeFile(old + QStringLiteral("/status"), "fallback\n"));
        QVERIFY(writeFile(unknown + QStringLiteral("/keep-user-file.txt"), "untouched\n"));
        QProcess process;
        start(process);
        QTRY_COMPARE_WITH_TIMEOUT(process.state(), QProcess::NotRunning, 2500);
        QCOMPARE(process.exitCode(), 0);
        QVERIFY(QFile::exists(config_));
        QVERIFY(!QFile::exists(old));
        QCOMPARE(readFile(unknown + QStringLiteral("/keep-user-file.txt")), QByteArray("untouched\n"));
    }
    void lastGoodGenerationSurvivesPreparationFailureAndPruning()
    {
        QVERIFY(writeFile(root_ + QStringLiteral("/prepare"), "#!/bin/sh\nexit 1\n", 0700));
        QVERIFY(writeFile(root_ + QStringLiteral("/hyprshelld-lock/last-good"), config_.toUtf8() + '\n'));
        QProcess process;
        start(process);
        QTRY_COMPARE_WITH_TIMEOUT(process.state(), QProcess::NotRunning, 2500);
        QCOMPARE(process.exitCode(), 0);
        QVERIFY(QFile::exists(config_));
    }
    void nativeExecRetainsDuplicateLease()
    {
        QVERIFY(writeFile(root_ + QStringLiteral("/native"),
            "#!/bin/sh\nprintf '%s\\n' \"$@\" > \"$FIXTURE_RESULT\"\nexec sleep 3\n", 0700));
        QProcess first;
        start(first);
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(root_ + QStringLiteral("/result")), 2000);
        QFile lease(root_ + QStringLiteral("/hyprshelld-lock/run.lock"));
        QVERIFY(lease.open(QIODevice::ReadOnly));
        QVERIFY(HyprShelld::hasLockAdmission(lease.handle(), getpid()));
        QVERIFY(!HyprShelld::hasLockAdmission(lease.handle(), first.processId()));
        QProcess second;
        start(second);
        QTRY_COMPARE_WITH_TIMEOUT(second.state(), QProcess::NotRunning, 1000);
        QCOMPARE(second.exitCode(), 0);
        QVERIFY(second.readAllStandardOutput().contains("already running"));
        QCOMPARE(first.state(), QProcess::Running);
        QTRY_COMPARE_WITH_TIMEOUT(first.state(), QProcess::NotRunning, 4000);
        QCOMPARE(first.exitCode(), 0);
        QVERIFY(!HyprShelld::hasLockAdmission(lease.handle(), getpid()));
    }
private:
    void start(QProcess &process)
    {
        process.setProcessEnvironment(environment_);
        process.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--fixture")});
    }
    std::unique_ptr<QTemporaryDir> temporary_;
    std::unique_ptr<QLocalServer> server_;
    std::unique_ptr<QLocalServer> wayland_;
    QString root_;
    QString generation_;
    QString config_;
    QByteArray reply_;
    QProcessEnvironment environment_;
};

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (app.arguments().contains(QStringLiteral("--fixture"))) {
        const auto root = qEnvironmentVariable("FIXTURE_ROOT");
        return HyprShelld::runLockProcess({qEnvironmentVariable("FIXTURE_NATIVE", root + QStringLiteral("/native")),
            qEnvironmentVariable("FIXTURE_PREPARE", root + QStringLiteral("/prepare")), root + QStringLiteral("/fallback.conf"),
            qEnvironmentVariable("FIXTURE_CONTROLS"), QStringLiteral("/fixture/control")});
    }
    LockProcessTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "lock_process_test.moc"
