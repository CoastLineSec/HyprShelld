#include "qml/HyprShelld/Client/wallpaper_library.h"
#include <QBuffer>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>

using HyprShelld::WallpaperLibrary;

namespace {
bool writeFile(const QString &path, const QByteArray &bytes) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}
QByteArray thumbnail(Qt::GlobalColor color = Qt::green) {
    QImage image(32, 20, QImage::Format_RGB32);
    image.fill(color);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return bytes;
}
QString helperScript(QTemporaryDir &directory, const QByteArray &body) {
    const auto path = directory.filePath("helper");
    if (!writeFile(path, "#!/bin/sh\n" + body)
        || !QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner)) return {};
    return path;
}
}

class WallpaperLibraryTest final : public QObject {
    Q_OBJECT
private slots:
    void pagesValidateOnlyTheirImagesAndRefreshSourceIdentity() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto green = thumbnail();
        for (int i = 0; i < 25; ++i)
            QVERIFY(writeFile(directory.filePath(QStringLiteral("%1.png").arg(i, 3, 10, QLatin1Char('0'))), green));
        WallpaperLibrary library(nullptr, QStringLiteral(WALLPAPER_IMAGE_HELPER));
        QSignalSpy entriesChanged(&library, &WallpaperLibrary::entriesChanged);
        library.setFolder(directory.path());
        library.setActive(true);
        QTRY_COMPARE(library.totalCount(), 25);
        QCOMPARE(library.entries().size(), 24);
        QCOMPARE(library.pageCount(), 2);
        const auto pageToken = library.generationToken();
        QTRY_VERIFY_WITH_TIMEOUT(!library.busy(), 10000);
        QCOMPARE(library.generationToken(), pageToken);
        QVERIFY(entriesChanged.size() >= 25);
        for (const auto &entry : library.entries()) {
            QCOMPARE(entry.toMap().value("status").toString(), QStringLiteral("ready"));
            QVERIFY(entry.toMap().value("thumbnail").toUrl().toString().startsWith("data:image/png;base64,"));
        }
        const auto immutable = library.entries().first().toMap().value("thumbnail").toUrl();
        const auto last = directory.filePath("024.png");
        const auto original = directory.filePath("original.data");
        QVERIFY(QFile::rename(last, original));
        QVERIFY(QFile::link(original, last));
        library.nextPage();
        QCOMPARE(library.page(), 1);
        QCOMPARE(library.entries().size(), 1);
        QVERIFY(library.generationToken() != pageToken);
        QTRY_VERIFY_WITH_TIMEOUT(!library.busy(), 6000);
        QCOMPARE(library.entries().first().toMap().value("status").toString(), QStringLiteral("error"));
        QVERIFY(library.entries().first().toMap().value("thumbnail").toUrl().isEmpty());
        // The already produced data URL remains immutable even after source edits.
        QVERIFY(writeFile(directory.filePath("000.png"), thumbnail(Qt::red)));
        const auto immutablePng = QByteArray::fromBase64(immutable.toString().section(',', 1).toLatin1());
        QCOMPARE(QImage::fromData(immutablePng).pixelColor(0, 0), QColor(Qt::green));
        library.previousPage();
        QCOMPARE(library.page(), 0);
        QTRY_VERIFY_WITH_TIMEOUT(!library.busy(), 10000);
        QCOMPARE(library.entries().first().toMap().value("status").toString(), QStringLiteral("error"));
        library.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(!library.busy(), 10000);
        QCOMPARE(library.totalCount(), 24); // The replacement symbolic link is excluded on refresh.
        QCOMPARE(library.pageCount(), 1);
        QCOMPARE(library.entries().first().toMap().value("status").toString(), QStringLiteral("ready"));
        QVERIFY(library.entries().first().toMap().value("thumbnail").toUrl() != immutable);
        const auto finalToken = library.generationToken();
        library.nextPage(); library.previousPage();
        QCOMPARE(library.generationToken(), finalToken);
    }
    void corruptCandidatesAreVisibleErrorsAndPreviewIsIndependent() {
        QTemporaryDir directory;
        QVERIFY(writeFile(directory.filePath("bad.png"), "corrupt"));
        QVERIFY(writeFile(directory.filePath("good.jpg"), thumbnail()));
        HyprShelld::WallpaperMediaProbe preview(nullptr, QStringLiteral(WALLPAPER_IMAGE_HELPER));
        QSignalSpy validated(&preview, &HyprShelld::WallpaperMediaProbe::finished);
        WallpaperLibrary library(nullptr, QStringLiteral(WALLPAPER_IMAGE_HELPER));
        library.setFolder(directory.path());
        library.setActive(true);
        preview.validate(directory.filePath("good.jpg"));
        QTRY_COMPARE(validated.size(), 1);
        QVERIFY(validated.first().at(2).toBool());
        const auto previewUrl = preview.previewUrl(directory.filePath("good.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(!library.busy(), 6000);
        QCOMPARE(library.totalCount(), 2);
        QCOMPARE(library.entries()[0].toMap().value("status").toString(), QStringLiteral("error"));
        QVERIFY(!library.entries()[0].toMap().value("message").toString().isEmpty());
        QCOMPARE(library.entries()[1].toMap().value("status").toString(), QStringLiteral("ready"));
        library.setActive(false);
        QCOMPARE(preview.previewUrl(directory.filePath("good.jpg")), previewUrl);
        QVERIFY(!previewUrl.isEmpty());
    }
    void emptyMissingInvalidAndUnavailableRemainDistinct() {
        QTemporaryDir directory;
        WallpaperLibrary library(nullptr, QStringLiteral(WALLPAPER_IMAGE_HELPER));
        library.setActive(true);
        QVERIFY(!library.notice().isEmpty());
        library.setFolder(directory.path());
        QTRY_VERIFY_WITH_TIMEOUT(!library.busy(), 6000);
        QVERIFY(library.errorMessage().isEmpty());
        QVERIFY(library.notice().contains("No visible"));
        library.setFolder(directory.filePath("missing"));
        QTRY_VERIFY_WITH_TIMEOUT(!library.busy(), 6000);
        QVERIFY(!library.errorMessage().isEmpty());
        QVERIFY(library.notice().isEmpty());
        library.setFolder("relative");
        QVERIFY(!library.busy());
        QVERIFY(!library.errorMessage().isEmpty());
        WallpaperLibrary unavailable(nullptr, directory.filePath("absent-helper"));
        unavailable.setFolder(directory.path());
        unavailable.setActive(true);
        QTRY_VERIFY(!unavailable.busy());
        QVERIFY(unavailable.errorMessage().contains("unavailable"));
    }
    void folderChangeAndInactiveCancelOldEnumeration() {
        QTemporaryDir directory;
        const auto reply = directory.filePath("reply");
        QVERIFY(writeFile(reply, "{\"entries\":[],\"error\":\"\"}"));
        const auto helper = helperScript(directory, "case \"$2\" in */slow) exec /bin/sleep 20;; esac\nexec /bin/cat '"
            + reply.toUtf8() + "'\n");
        QVERIFY(!helper.isEmpty());
        WallpaperLibrary library(nullptr, helper);
        library.setFolder(directory.filePath("slow"));
        library.setActive(true);
        QVERIFY(library.busy());
        const auto oldToken = library.generationToken();
        QTest::qWait(20);
        library.setFolder(directory.filePath("current"));
        QTRY_VERIFY(!library.busy());
        QVERIFY(library.generationToken() != oldToken);
        QCOMPARE(library.totalCount(), 0);
        QVERIFY(library.errorMessage().isEmpty());
        QVERIFY(library.notice().contains("No visible"));
        library.setFolder(directory.filePath("slow"));
        QTest::qWait(20);
        library.setActive(false);
        const auto inactiveToken = library.generationToken();
        QTest::qWait(50);
        QCOMPARE(library.generationToken(), inactiveToken);
        QVERIFY(!library.busy());
        QVERIFY(library.entries().isEmpty());
        QVERIFY(library.errorMessage().isEmpty());
        QVERIFY(library.notice().isEmpty());
    }
    void pagingAndInactiveCancelInFlightImageWorkers() {
        QTemporaryDir directory;
        QJsonArray candidates;
        for (int i = 0; i < 25; ++i) {
            const auto name = QStringLiteral("%1.png").arg(i, 3, 10, QLatin1Char('0'));
            candidates.append(QJsonObject{{"path", directory.filePath(name)}, {"fileName", name},
                {"identity", "1:2:3:4:5:6:7:8:9"}});
        }
        const auto inventoryPath = directory.filePath("inventory");
        const auto previewPath = directory.filePath("preview");
        QVERIFY(writeFile(inventoryPath, QJsonDocument(QJsonObject{{"entries", candidates}, {"error", ""}}).toJson()));
        QVERIFY(writeFile(previewPath, QJsonDocument(QJsonObject{{"valid", true}, {"width", 32}, {"height", 20},
            {"message", ""}, {"preview", QString::fromLatin1(thumbnail().toBase64())}}).toJson()));
        const auto helper = helperScript(directory, "if [ \"$1\" = '--list-folder' ]; then exec /bin/cat '"
            + inventoryPath.toUtf8() + "'; fi\ncase \"$2\" in */000.png) exec /bin/sleep 20;; esac\nexec /bin/cat '"
            + previewPath.toUtf8() + "'\n");
        QVERIFY(!helper.isEmpty());
        WallpaperLibrary library(nullptr, helper);
        library.setFolder(directory.path());
        library.setActive(true);
        QTRY_COMPARE(library.totalCount(), 25);
        QTest::qWait(20);
        QVERIFY(library.busy());
        QCOMPARE(library.entries().first().toMap().value("status").toString(), QStringLiteral("loading"));
        library.nextPage();
        QTRY_VERIFY(!library.busy());
        QCOMPARE(library.page(), 1);
        QCOMPARE(library.entries().size(), 1);
        QCOMPARE(library.entries().first().toMap().value("fileName").toString(), QStringLiteral("024.png"));
        QCOMPARE(library.entries().first().toMap().value("status").toString(), QStringLiteral("ready"));
        library.previousPage();
        QTest::qWait(20);
        QVERIFY(library.busy());
        library.setActive(false);
        const auto inactiveToken = library.generationToken();
        QTest::qWait(50);
        QCOMPARE(library.generationToken(), inactiveToken);
        QVERIFY(!library.busy());
        QVERIFY(library.entries().isEmpty());
        QCOMPARE(library.totalCount(), 0);
    }
    void malformedAndOversizedRepliesFailClosed_data() {
        QTest::addColumn<QByteArray>("reply");
        QTest::newRow("not-json") << QByteArray("not JSON");
        QTest::newRow("wrong-shape") << QByteArray("{\"entries\":{},\"error\":\"\"}");
        QTest::newRow("path-outside-folder") << QByteArray("{\"entries\":[{\"fileName\":\"a.png\",\"path\":\"/elsewhere/a.png\",\"identity\":\"1:2:3:4:5:6:7:8:9\"}],\"error\":\"\"}");
        QTest::newRow("oversized-error") << QJsonDocument(QJsonObject{{"entries", QJsonArray{}}, {"error", QString(513, 'e')}}).toJson();
        QTest::newRow("oversized-output") << QByteArray(2 * 1024 * 1024 + 1, 'x');
        QJsonArray entries;
        for (int i = 0; i < 4097; ++i) entries.append(QJsonObject{});
        QTest::newRow("oversized-count") << QJsonDocument(QJsonObject{{"entries", entries}, {"error", ""}}).toJson();
    }
    void malformedAndOversizedRepliesFailClosed() {
        QFETCH(QByteArray, reply);
        QTemporaryDir directory;
        const auto responsePath = directory.filePath("response");
        QVERIFY(writeFile(responsePath, reply));
        const auto helper = helperScript(directory, "exec /bin/cat '" + responsePath.toUtf8() + "'\n");
        QVERIFY(!helper.isEmpty());
        WallpaperLibrary library(nullptr, helper);
        library.setFolder(directory.path());
        library.setActive(true);
        QTRY_VERIFY_WITH_TIMEOUT(!library.busy(), 6000);
        QVERIFY(!library.errorMessage().isEmpty());
        QCOMPARE(library.totalCount(), 0);
        QCOMPARE(library.pageCount(), 0);
        QVERIFY(library.entries().isEmpty());
    }
    void slowEnumerationTimesOutWithoutIdlePolling() {
        QTemporaryDir directory;
        const auto helper = helperScript(directory, "exec /bin/sleep 20\n");
        QVERIFY(!helper.isEmpty());
        WallpaperLibrary library(nullptr, helper);
        library.setFolder(directory.path());
        library.setActive(true);
        QTRY_VERIFY_WITH_TIMEOUT(!library.busy(), 8000);
        QVERIFY(library.errorMessage().contains("timed out"));
        const auto token = library.generationToken();
        QSignalSpy changed(&library, &WallpaperLibrary::changed);
        QTest::qWait(80);
        QCOMPARE(changed.size(), 0);
        QCOMPARE(library.generationToken(), token);
    }
    void legacyValidReplyWithoutThumbnailIsNotSelectable() {
        QTemporaryDir directory;
        QVERIFY(writeFile(directory.filePath("image.png"), thumbnail()));
        const auto helper = helperScript(directory,
            "if [ \"$1\" = '--list-folder' ]; then exec '" + QByteArray(WALLPAPER_IMAGE_HELPER)
            + "' \"$@\"; fi\nprintf '%s' '{\"valid\":true,\"width\":32,\"height\":20,\"message\":\"Image validated.\"}'\n");
        QVERIFY(!helper.isEmpty());
        WallpaperLibrary library(nullptr, helper);
        library.setFolder(directory.path());
        library.setActive(true);
        QTRY_VERIFY_WITH_TIMEOUT(!library.busy(), 6000);
        QCOMPARE(library.entries().size(), 1);
        const auto entry = library.entries().first().toMap();
        QCOMPARE(entry.value("status").toString(), QStringLiteral("error"));
        QVERIFY(entry.value("thumbnail").toUrl().isEmpty());
        QVERIFY(entry.value("message").toString().contains("thumbnail"));
        QVERIFY(!entry.value("message").toString().contains("Image validated"));
    }
    void requiresExplicitActiveFolderAndValidLocalUrl() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto image = directory.filePath(QString::fromUtf8("photo #%, 日.png"));
        QVERIFY(writeFile(image, thumbnail()));
        WallpaperLibrary library(nullptr, QStringLiteral(WALLPAPER_IMAGE_HELPER));
        QCOMPARE(library.active(), false);
        library.setFolder(directory.path());
        QTest::qWait(20);
        QVERIFY(!library.busy());
        QCOMPARE(library.totalCount(), 0);
        library.setActive(true);
        QTRY_VERIFY_WITH_TIMEOUT(!library.busy(), 6000);
        QCOMPARE(library.totalCount(), 1);
        QCOMPARE(library.entries().first().toMap().value("path").toString(), image);
        QCOMPARE(library.entries().first().toMap().value("status").toString(), QStringLiteral("ready"));
        QCOMPARE(library.localFolderPath(QUrl::fromLocalFile(directory.path())), directory.path());
        QCOMPARE(library.localFolderPath(QUrl::fromLocalFile("/")), QStringLiteral("/"));
        for (const auto &url : {QUrl("https://example.org/folder"), QUrl("file://host/folder"),
                 QUrl("file:///tmp/a/../b"), QUrl("file:///tmp/a?query"), QUrl("file:///tmp/a#fragment"),
                 QUrl::fromLocalFile("relative"), QUrl::fromLocalFile("/tmp/line\nbreak"),
                 QUrl::fromLocalFile("/tmp/" + QString(4096, 'x'))})
            QVERIFY2(library.localFolderPath(url).isEmpty(), qPrintable(url.toString()));
        library.setActive(false);
        QCOMPARE(library.totalCount(), 0);
        QCOMPARE(library.pageCount(), 0);
        QVERIFY(library.entries().isEmpty());
        QVERIFY(!library.busy());
        QVERIFY(library.errorMessage().isEmpty());
        QCOMPARE(library.folder(), directory.path());
    }
};
QTEST_GUILESS_MAIN(WallpaperLibraryTest)
#include "wallpaper_library_test.moc"
