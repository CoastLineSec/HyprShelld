#ifndef HYPRSHELLD_TEST_SWTPM
#error "The Secret Folder TPM tests require the isolated swtpm transport"
#endif

// A failed helper must abort the calling case before it can use swtpm again.
#define QTEST_THROW_ON_FAIL

#include "files/secret_tpm.h"
#include "files/secret_volume.h"

#include <libcryptsetup.h>
#include <QScopeGuard>

#include <QDeadlineTimer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>
#include <chrono>
#include <future>

using namespace HyprShelld;
using namespace std::chrono_literals;

class SecretTpmTest final : public QObject {
    Q_OBJECT
    QTemporaryDir home;
    QProcess simulator;
    const QString previous = QDir::currentPath();

    QDeadlineTimer budget;
    bool failed = false;

    void stop(bool force = false)
    {
        if (simulator.state() != QProcess::NotRunning && !force) {
            simulator.terminate();
            simulator.waitForFinished(3000);
        }
        if (simulator.state() != QProcess::NotRunning) {
            simulator.kill();
            if (!simulator.waitForFinished(3000))
                qFatal("Could not stop swtpm");
        }
        for (const auto *path : {"tpm.sock", "tpm.sock.ctrl"})
            QVERIFY2(!QFileInfo::exists(path) || QFile::remove(path), "Could not remove swtpm socket");
    }

    // The TCTI can block before the TPM operation's deadline starts.
    // Only the owning thread touches QProcess, including killing and
    // reaping the simulator before another attempt can reuse its sockets.
    bool answered(auto &job, std::chrono::milliseconds limit)
    {
        const auto remaining = std::chrono::milliseconds(budget.remainingTime());
        if (job.wait_for(std::min(limit, remaining)) == std::future_status::ready)
            return true;
        stop(true);
        if (job.wait_for(3s) != std::future_status::ready)
            qFatal("TPM call still blocked after stopping swtpm");
        return false;
    }

    auto checked(std::chrono::milliseconds limit, auto operation, const auto &...args)
    {
        QVERIFY2(!budget.hasExpired(), "swtpm test deadline reached");
        auto job = std::async(std::launch::async, [&] { return operation(args...); });
        QVERIFY2(answered(job, limit), "swtpm stopped responding during a TPM operation");
        return job.get();
    }

    void start(const QString &state)
    {
        QVERIFY(QDir().mkpath(state));
        for (int attempt = 0; attempt < 3; ++attempt) {
            QVERIFY2(!budget.hasExpired(), "swtpm test deadline reached");
            simulator.start("swtpm", {"socket", "--tpm2", "--tpmstate", "dir=" + state,
                                      "--ctrl", "type=unixio,path=tpm.sock.ctrl",
                                      "--server", "type=unixio,path=tpm.sock",
                                      "--flags", "not-need-init,startup-clear"});
            QVERIFY2(simulator.waitForStarted(3000), "Could not start swtpm");
            const bool listening = QTest::qWaitFor([this] {
                return simulator.state() == QProcess::NotRunning
                    || (QFileInfo::exists("tpm.sock") && QFileInfo::exists("tpm.sock.ctrl"));
            }, 3000);
            QVERIFY2(simulator.state() == QProcess::Running, "swtpm exited during startup");
            if (!listening) {
                stop(true);
                continue;
            }
            auto probe = std::async(std::launch::async, SecretTpm::available);
            if (!answered(probe, 12s))
                continue;
            QVERIFY2(probe.get(), "swtpm availability check failed");
            return;
        }
        QFAIL("swtpm did not answer after three starts");
    }

private slots:
    void initTestCase()
    {
        // Reserve time for teardown within CTest's 180-second limit.
        budget.setRemainingTime(160000);
        QVERIFY(home.isValid() && QDir::setCurrent(home.path()));
        start("first");
    }

    void init()
    {
        if (failed)
            QSKIP("Earlier swtpm test failed");
    }

