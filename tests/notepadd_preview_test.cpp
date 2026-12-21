#include "notepadd/editor_tabs.h"
#include "notepadd/note_preview.h"
#include "accountsd/fastmail_note_mime.h"

#include <QBuffer>
#include <QFile>
#include <QImage>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QUrl>
#include <QtTest>

using namespace HyprShelld;

namespace {
const QString account = "d5c00d45-c181-40e0-aa6f-4bb06cf4a885";
const QString generation = "29252794-245c-402f-ae43-c1fb5308ec5a";
const QString remote = "935b693b-14ff-4c65-90dc-e9e2aa98a8eb";

QByteArray picture(QSize size, Qt::GlobalColor color, const char *format)
{
    QImage photo(size, QImage::Format_RGB32);
    photo.fill(color);
    photo.setPixelColor(size.width() - 1, size.height() - 1, Qt::yellow);
    photo.setText("Description", "Metadata preserved only in the exported original");
    QBuffer bytes;
    if (!bytes.open(QIODevice::WriteOnly) || !photo.save(&bytes, format))
        return {};
    return bytes.data();
}

QByteArray multipart(const QByteArray &html, const QByteArray &png = picture({1600, 1200}, Qt::cyan, "PNG"),
                     const QByteArray &jpeg = {})
{
    auto message = "X-Uniform-Type-Identifier: com.apple.mail-note\r\nX-Universally-Unique-Identifier: "
        + remote.toLatin1() + "\r\nSubject: Field notes\r\nMIME-Version: 1.0\r\n"
        "Content-Type: multipart/related; boundary=note\r\n\r\n"
        "--note\r\nContent-Type: text/html; charset=UTF-8\r\n\r\n" + html +
        "\r\n--note\r\nContent-Type: image/png\r\nContent-ID: <A@B>\r\n"
        "Content-Transfer-Encoding: base64\r\n\r\n" + png.toBase64();
    if (!jpeg.isEmpty())
        message += "\r\n--note\r\nContent-Type: image/jpeg\r\nContent-ID: <C@D>\r\n"
                   "Content-Disposition: attachment\r\nContent-Transfer-Encoding: base64\r\n\r\n"
            + jpeg.toBase64();
    return message + "\r\n--note--\r\n";
}
}

class NotepaddPreviewTest final : public QObject {
    Q_OBJECT
    QTemporaryDir home;

    void import(EditorTabs &tabs, const QByteArray &raw)
    {
        tabs.startRecovery();
        auto *sync = tabs.noteSync();
        QSignalSpy calls(sync, &NoteSync::requested);
        auto reply = [&](const QJsonDocument &response) {
            QCOMPARE(calls.size(), 1);
            sync->complete(calls.takeFirst().at(0).toULongLong(), response.toJson());
        };
        sync->start();
        reply(QJsonDocument(QJsonArray{QJsonObject{{"id", account}, {"generation", generation},
                                                   {"label", "Fastmail"}, {"provider", "fastmail"}}}));
        QJsonObject note{{"id", remote}, {"etag", "21:54"}};
        reply(QJsonDocument(QJsonObject{{"notes", QJsonArray{note}}}));
        note = Accounts::FastmailNoteMime::decode(raw);
        QVERIFY(!note.isEmpty());
        note.insert("id", remote);
        note.insert("etag", "21:54");
        note.insert("favorite", false);
        note.insert("readonly", false);
        note.insert("original", QString::fromLatin1(raw.toBase64()));
        reply(QJsonDocument(QJsonObject{{"note", note}}));
        QVERIFY(calls.isEmpty());
        QVERIFY(sync->select(generation));
        auto *library = tabs.library();
        QCOMPARE(library->count(), 1);
        QVERIFY(tabs.openNote(library->data(library->index(0), library->roleNames().key("noteId")).toString()));
    }

private slots:
    void init()
    {
        QVERIFY(home.isValid());
        const auto root = home.filePath(QTest::currentTestFunction());
        for (auto *name : {"XDG_DATA_HOME", "XDG_STATE_HOME", "HOME", "XDG_RUNTIME_DIR"})
            QVERIFY(qputenv(name, root.toUtf8()));
    }

