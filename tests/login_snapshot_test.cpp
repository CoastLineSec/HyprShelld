#include "login/public_snapshot.h"
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>
#include <sys/stat.h>
#include <unistd.h>

using namespace HyprShelld::Login;
class LoginSnapshotTest final : public QObject {
    Q_OBJECT
    static bool write(const QString &path, const QByteArray &bytes) {
        QFile file(path); return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
    }
private slots:
    void coherentSnapshotAndPinnedBytes() {
        QTemporaryDir root; QVERIFY(root.isValid());
        QVERIFY(!readPublicSnapshot(root.path(), ::geteuid()));
        QVERIFY(QDir(root.path()).mkdir("profile-1"));
        Profile p; p.outputs[QString{}] = {0, 0, QStringLiteral("cover")};
        QList<QByteArray> assets{QByteArray("public-sanitized-pixels")}; canonicalizeAssets(p, assets);
        const auto generation = root.filePath("profile-1");
        const auto asset = generation + u'/' + p.assetDigests[0] + ".png";
        QVERIFY(write(generation + "/profile.json", encodeProfile(p)));
        QVERIFY(write(asset, assets[0]));
        QVERIFY(::symlink("profile-1", QFile::encodeName(root.filePath("published")).constData()) == 0);
        const auto snapshot = readPublicSnapshot(root.path(), ::geteuid());
        QVERIFY(snapshot); QCOMPARE(snapshot->profile, p); QCOMPARE(snapshot->assets, assets);
        QVERIFY(QFile::remove(asset));
        QVERIFY(!readPublicSnapshot(root.path(), ::geteuid()));
        QCOMPARE(snapshot->assets, assets); // Already copied data survives later publication/removal.
        QVERIFY(write(asset, "changed-pixels"));
        QVERIFY(!readPublicSnapshot(root.path(), ::geteuid()));
        QVERIFY(write(asset, assets[0]));
        QVERIFY(::chmod(QFile::encodeName(asset).constData(), 0666) == 0);
        QVERIFY(!readPublicSnapshot(root.path(), ::geteuid()));
        QVERIFY(QFile::remove(asset));
        QVERIFY(::symlink("profile.json", QFile::encodeName(asset).constData()) == 0);
        QVERIFY(!readPublicSnapshot(root.path(), ::geteuid()));
    }
    void publicationPathCannotEscape() {
        QTemporaryDir root; QVERIFY(root.isValid());
        const auto published = QFile::encodeName(root.filePath("published"));
        for (const auto *target : {"../private", "/home/private", "profile-0", "profile-01", "profile-1/file"}) {
            QVERIFY(::symlink(target, published.constData()) == 0);
            QVERIFY(!readPublicSnapshot(root.path(), ::geteuid()));
            QVERIFY(QFile::remove(root.filePath("published")));
        }
        QVERIFY(QDir(root.path()).mkdir("actual"));
        QVERIFY(write(root.filePath("actual/profile.json"), encodeProfile(Profile{})));
        QVERIFY(::symlink("actual", QFile::encodeName(root.filePath("profile-1")).constData()) == 0);
        QVERIFY(::symlink("profile-1", published.constData()) == 0);
        QVERIFY(!readPublicSnapshot(root.path(), ::geteuid()));
        QVERIFY(!readPublicSnapshot(root.path() + "/../" + QFileInfo(root.path()).fileName(), ::geteuid()));
    }
};
QTEST_GUILESS_MAIN(LoginSnapshotTest)
#include "login_snapshot_test.moc"