    void cleanup()
    {
        failed = failed || QTest::currentTestFailed();
    }

    void bindingAndRestart()
    {
        QByteArray factor(32, '\0');
        factor[0] = 'a';
        factor[31] = 'b';
        const auto wrapped = checked(12s, SecretTpm::seal, factor);
        QVERIFY(!wrapped.isEmpty() && !wrapped.contains(factor));
        for (int i = 0; i < 6; ++i)
            QVERIFY(checked(12s, SecretTpm::unseal, wrapped) == factor);

        stop();
        QVERIFY(!checked(12s, SecretTpm::available));
        QVERIFY(checked(12s, SecretTpm::unseal, wrapped).isEmpty());
        start("other");
        QVERIFY(checked(12s, SecretTpm::unseal, wrapped).isEmpty());
        stop();
        start("first");
        QVERIFY(checked(12s, SecretTpm::unseal, wrapped) == factor);
    }

    void invalidData()
    {
        QVERIFY(checked(12s, SecretTpm::seal, QByteArray(31, 'x')).isEmpty());
        QVERIFY(checked(12s, SecretTpm::seal, QByteArray(33, 'x')).isEmpty());
        QVERIFY(checked(12s, SecretTpm::unseal, QByteArray{}).isEmpty());
        QVERIFY(checked(12s, SecretTpm::unseal, QByteArray(2049, 'x')).isEmpty());
        const QByteArray factor(32, 'x');
        auto wrapped = checked(12s, SecretTpm::seal, factor);
        QVERIFY(!wrapped.isEmpty());
        QVERIFY(checked(12s, SecretTpm::unseal, wrapped.chopped(1)).isEmpty());
        QVERIFY(checked(12s, SecretTpm::unseal, wrapped + 'x').isEmpty());
        wrapped[wrapped.size() - 1] ^= 1;
        QVERIFY(checked(12s, SecretTpm::unseal, wrapped).isEmpty());
        wrapped = checked(12s, SecretTpm::seal, factor);
        QVERIFY(checked(12s, SecretTpm::unseal, wrapped) == factor);
    }

    void volumeBinding()
    {
        const auto image = home.filePath("folder.luks");
        const auto password = SecretVolume::recoveryKey().toUtf8();
        const auto recovery = SecretVolume::recoveryKey().toUtf8();
        const auto created = checked(60s, SecretVolume::create, image, password, recovery, true);
        QVERIFY2(created.ok(), qPrintable(created.error));
        QVERIFY(created.hardware && checked(60s, SecretVolume::inspect, image).hardware);
        QVERIFY(checked(60s, SecretVolume::unlock, image, password, false).ok());
        QVERIFY(!checked(60s, SecretVolume::unlock, image, recovery, false).ok());
        {
            crypt_device *device = nullptr;
            QVERIFY(crypt_init(&device, QFile::encodeName(image).constData()) == 0);
            const auto cleanup = qScopeGuard([&] { crypt_free(device); });
            QVERIFY(crypt_load(device, CRYPT_LUKS2, nullptr) == 0);
            // Passing no mapping name verifies the slot without activating a device.
            QVERIFY(crypt_activate_by_passphrase(device, nullptr, 0, password.constData(), password.size(), 0) < 0);
            QVERIFY(crypt_activate_by_passphrase(device, nullptr, 0, created.key.constData(), created.key.size(), 0) == 0);
        }

        stop();
        start("other");
        QVERIFY(!checked(60s, SecretVolume::unlock, image, password, false).ok());
        QVERIFY(checked(60s, SecretVolume::unlock, image, recovery, true).ok());
        stop();
        start("first");
        QVERIFY(checked(60s, SecretVolume::unlock, image, password, false).ok());
    }

    void cleanupTestCase()
    {
        if (home.isValid() && QDir::currentPath() == home.path())
            stop();
        QVERIFY(QDir::setCurrent(previous));
    }
};

QTEST_GUILESS_MAIN(SecretTpmTest)
#include "secret_tpm_test.moc"