    void originalSurvivesEditsAndRestart()
    {
        const auto raw = multipart("<b>First</b><img src='cid:A%40B'><i>Last</i>"
                                   "<img src='file:///tmp/test.png'><img src='https://invalid.example/photo'>");
        QString id;
        NotePreview preview;
        {
            EditorTabs tabs;
            import(tabs, raw);
            auto *doc = tabs.current();
            id = doc->noteId();
            const auto revision = doc->noteRevision();
            doc->setText("A local change");
            preview.load(tabs.library(), id, revision);
            QTRY_VERIFY(!preview.busy());
            QCOMPARE(preview.title(), "Field notes");
            const auto blocks = preview.blocks();
            QCOMPARE(blocks.size(), 5);
            QVERIFY(blocks[0].toMap()["html"].toString().contains("<b>First</b>"));
            QCOMPARE(preview.thumbnail(blocks[1].toMap()["imageKey"].toString()).pixelColor(0, 0), QColor(Qt::cyan));
            QVERIFY(blocks[2].toMap()["html"].toString().contains("<i>Last</i>"));
            QCOMPARE(blocks[3].toMap()["kind"], "missing");
            QCOMPARE(blocks[4].toMap()["kind"], "missing");
            QCOMPARE(doc->text(), "A local change");
            QVERIFY(tabs.flushNotes());
            QVERIFY(tabs.library()->originalMessage(id, revision).isEmpty());
            preview.load(tabs.library(), id, revision);
            QVERIFY(!preview.busy() && preview.title().isEmpty() && preview.blocks().isEmpty());
        }
        EditorTabs tabs;
        tabs.startRecovery();
        QVERIFY(tabs.openNote(id));
        QCOMPARE(tabs.current()->text(), "A local change");
        const auto revision = tabs.current()->noteRevision();
        preview.load(tabs.library(), id, revision);
        QTRY_VERIFY(!preview.busy());
        QCOMPARE(preview.blocks().size(), 5);
        QCOMPARE(tabs.library()->originalMessage(id, revision), raw);
    }

    void standaloneImage()
    {
        EditorTabs tabs;
        const auto raw = multipart("<html><body></body></html>").replace("Content-ID: <A@B>\r\n", "");
        import(tabs, raw);
        NotePreview preview;
        auto *doc = tabs.current();
        preview.load(tabs.library(), doc->noteId(), doc->noteRevision());
        QTRY_VERIFY(!preview.busy());
        QCOMPARE(preview.blocks().size(), 2);
        QCOMPARE(preview.blocks().first().toMap()["kind"], "embedded");
        QCOMPARE(preview.blocks().last().toMap()["kind"], "image");
        const auto key = preview.blocks().last().toMap()["imageKey"].toString();
        QVERIFY(!key.isEmpty());
        QVERIFY(preview.openImage(key));
        QTRY_VERIFY(!preview.imageLoading());
        QCOMPARE(preview.fullImage().size(), QSize(1600, 1200));
    }

