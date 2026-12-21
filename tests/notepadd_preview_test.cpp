#include "notepadd/editor_tabs.h"
#include "notepadd/note_preview.h"
#include "accountsd/fastmail_note_mime.h"

#include <QBuffer>
#include <QImage>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QtTest>

using namespace HyprShelld;

namespace {
const QString account = "d5c00d45-c181-40e0-aa6f-4bb06cf4a885";
const QString generation = "29252794-245c-402f-ae43-c1fb5308ec5a";
const QString remote = "935b693b-14ff-4c65-90dc-e9e2aa98a8eb";

QByteArray multipart(const QByteArray &html)
{
    QImage photo(1600, 1200, QImage::Format_RGB32);
    photo.fill(Qt::cyan);
    QBuffer bytes;
    bytes.open(QIODevice::WriteOnly);
    if (!photo.save(&bytes, "PNG"))
        return {};
    return "X-Uniform-Type-Identifier: com.apple.mail-note\r\nX-Universally-Unique-Identifier: "
        + remote.toLatin1() + "\r\nSubject: Field notes\r\nMIME-Version: 1.0\r\n"
        "Content-Type: multipart/related; boundary=note\r\n\r\n"
        "--note\r\nContent-Type: text/html; charset=UTF-8\r\n\r\n" + html +
        "\r\n--note\r\nContent-Type: image/png\r\nContent-ID: <A@B>\r\n"
        "Content-Transfer-Encoding: base64\r\n\r\n" + bytes.data().toBase64() + "\r\n--note--\r\n";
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
            QCOMPARE(blocks[1].toMap()["picture"].value<QImage>().pixelColor(0, 0), QColor(Qt::cyan));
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
