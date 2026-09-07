#include <QFile>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QtTest>
#include <sys/stat.h>

class WallpaperImageTest final : public QObject {
    Q_OBJECT
    QJsonObject validate(const QString &path) {
        QProcess helper;
        helper.start(QStringLiteral(WALLPAPER_IMAGE_HELPER), {QStringLiteral("--validate"), path});
        if (!helper.waitForFinished(6000)) { helper.kill(); helper.waitForFinished(1000); return {}; }
        return QJsonDocument::fromJson(helper.readAllStandardOutput()).object();
    }
private slots:
    void realFormatsAndUnusualPaths() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QImage image(32, 20, QImage::Format_RGB32); image.fill(Qt::green);
        for (const auto &format : {QByteArray("PNG"), QByteArray("JPEG")}) {
            const auto path = directory.filePath(QString::fromUtf8("photo, 日 #%.not-an-extension"));
            QVERIFY(image.save(path, format));
            const auto result = validate(path);
            QVERIFY2(result.value("valid").toBool(), qPrintable(result.value("message").toString()));
            QCOMPARE(result.value("width").toInt(), 32);
            QCOMPARE(result.value("height").toInt(), 20);
        }
    }
    void rejectsCorruptMissingAndNonRegular() {
        QTemporaryDir directory;
        QVERIFY(!validate(directory.filePath("missing.png")).value("valid").toBool());
        QVERIFY(!validate(directory.path()).value("valid").toBool());
        QFile bad(directory.filePath("bad.png")); QVERIFY(bad.open(QIODevice::WriteOnly));
        bad.write("not an image"); bad.close();
        QVERIFY(!validate(bad.fileName()).value("valid").toBool());
        const auto fifo = directory.filePath("pipe.png");
        QVERIFY(::mkfifo(QFile::encodeName(fifo).constData(), 0600) == 0);
        QVERIFY(!validate(fifo).value("valid").toBool());
    }
    void rejectsBoundsAndUnsupportedFormats() {
        QTemporaryDir directory;
        QImage oversized(16385, 1, QImage::Format_RGB32); oversized.fill(Qt::red);
        const auto path = directory.filePath("wide.png"); QVERIFY(oversized.save(path));
        QVERIFY(!validate(path).value("valid").toBool());
        QImage bmp(20, 20, QImage::Format_RGB32); bmp.fill(Qt::blue);
        const auto other = directory.filePath("fake.png"); QVERIFY(bmp.save(other, "BMP"));
        QVERIFY(!validate(other).value("valid").toBool());
        QFile huge(directory.filePath("large.png")); QVERIFY(huge.open(QIODevice::WriteOnly));
        QVERIFY(huge.resize(32 * 1024 * 1024 + 1)); huge.close();
        QVERIFY(!validate(huge.fileName()).value("valid").toBool());
    }
    void truncatedRealImageRejected() {
        QTemporaryDir directory;
        QImage image(50, 50, QImage::Format_RGB32); image.fill(Qt::green);
        const auto path = directory.filePath("truncated.png"); QVERIFY(image.save(path));
        QFile file(path); QVERIFY(file.open(QIODevice::ReadWrite)); QVERIFY(file.resize(40)); file.close();
        QVERIFY(!validate(path).value("valid").toBool());
    }
    void startupGuardNeverReplacesExistingEntry() {
        QTemporaryDir directory; QVERIFY(directory.isValid());
        QVERIFY(QDir(directory.path()).mkpath("hypr/test-instance"));
        const auto path = directory.filePath("hypr/test-instance/.hyprpaper.sock");
        QProcess helper;
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.insert("XDG_RUNTIME_DIR", directory.path());
        environment.insert("HYPRLAND_INSTANCE_SIGNATURE", "test-instance");
        helper.setProcessEnvironment(environment);
        helper.start(QStringLiteral(WALLPAPER_IMAGE_HELPER), {"--check-start"});
        QVERIFY(helper.waitForFinished(3000)); QCOMPARE(helper.exitCode(), 0);
        QFile foreign(path); QVERIFY(foreign.open(QIODevice::WriteOnly)); foreign.write("foreign"); foreign.close();
        helper.start(QStringLiteral(WALLPAPER_IMAGE_HELPER), {"--check-start"});
        QVERIFY(helper.waitForFinished(3000)); QCOMPARE(helper.exitCode(), 1);
        QVERIFY(foreign.open(QIODevice::ReadOnly)); QCOMPARE(foreign.readAll(), QByteArray("foreign"));
    }
};
QTEST_GUILESS_MAIN(WallpaperImageTest)
#include "wallpaper_image_test.moc"