    void selectsAndSavesOriginalImageParts()
    {
        const auto png = picture({2048, 1536}, Qt::cyan, "PNG");
        const auto jpeg = picture({1200, 1800}, Qt::red, "JPEG");
        QVERIFY(!png.isEmpty() && !jpeg.isEmpty());
        // The references deliberately differ from the MIME part order.
        const auto raw = multipart("<img src='cid:C@D'>"
            "<object type='application/x-apple-msg-attachment' data='cid:A%40B'></object>"
            "<img src='cid:A@B'><img src='cid:missing'>", png, jpeg);
        EditorTabs tabs;
        import(tabs, raw);
        NotePreview preview;
        const auto *doc = tabs.current();
        preview.load(tabs.library(), doc->noteId(), doc->noteRevision());
        QTRY_VERIFY(!preview.busy());
        const auto blocks = preview.blocks();
        QCOMPARE(blocks.size(), 4);
        const auto portrait = blocks[0].toMap()["imageKey"].toString();
        const auto landscape = blocks[1].toMap()["imageKey"].toString();
        QVERIFY(!portrait.isEmpty() && !landscape.isEmpty() && portrait != landscape);
        QCOMPARE(blocks[2].toMap()["imageKey"].toString(), landscape);
        QCOMPARE(blocks[3].toMap()["kind"], "missing");
        QVERIFY(!blocks[3].toMap().contains("imageKey"));
        QCOMPARE(preview.thumbnail(portrait).size(), QSize(800, 1200));
        QCOMPARE(preview.thumbnail(landscape).size(), QSize(1600, 1200));

        const auto pngUrl = QUrl::fromLocalFile(home.filePath("landscape.png"));
        const auto jpgUrl = QUrl::fromLocalFile(home.filePath("portrait.jpg"));
        QVERIFY(!preview.openImage({}));
        QVERIFY(!preview.openImage("C@D"));
        QVERIFY(!preview.saveImage(portrait, jpgUrl).isEmpty());
        QVERIFY(preview.openImage(portrait));
        QVERIFY(preview.imageLoading());
        QVERIFY(!preview.saveImage(portrait, jpgUrl).isEmpty());
        // Switch before the first decode can deliver its result.
        QVERIFY(preview.openImage(landscape));
        QCOMPARE(preview.imageKey(), landscape);
        QVERIFY(preview.fullImage().isNull());
        QTRY_VERIFY(!preview.imageLoading());
        QCOMPARE(preview.imageSuffix(), "png");
        QCOMPARE(preview.fullImage().size(), QSize(2048, 1536));
        QCOMPARE(preview.fullImage().pixelColor(2047, 1535), QColor(Qt::yellow));
        QVERIFY(preview.fullImage().textKeys().isEmpty());
        QVERIFY(!preview.saveImage(portrait, jpgUrl).isEmpty());
        QVERIFY(!preview.saveImage(landscape, jpgUrl).isEmpty());
        QVERIFY(!QFile::exists(jpgUrl.toLocalFile()));
        QVERIFY(preview.saveImage(landscape, pngUrl).isEmpty());
        QVERIFY(!preview.saveImage(landscape, pngUrl).isEmpty());
        QFile savedPng(pngUrl.toLocalFile());
        QVERIFY(savedPng.open(QIODevice::ReadOnly));
        QCOMPARE(savedPng.readAll(), png);

        QVERIFY(preview.openImage(portrait));
        QVERIFY(preview.fullImage().isNull());
        QTRY_VERIFY(!preview.imageLoading());
        QCOMPARE(preview.imageKey(), portrait);
        QCOMPARE(preview.imageSuffix(), "jpg");
        QCOMPARE(preview.fullImage().size(), QSize(1200, 1800));
        QCOMPARE(preview.fullImage().pixelColor(0, 0), QImage::fromData(jpeg, "JPEG").pixelColor(0, 0));
        QVERIFY(preview.saveImage(portrait, jpgUrl).isEmpty());
        QFile savedJpeg(jpgUrl.toLocalFile());
        QVERIFY(savedJpeg.open(QIODevice::ReadOnly));
        QCOMPARE(savedJpeg.readAll(), jpeg);
        QCOMPARE(tabs.library()->originalMessage(doc->noteId(), doc->noteRevision()), raw);
    }

    void closeClearAndReloadInvalidatePendingImages()
    {
        EditorTabs tabs;
        import(tabs, multipart("<img src='cid:A@B'>", picture({1800, 1350}, Qt::green, "PNG")));
        const auto *doc = tabs.current();
        NotePreview preview;
        auto load = [&] { preview.load(tabs.library(), doc->noteId(), doc->noteRevision()); };
        auto key = [&] { return preview.blocks().value(0).toMap()["imageKey"].toString(); };
        auto closed = [&] {
            return preview.imageKey().isEmpty() && preview.imageSuffix().isEmpty()
                && !preview.imageLoading() && preview.fullImage().isNull();
        };
        const auto destination = QUrl::fromLocalFile(home.filePath("stale.png"));
        load();
        QTRY_VERIFY(!preview.busy());
        const auto old = key();
        QVERIFY(!old.isEmpty());
        QVERIFY(preview.openImage(old));
        preview.closeImage();
        QVERIFY(closed());
        QVERIFY(QThreadPool::globalInstance()->waitForDone(5000));
        QCoreApplication::processEvents();
        QVERIFY(closed());
        QVERIFY(!preview.saveImage(old, destination).isEmpty());

        QVERIFY(preview.openImage(old));
        load();
        QVERIFY(closed());
        QVERIFY(!preview.openImage(old));
        QTRY_VERIFY(!preview.busy());
        const auto current = key();
        QVERIFY(!current.isEmpty() && old != current);
        QVERIFY(preview.openImage(current));
        QVERIFY(!preview.openImage(old));
        QCOMPARE(preview.imageKey(), current);
        QTRY_VERIFY(!preview.imageLoading());
        const auto original = preview.fullImage();
        QCOMPARE(original.size(), QSize(1800, 1350));
        QVERIFY(!preview.openImage(old));
        QVERIFY(!preview.saveImage(old, destination).isEmpty());
        QCOMPARE(preview.imageKey(), current);
        QCOMPARE(preview.fullImage(), original);
        QVERIFY(!QFile::exists(destination.toLocalFile()));

        preview.closeImage();
        QVERIFY(closed());
        QVERIFY(!preview.saveImage(current, destination).isEmpty());
        QVERIFY(preview.openImage(current));
        preview.clear();
        QVERIFY(closed());
        QVERIFY(preview.blocks().isEmpty());
        QVERIFY(QThreadPool::globalInstance()->waitForDone(5000));
        QCoreApplication::processEvents();
        QVERIFY(closed());
        QVERIFY(!preview.openImage(current));
        QVERIFY(!preview.saveImage(current, destination).isEmpty());
        QVERIFY(!QFile::exists(destination.toLocalFile()));
    }

