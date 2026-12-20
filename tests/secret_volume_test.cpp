#include "files/secret_volume.h"
#include <QFile>
#include <QTemporaryDir>
#include <QTest>
#include <unistd.h>
#include <libcryptsetup.h>

using namespace HyprShelld;

class SecretVolumeTest final : public QObject {
    Q_OBJECT
private slots:
    void passwordAndRecovery()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        const auto path = root.filePath("setup.luks");
        const auto pass = SecretVolume::recoveryKey().toUtf8();
        const auto recovery = SecretVolume::recoveryKey().toUtf8();
        const auto next = SecretVolume::recoveryKey().toUtf8();
        QVERIFY(!pass.isEmpty() && pass != recovery && next != pass);
        QVERIFY(!SecretVolume::create(path, "short", recovery, false).ok());
        QVERIFY(!QFile::exists(path));
        const auto created = SecretVolume::create(path, pass, recovery, false);
        QVERIFY2(created.ok(), qPrintable(created.error));
        QCOMPARE(QFileInfo(path).size(), 512LL * 1024 * 1024);
        // An interrupted session may leave a sparse tail beyond the former
        // setup limit. Recovery and password changes must still work.
        QVERIFY(QFile::resize(path, 67LL << 30));
        QVERIFY(!created.hardware);
        QVERIFY(!SecretVolume::create(path, next, recovery, false).ok());
        QVERIFY(SecretVolume::inspect(path).ok());
        QVERIFY(!SecretVolume::unlock(path, next, false).ok());
        QVERIFY(!SecretVolume::unlock(path, recovery, false).ok());
        QVERIFY(SecretVolume::unlock(path, recovery, true).ok());
        QVERIFY(!SecretVolume::changePassword(path, next, pass, false).ok());
        QVERIFY(!SecretVolume::changePassword(path, pass, recovery, false).ok());
        QVERIFY(SecretVolume::changePassword(path, pass, next, false).ok());
        QVERIFY(!SecretVolume::unlock(path, pass, false).ok());
        QVERIFY(SecretVolume::unlock(path, next, false).ok());
        // Simulate termination after the new slot was written but before
        // removal of its predecessor.
        crypt_device *device = nullptr;
        QCOMPARE(crypt_init(&device, QFile::encodeName(path).constData()), 0);
        const auto interrupted = SecretVolume::recoveryKey().toUtf8();
        QVERIFY(crypt_load(device, CRYPT_LUKS2, nullptr) == 0);
        QCOMPARE(crypt_keyslot_add_by_passphrase(device, 0, next.constData(), next.size(),
                                                 interrupted.constData(), interrupted.size()), 0);
        crypt_free(device);
        QVERIFY(!SecretVolume::changePassword(path, interrupted, pass, false).ok());
        QVERIFY(SecretVolume::changePassword(path, recovery, pass, true).ok());
        QVERIFY(!SecretVolume::unlock(path, interrupted, false).ok());
        QVERIFY(SecretVolume::unlock(path, pass, false).ok());
        QVERIFY(!SecretVolume::unlock(path, next, false).ok());
        QVERIFY(SecretVolume::unlock(path, recovery, true).ok());
        QVERIFY(QFile::link(path, root.filePath("alias")));
        QVERIFY(!SecretVolume::inspect(root.filePath("alias")).ok());
        QVERIFY(!::link(QFile::encodeName(path).constData(), QFile::encodeName(root.filePath("link")).constData()));
        QVERIFY(!SecretVolume::inspect(path).ok());
    }
};
QTEST_GUILESS_MAIN(SecretVolumeTest)
#include "secret_volume_test.moc"
