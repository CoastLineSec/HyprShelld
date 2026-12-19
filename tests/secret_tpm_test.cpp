#ifndef HYPRSHELLD_TEST_SWTPM
#error "The Secret Folder TPM tests require the isolated swtpm transport"
#endif

#include "files/secret_tpm.h"
#include "files/secret_volume.h"

#include <libcryptsetup.h>
#include <QScopeGuard>

#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>

using namespace HyprShelld;

class SecretTpmTest final : public QObject {
    Q_OBJECT
    QTemporaryDir home;
    QProcess simulator;
    const QString previous = QDir::currentPath();

    void start(const QString &state)
    {
        QVERIFY(QDir().mkpath(state));
        simulator.start("swtpm", {"socket", "--tpm2", "--tpmstate", "dir=" + state,
                                    "--ctrl", "type=unixio,path=tpm.sock.ctrl",
                                    "--server", "type=unixio,path=tpm.sock",
                                    "--flags", "not-need-init,startup-clear"});
        QVERIFY(simulator.waitForStarted(3000));
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists("tpm.sock") && QFileInfo::exists("tpm.sock.ctrl"), 3000);
        QVERIFY(SecretTpm::available());
    }

    void stop()
    {
        simulator.terminate();
        QVERIFY(simulator.waitForFinished(3000));
    }

private slots:
    void initTestCase()
    {
        QVERIFY(home.isValid() && QDir::setCurrent(home.path()));
        start("first");
    }

    void bindingAndRestart()
    {
        QByteArray factor(32, '\0');
        factor[0] = 'a';
        factor[31] = 'b';
        const auto wrapped = SecretTpm::seal(factor);
        QVERIFY(!wrapped.isEmpty() && !wrapped.contains(factor));
        for (int i = 0; i < 6; ++i)
            QVERIFY(SecretTpm::unseal(wrapped) == factor);

        stop();
        QVERIFY(!SecretTpm::available());
        QVERIFY(SecretTpm::unseal(wrapped).isEmpty());
        start("other");
        QVERIFY(SecretTpm::unseal(wrapped).isEmpty());
        stop();
        start("first");
        QVERIFY(SecretTpm::unseal(wrapped) == factor);
    }

    void invalidData()
    {
        QVERIFY(SecretTpm::seal(QByteArray(31, 'x')).isEmpty());
        QVERIFY(SecretTpm::seal(QByteArray(33, 'x')).isEmpty());
        QVERIFY(SecretTpm::unseal({}).isEmpty());
        QVERIFY(SecretTpm::unseal(QByteArray(2049, 'x')).isEmpty());
        const QByteArray factor(32, 'x');
        auto wrapped = SecretTpm::seal(factor);
        QVERIFY(!wrapped.isEmpty());
        QVERIFY(SecretTpm::unseal(wrapped.chopped(1)).isEmpty());
        QVERIFY(SecretTpm::unseal(wrapped + 'x').isEmpty());
        wrapped[wrapped.size() - 1] ^= 1;
        QVERIFY(SecretTpm::unseal(wrapped).isEmpty());
        QVERIFY(SecretTpm::unseal(SecretTpm::seal(factor)) == factor);
    }

    void volumeBinding()
    {
        const auto image = home.filePath("folder.luks");
        const auto password = SecretVolume::recoveryKey().toUtf8();
        const auto recovery = SecretVolume::recoveryKey().toUtf8();
        const auto created = SecretVolume::create(image, 64, password, recovery, true);
        QVERIFY2(created.ok(), qPrintable(created.error));
        QVERIFY(created.hardware && SecretVolume::inspect(image).hardware);
        QVERIFY(SecretVolume::unlock(image, password, false).ok());
        QVERIFY(!SecretVolume::unlock(image, recovery, false).ok());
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
        QVERIFY(!SecretVolume::unlock(image, password, false).ok());
        QVERIFY(SecretVolume::unlock(image, recovery, true).ok());
        stop();
        start("first");
        QVERIFY(SecretVolume::unlock(image, password, false).ok());
    }

    void cleanupTestCase()
    {
        if (simulator.state() != QProcess::NotRunning)
            stop();
        QVERIFY(QDir::setCurrent(previous));
    }
};

QTEST_GUILESS_MAIN(SecretTpmTest)
#include "secret_tpm_test.moc"
