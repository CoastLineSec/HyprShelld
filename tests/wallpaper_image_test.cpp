#include <QFile>
#include <QImage>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QtTest>
#include <sys/stat.h>

class WallpaperImageTest final : public QObject {
    Q_OBJECT
    QJsonObject validate(const QString &path) {
        return run({QStringLiteral("--validate"), path});
    }
    QJsonObject run(const QStringList &arguments) {
        QProcess helper;
        helper.start(QStringLiteral(WALLPAPER_IMAGE_HELPER), arguments);
        if (!helper.waitForFinished(6000)) { helper.kill(); helper.waitForFinished(1000); return {}; }
        return QJsonDocument::fromJson(helper.readAllStandardOutput()).object();
    }
private slots:
    void folderInventoryIsImmediateVisibleRegularAndSorted() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QStringList names{"Z.jpeg", "a.PNG", QString::fromUtf8("photo #%, 日.jpg")};
        for (const auto &name : names) {
            QFile file(directory.filePath(name)); QVERIFY(file.open(QIODevice::WriteOnly)); file.write("not decoded by listing");
        }
        for (const auto &name : {".hidden.png", "other.webp", "ignored.txt"}) {
            QFile file(directory.filePath(name)); QVERIFY(file.open(QIODevice::WriteOnly));
        }
        QVERIFY(QDir(directory.path()).mkdir("nested.png"));
        QFile nested(directory.filePath("nested.png/nested.jpg")); QVERIFY(nested.open(QIODevice::WriteOnly)); nested.close();
        QVERIFY(QFile::link(directory.filePath("a.PNG"), directory.filePath("link.png")));
        QVERIFY(::mkfifo(QFile::encodeName(directory.filePath("pipe.png")).constData(), 0600) == 0);
        const auto result = run({"--list-folder", directory.path()});
        QVERIFY(result.value("error").toString().isEmpty());
        const auto entries = result.value("entries").toArray();
        QCOMPARE(entries.size(), names.size());
        for (auto i = 0; i < names.size(); ++i) {
            QCOMPARE(entries[i].toObject().value("fileName").toString(), names[i]);
            QCOMPARE(entries[i].toObject().value("path").toString(), directory.filePath(names[i]));
            QVERIFY(!entries[i].toObject().value("identity").toString().isEmpty());
        }
    }
    void folderErrorsAreNotEmptySuccess() {
        QTemporaryDir directory;
        for (const auto &path : {QStringLiteral("relative"), directory.filePath("missing"), directory.path() + "/../bad"}) {
            const auto result = run({"--list-folder", path});
            QVERIFY(result.value("entries").toArray().isEmpty());
            QVERIFY(!result.value("error").toString().isEmpty());
        }
        const auto symlink = directory.filePath("link");
        QVERIFY(QFile::link(directory.path(), symlink));
        QVERIFY(!run({"--list-folder", symlink}).value("error").toString().isEmpty());
        QVERIFY(QDir(directory.path()).mkdir("empty"));
        const auto empty = run({"--list-folder", directory.filePath("empty")});
        QVERIFY(empty.contains("entries"));
        QVERIFY(empty.value("entries").toArray().isEmpty());
        QVERIFY(empty.value("error").toString().isEmpty());
    }
    void folderInventoryCountBounds() {
        QTemporaryDir directory;
        for (int i = 0; i < 4096; ++i) {
            QFile file(directory.filePath(QString::number(i) + ".png")); QVERIFY(file.open(QIODevice::WriteOnly));
        }
        const auto full = run({"--list-folder", directory.path()});
        QCOMPARE(full.value("entries").toArray().size(), 4096);
        QVERIFY(full.value("error").toString().isEmpty());
        QFile excessive(directory.filePath("excess.png")); QVERIFY(excessive.open(QIODevice::WriteOnly)); excessive.close();
        const auto tooMany = run({"--list-folder", directory.path()});
        QVERIFY(tooMany.value("entries").toArray().isEmpty());
        QVERIFY(tooMany.value("error").toString().contains("4,096"));
        QTemporaryDir other;
        for (int i = 0; i < 20001; ++i) {
            QFile file(other.filePath(QString::number(i) + ".txt")); QVERIFY(file.open(QIODevice::WriteOnly));
        }
        const auto scanBound = run({"--list-folder", other.path()});
        QVERIFY(scanBound.value("entries").toArray().isEmpty());
        QVERIFY(scanBound.value("error").toString().contains("20,000"));
    }
    void folderInventoryByteBound() {
        QTemporaryDir directory;
        auto selected = directory.path();
        for (int i = 0; i < 20; ++i) selected += '/' + QString(100, 'x');
        QVERIFY(QDir().mkpath(selected));
        for (int i = 0; i < 1100; ++i) {
            QFile file(selected + '/' + QString::number(i) + ".png"); QVERIFY(file.open(QIODevice::WriteOnly));
        }
        const auto result = run({"--list-folder", selected});
        QVERIFY(result.value("entries").toArray().isEmpty());
        QVERIFY(result.value("error").toString().contains("2 MiB"));
    }
    void libraryValidationRejectsReplacementAndSymlinks() {
        QTemporaryDir directory;
        const auto path = directory.filePath("source.png");
        QImage image(32, 20, QImage::Format_RGB32); image.fill(Qt::red); QVERIFY(image.save(path));
        const auto entries = run({"--list-folder", directory.path()}).value("entries").toArray();
        QCOMPARE(entries.size(), 1);
        const auto identity = entries.first().toObject().value("identity").toString();
        QVERIFY(run({"--validate-entry", path, identity}).value("valid").toBool());
        QVERIFY(!run({"--validate-entry", path, "wrong"}).value("valid").toBool());
        const auto original = directory.filePath("original");
        QVERIFY(QFile::rename(path, original));
        QVERIFY(QFile::link(original, path));
        QVERIFY(!run({"--validate-entry", path, identity}).value("valid").toBool());
        // The ordinary explicit-file chooser intentionally retains its existing policy.
        QVERIFY(validate(path).value("valid").toBool());
        QVERIFY(QFile::remove(path));
        image.fill(Qt::blue); QVERIFY(image.save(path));
        QVERIFY(!run({"--validate-entry", path, identity}).value("valid").toBool());
        const auto refreshed = run({"--list-folder", directory.path()}).value("entries").toArray().first().toObject();
        QVERIFY(run({"--validate-entry", path, refreshed.value("identity").toString()}).value("valid").toBool());
    }
    void libraryValidationRejectsReplacedContainingFolder() {
        QTemporaryDir directory;
        const auto folder = directory.filePath("images");
        QVERIFY(QDir().mkpath(folder));
        const auto path = folder + "/source.png";
        QImage image(32, 20, QImage::Format_RGB32); image.fill(Qt::green); QVERIFY(image.save(path));
        const auto identity = run({"--list-folder", folder}).value("entries").toArray().first()
            .toObject().value("identity").toString();
        const auto moved = directory.filePath("moved");
        QVERIFY(QDir().rename(folder, moved));
        QVERIFY(QFile::link(moved, folder));
        QVERIFY(!run({"--validate-entry", path, identity}).value("valid").toBool());
    }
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