    void largePicturesShareTheThumbnailBudget()
    {
        EditorTabs tabs;
        const auto png = picture({2100, 1575}, Qt::cyan, "PNG");
        auto raw = multipart(QByteArray("<img src='cid:A@B'>").repeated(5), png);
        const auto end = raw.indexOf("\r\n--note--");
        QVERIFY(end > 0);
        for (int i = 0; i < 5; ++i)
            raw.insert(end, "\r\n--note\r\nContent-Type: image/png\r\nContent-ID: <photo"
                + QByteArray::number(i) + ">\r\nContent-Transfer-Encoding: base64\r\n\r\n" + png.toBase64());
        import(tabs, raw);
        const auto *doc = tabs.current();
        NotePreview preview;
        preview.load(tabs.library(), doc->noteId(), doc->noteRevision());
        QTRY_VERIFY(!preview.busy());
        QSet<QString> keys;
        qint64 pixels = 0;
        for (const auto &block : preview.blocks()) {
            const auto data = block.toMap();
            if (data["kind"] != "image")
                continue;
            keys.insert(data["imageKey"].toString());
            const auto image = preview.thumbnail(data["imageKey"].toString());
            QVERIFY(!image.isNull());
            pixels += image.width() * image.height();
        }
        QCOMPARE(keys.size(), 6);
        QVERIFY(pixels <= 8 * 1024 * 1024);
        QVERIFY(preview.openImage(preview.blocks().last().toMap()["imageKey"].toString()));
        QTRY_VERIFY(!preview.imageLoading());
        QCOMPARE(preview.fullImage().size(), QSize(2100, 1575));
    }

    void supersededAndBounded()
    {
        EditorTabs tabs;
        import(tabs, multipart("Before" + QByteArray("<img src='cid:A@B'>").repeated(9)));
        NotePreview preview;
        auto *doc = tabs.current();
        auto load = [&] { preview.load(tabs.library(), doc->noteId(), doc->noteRevision()); };
        load();
        preview.clear();
        QVERIFY(preview.blocks().isEmpty());
        for (int i = 0; i < 50; ++i)
            load();
        QTRY_VERIFY(!preview.busy());
        int photos = 0, missing = 0;
        for (const auto &block : preview.blocks()) {
            const auto kind = block.toMap()["kind"];
            if (kind == "missing")
                QVERIFY(!block.toMap().contains("imageKey"));
            photos += kind == "image";
            missing += kind == "missing";
        }
        QCOMPARE(photos, 4);
        QCOMPARE(missing, 5);
        load();
        preview.load(tabs.library(), "unknown", "unknown");
        QThreadPool::globalInstance()->waitForDone();
        QCoreApplication::processEvents();
        QVERIFY(preview.blocks().isEmpty());
        QVERIFY(!preview.busy());
    }
};

QTEST_GUILESS_MAIN(NotepaddPreviewTest)
#include "notepadd_preview_test.moc"
