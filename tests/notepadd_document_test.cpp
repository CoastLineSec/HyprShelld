#include "notepadd/text_document.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <sys/stat.h>
#include <unistd.h>

using HyprShelld::TextDocument;

namespace {
bool put(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.flush();
}

QByteArray readFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
}
} // namespace

class NotepaddDocumentTest final : public QObject {
    Q_OBJECT

private slots:
    void newEditSaveAndReopen()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath("first #1 – 猫.txt");
        const auto url = QUrl::fromLocalFile(path);
        TextDocument doc;
        QSignalSpy changes(&doc, &TextDocument::modifiedChanged);
        QSignalSpy titles(&doc, &TextDocument::titleChanged);
        QSignalSpy paths(&doc, &TextDocument::fileUrlChanged);
        QCOMPARE(doc.title(), QStringLiteral("Untitled"));
        QVERIFY(!doc.modified());
        QVERIFY(!doc.save());
        QVERIFY(!doc.error().isEmpty());
        doc.clearError();
        QVERIFY(doc.error().isEmpty());

        const auto original = QStringLiteral("Tuesday\n\nText — 🦋\n");
        doc.setText(original);
        doc.setText(original);
        QCOMPARE(changes.size(), 1);
        QVERIFY(doc.modified());
        QVERIFY2(doc.saveAs(url), qPrintable(doc.error()));
        QCOMPARE(changes.size(), 2);
        QCOMPARE(titles.size(), 1);
        QCOMPARE(paths.size(), 1);
        QCOMPARE(doc.fileUrl(), url);
        QCOMPARE(doc.title(), QFileInfo(path).fileName());
        QCOMPARE(readFile(path), original.toUtf8());
        QVERIFY(!doc.modified());
        QVERIFY(!QFileInfo(path).permission(QFileDevice::ReadOther));

        doc.setText("different");
        doc.setText(original);
        QVERIFY(!doc.modified());
        QCOMPARE(changes.size(), 4);
        doc.setText("saved edit");
        QVERIFY2(doc.save(), qPrintable(doc.error()));
        QCOMPARE(readFile(path), QByteArray("saved edit"));
        doc.newDocument();
        QVERIFY(doc.fileUrl().isEmpty());
        QVERIFY(doc.text().isEmpty());
        QVERIFY(!doc.modified());
        QVERIFY2(doc.open(url), qPrintable(doc.error()));
        QCOMPARE(doc.text(), QStringLiteral("saved edit"));
        QCOMPARE(doc.lineEnding(), QStringLiteral("LF"));
    }

    void saveOriginalImage_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<QByteArray>("type");
        QTest::newRow("png") << QStringLiteral("Trip #1 – 猫.PnG") << QByteArray("image/png");
        QTest::newRow("jpg") << QStringLiteral("photo.jpg") << QByteArray("image/jpeg");
        QTest::newRow("jpeg") << QStringLiteral("photo.JPEG") << QByteArray("image/jpeg");
        QTest::newRow("webp") << QStringLiteral("image.WeBp") << QByteArray("image/webp");
    }

    void saveOriginalImage()
    {
        QFETCH(QString, name);
        QFETCH(QByteArray, type);
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath(name);
        const auto url = QUrl::fromLocalFile(path);
        // The decoder validates the image. Export must preserve every byte, including NULs.
        const auto bytes = QByteArray::fromHex("00feff0d0a01007fff");
        const auto error = TextDocument::saveOriginalImage(url, bytes, type);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(readFile(path), bytes);
        struct stat st{};
        QVERIFY(!::stat(QFile::encodeName(path), &st));
        QCOMPARE(st.st_mode & 0777, 0600U);
        QVERIFY(!TextDocument::saveOriginalImage(url, "replacement", type).isEmpty());
        QCOMPARE(readFile(path), bytes);
        QCOMPARE(QDir(dir.path()).entryList(QDir::Files | QDir::Hidden), QStringList{name});
    }

    void rejectsInvalidImageTargets()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath("picture.png");
        const auto url = QUrl::fromLocalFile(path);
        for (const auto *type : {"image/jpeg", "image/webp", "image/gif", "text/html", ""})
            QVERIFY(!TextDocument::saveOriginalImage(url, "image", type).isEmpty());
        QVERIFY(!TextDocument::saveOriginalImage(url, {}, "image/png").isEmpty());
        const auto mismatch = QUrl::fromLocalFile(path + ".txt");
        const auto error = TextDocument::saveOriginalImage(mismatch, "image", "image/png");
        QVERIFY(error.contains(".png"));
        QVERIFY(!QFileInfo::exists(mismatch.toLocalFile()));
        for (const auto &bad : {QUrl("https://example.org/a.png"), QUrl("file://remote/a.png"),
                                QUrl("file:relative.png"), QUrl(url.toString() + "?query"),
                                QUrl::fromLocalFile(dir.path() + "/missing/picture.png")})
            QVERIFY(!TextDocument::saveOriginalImage(bad, "image", "image/png").isEmpty());
        QVERIFY(!QFileInfo::exists(path));
        const auto link = dir.filePath("alias.png");
        QVERIFY(QFile::link(path, link));
        QVERIFY(!TextDocument::saveOriginalImage(QUrl::fromLocalFile(link), "image", "image/png").isEmpty());
        QVERIFY(!QFileInfo::exists(path));
    }

    void retainsFormat_data()
    {
        QTest::addColumn<QByteArray>("signature");
        QTest::addColumn<QByteArray>("separator");
        QTest::addColumn<bool>("trailing");
        for (const bool bom : {false, true}) {
            for (const bool crlf : {false, true}) {
                for (const bool trailing : {false, true}) {
                    const auto tag = QByteArray(bom ? "bom-" : "") + (crlf ? "crlf-" : "lf-")
                        + (trailing ? "terminated" : "unterminated");
                    QTest::newRow(tag.constData()) << QByteArray(bom ? "\xef\xbb\xbf" : "")
                        << QByteArray(crlf ? "\r\n" : "\n") << trailing;
                }
            }
        }
    }

    void retainsFormat()
    {
        QFETCH(QByteArray, signature);
        QFETCH(QByteArray, separator);
        QFETCH(bool, trailing);
        QTemporaryDir dir;
        const auto path = dir.filePath("notes.txt");
        const auto body = QStringLiteral("Hello\tworld\u00a0…\u2028✓");
        const auto bytes = signature + body.toUtf8() + separator + "two" + (trailing ? separator : QByteArray{});
        QVERIFY(put(path, bytes));
        QVERIFY(!::chmod(QFile::encodeName(path), 0640));
        TextDocument doc;
        QVERIFY2(doc.open(QUrl::fromLocalFile(path)), qPrintable(doc.error()));
        QCOMPARE(doc.text(), body + "\ntwo" + (trailing ? "\n" : ""));
        QCOMPARE(doc.lineEnding(), separator == "\n" ? "LF" : "CRLF");
        doc.setText("new " + doc.text());
        QVERIFY2(doc.save(), qPrintable(doc.error()));
        QCOMPARE(readFile(path), QByteArray(bytes).insert(signature.size(), "new "));
        struct stat st{};
        QVERIFY(!::stat(QFile::encodeName(path), &st));
        QCOMPARE(st.st_mode & 0777, 0640U);
        doc.newDocument();
        QCOMPARE(doc.lineEnding(), QStringLiteral("LF"));
        QVERIFY(doc.saveAs(QUrl::fromLocalFile(dir.filePath("blank"))));
        QCOMPARE(QFileInfo(dir.filePath("blank")).size(), 0);
    }

    void untitledDraft()
    {
        TextDocument doc;
        QVERIFY(doc.draft().isNull());
        const auto text = QStringLiteral("\ufeffField notes\u00a0— 🦋\n\n\tFriday\n");
        doc.setText(text);
        TextDocument restored;
        QSignalSpy recovery(&restored, &TextDocument::recoveryChanged);
        QVERIFY(restored.restoreDraft(doc.draft()));
        QVERIFY(restored.recovered());
        QVERIFY(restored.modified());
        QVERIFY(!restored.originalChanged());
        QVERIFY(restored.fileUrl().isEmpty());
        QCOMPARE(restored.text(), text);
        QCOMPARE(recovery.size(), 1);
        restored.setText({});
        QVERIFY(!restored.recovered());
        QVERIFY(!restored.modified());
        QVERIFY(restored.draft().isNull());
        QCOMPARE(recovery.size(), 2);
    }

    void namedDraft_data() { retainsFormat_data(); }

    void namedDraft()
    {
        QFETCH(QByteArray, signature);
        QFETCH(QByteArray, separator);
        QFETCH(bool, trailing);
        QTemporaryDir dir;
        const auto path = dir.filePath("R&D #1 – 猫.txt");
        const auto url = QUrl::fromLocalFile(path);
        const auto original = signature + "first" + separator + "second" + (trailing ? separator : QByteArray{});
        QVERIFY(put(path, original));
        TextDocument doc;
        QVERIFY(doc.open(url));
        const auto saved = doc.text();
        doc.setText("new " + saved);
        const auto bytes = doc.draft();
        TextDocument restored;
        QVERIFY(restored.restoreDraft(bytes));
        QCOMPARE(restored.fileUrl(), url);
        QCOMPARE(restored.lineEnding(), doc.lineEnding());
        QCOMPARE(restored.text(), doc.text());
        QVERIFY(restored.modified());
        QVERIFY(restored.recovered());
        QVERIFY(!restored.originalChanged());
        QCOMPARE(readFile(path), original);
        restored.setText(saved);
        QVERIFY(!restored.modified());
        QVERIFY(!restored.recovered());
        QVERIFY(restored.restoreDraft(bytes));
        QVERIFY(restored.save());
        QVERIFY(!restored.modified());
        QVERIFY(!restored.recovered());
        QVERIFY(restored.draft().isNull());
        QCOMPARE(readFile(path), QByteArray(original).insert(signature.size(), "new "));

        // A crash after a successful save can leave the old recovery copy.
        TextDocument stale;
        QVERIFY(stale.restoreDraft(bytes));
        QVERIFY(stale.originalChanged());
        QVERIFY(!stale.save());
    }

    void changedOriginal_data()
    {
        QTest::addColumn<QString>("change");
        QTest::newRow("replacement") << QStringLiteral("replace");
        QTest::newRow("removed") << QStringLiteral("remove");
        QTest::newRow("symlink") << QStringLiteral("link");
    }

    void changedOriginal()
    {
        QFETCH(QString, change);
        QTemporaryDir dir;
        const auto path = dir.filePath("note");
        const auto other = dir.filePath("other");
        const auto url = QUrl::fromLocalFile(path);
        QVERIFY(put(path, "\xef\xbb\xbf" "one\r\ntwo"));
        QVERIFY(put(other, "external"));
        TextDocument doc;
        QVERIFY(doc.open(url));
        doc.setText({});
        QVERIFY(QFile::remove(path));
        if (change == "replace")
            QVERIFY(QFile::rename(other, path));
        else if (change == "link")
            QVERIFY(QFile::link(other, path));
        TextDocument restored;
        QVERIFY(restored.restoreDraft(doc.draft()));
        QCOMPARE(restored.fileUrl(), url);
        QVERIFY(restored.text().isEmpty());
        QVERIFY(restored.modified());
        QVERIFY(restored.recovered());
        QVERIFY(restored.originalChanged());
        QVERIFY(!restored.save());
        restored.setText("external");
        QVERIFY(restored.modified());
        restored.setText("rescue\n");
        TextDocument again;
        QVERIFY(again.restoreDraft(restored.draft()));
        QVERIFY(again.originalChanged());
        QVERIFY(!again.saveAs(url, true));
        if (change == "remove")
            QVERIFY(!QFileInfo::exists(path));
        else
            QCOMPARE(readFile(path), "external");
        const auto copy = dir.filePath("copy");
        QVERIFY(again.saveAs(QUrl::fromLocalFile(copy)));
        QCOMPARE(readFile(copy), "\xef\xbb\xbf" "rescue\r\n");
        QVERIFY(!again.modified());
        QVERIFY(!again.recovered());
        QVERIFY(!again.originalChanged());
    }

    void damagedDraftIsRejected()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath("note");
        QVERIFY(put(path, "original"));
        TextDocument doc;
        QVERIFY(doc.open(QUrl::fromLocalFile(path)));
        doc.setText("unsaved");
        const auto bytes = doc.draft();
        TextDocument other;
        other.setText("keep");
        for (qsizetype length = 0; length < bytes.size(); ++length)
            QVERIFY(!other.restoreDraft(bytes.first(length)));
        QVERIFY(!other.restoreDraft(bytes + "extra"));
        for (auto marker : {QChar(0xfdd0), QChar(0xfdd1)}) {
            const QString text = QStringLiteral("un") + marker + QStringLiteral("ed");
            auto legacy = bytes;
            const auto body = text.toUtf8();
            QCOMPARE(body.size(), 7);
            legacy.replace(bytes.size() - body.size(), body.size(), body);
            QVERIFY(!other.restoreDraft(legacy));
            doc.setText(text);
            QVERIFY(doc.draft().isEmpty());
            QVERIFY(!doc.save());
        }
        QVERIFY(!other.restoreDraft(QByteArray(bytes).replace(0, 1, "\xff")));
        QVERIFY(!other.restoreDraft(QByteArray(bytes).replace(bytes.size() - 1, 1, "\xff")));
        QVERIFY(!other.restoreDraft(QByteArray(TextDocument::maxDraftBytes + 1, 'x')));
        QVERIFY(other.fileUrl().isEmpty());
        QVERIFY(!other.recovered());
        QVERIFY(other.modified());
        QCOMPARE(other.text(), "keep");
        QCOMPARE(readFile(path), "original");
    }

    void draftSizeLimit()
    {
        TextDocument doc;
        doc.setText(QString(2 * 1024 * 1024, u'Ω'));
        TextDocument recovered;
        QVERIFY(recovered.restoreDraft(doc.draft()));
        QCOMPARE(recovered.text(), doc.text());
        doc.setText(doc.text() + "x");
        QVERIFY(doc.draft().isNull());
        doc.setText(QString(1, QChar(0xd800)));
        QVERIFY(doc.draft().isNull());
    }

    void rejectsUnsafeReads_data()
    {
        QTest::addColumn<QByteArray>("data");
        QTest::newRow("invalid UTF-8") << QByteArray("bad\xc3");
        QTest::newRow("UTF-16") << QByteArray::fromHex("fffe6100");
        QTest::newRow("embedded NUL") << QByteArray("abc\0def", 7);
        QTest::newRow("binary controls") << QByteArray("abc\x01");
        QTest::newRow("mixed endings") << QByteArray("abc\r\ndef\n");
        QTest::newRow("bare CR") << QByteArray("abc\rdef");
        QTest::newRow("opening frame marker") << QByteArray::fromHex("61efb79062");
        QTest::newRow("closing frame marker") << QByteArray::fromHex("61efb79162");
        QTest::newRow("literal paragraph separator") << QStringLiteral("abc\u2029def").toUtf8();
        QTest::newRow("large") << QByteArray(2 * 1024 * 1024 + 1, 'x');
    }

    void rejectsUnsafeReads()
    {
        QFETCH(QByteArray, data);
        QTemporaryDir dir;
        const auto original = QUrl::fromLocalFile(dir.filePath("original"));
        const auto path = dir.filePath("unsupported");
        QVERIFY(put(path, data));
        TextDocument doc;
        QVERIFY(doc.saveAs(original));
        doc.setText("keep this draft");
        QVERIFY(!doc.open(QUrl::fromLocalFile(path)));
        QVERIFY(!doc.error().isEmpty());
        QCOMPARE(doc.fileUrl(), original);
        QCOMPARE(doc.text(), QStringLiteral("keep this draft"));
        QVERIFY(doc.modified());
        QCOMPARE(readFile(path), data);
    }

    void replacementTracksOriginalFile()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath("note");
        const auto url = QUrl::fromLocalFile(path);
        TextDocument doc;
        doc.setText("draft");
        QVERIFY(put(path, "old"));
        QVERIFY(!doc.saveAs(url, true));
        QVERIFY(doc.prepareReplacement(url));
        doc.cancelReplacement();
        QVERIFY(!doc.saveAs(url, true));
        QCOMPARE(readFile(path), "old");

        QVERIFY(doc.prepareReplacement(url));
        QVERIFY(put(path, "someone else edited this"));
        QVERIFY(!doc.saveAs(url, true));
        QCOMPARE(readFile(path), "someone else edited this");
        QVERIFY(doc.prepareReplacement(url));
        QVERIFY(QFile::remove(path));
        QVERIFY(!doc.saveAs(url, true));
        QVERIFY(!QFileInfo::exists(path));

        QVERIFY(put(path, "same length"));
        QVERIFY(doc.prepareReplacement(url));
        QVERIFY(QFile::rename(path, dir.filePath("moved")));
        QVERIFY(put(path, "new version"));
        QVERIFY(!doc.saveAs(url, true));
        QCOMPARE(readFile(path), "new version");
        QCOMPARE(doc.text(), "draft");
        QVERIFY(doc.modified() && doc.fileUrl().isEmpty());
        QVERIFY(doc.prepareReplacement(url));
        QVERIFY(doc.saveAs(url, true));
        QCOMPARE(readFile(path), "draft");
        doc.setText("another change");
        QVERIFY(doc.save());
        QCOMPARE(readFile(path), "another change");
    }

    void protectsDestination()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath("note");
        const auto url = QUrl::fromLocalFile(path);
        QVERIFY(put(path, "original"));
        TextDocument doc;
        doc.setText("updated");
        QVERIFY(!doc.saveAs(url));
        QCOMPARE(readFile(path), QByteArray("original"));
        QVERIFY(doc.modified());
        QVERIFY(doc.fileUrl().isEmpty());
        QVERIFY(doc.prepareReplacement(url));
        QVERIFY2(doc.saveAs(url, true), qPrintable(doc.error()));
        QVERIFY(doc.error().isEmpty());
        QCOMPARE(readFile(path), QByteArray("updated"));

        doc.setText("unsaved");
        QVERIFY(put(path, "new on disk"));
        QVERIFY(!doc.save());
        QVERIFY(!doc.saveAs(url, true));
        QCOMPARE(readFile(path), QByteArray("new on disk"));
        QVERIFY(QFile::remove(path));
        QVERIFY(!doc.save());
        QVERIFY(!QFileInfo::exists(path));
        const auto replacement = dir.filePath("replacement");
        QVERIFY(put(replacement, "other document"));
        QVERIFY(QFile::link(replacement, path));
        QVERIFY(!doc.save());
        QVERIFY(!doc.saveAs(url, true));
        QCOMPARE(readFile(replacement), QByteArray("other document"));
        QVERIFY(QFile::remove(path));
        QVERIFY(put(path, "updated"));
        QVERIFY(!doc.save());
        QVERIFY(doc.modified());
        QCOMPARE(readFile(path), QByteArray("updated"));
        const auto copy = dir.filePath("rescue");
        QVERIFY(doc.saveAs(QUrl::fromLocalFile(copy)));
        QCOMPARE(readFile(copy), QByteArray("unsaved"));
    }

    void rejectsSpecialPaths()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath("source");
        const auto alias = dir.filePath("alias");
        const auto pipe = dir.filePath("pipe");
        QVERIFY(put(path, "old"));
        QVERIFY(QFile::link(path, alias));
        QVERIFY(!::mkfifo(QFile::encodeName(pipe), 0600));
        TextDocument doc;
        doc.setText("unsaved");
        for (const auto &url : {QUrl("https://example.org/text"), QUrl("file://remote/example"),
                               QUrl("file:relative"), QUrl("file:///tmp/a%00b"), QUrl::fromLocalFile(dir.path()),
                               QUrl::fromLocalFile(alias), QUrl::fromLocalFile(pipe)}) {
            QVERIFY(!doc.open(url));
            QVERIFY(!doc.saveAs(url, true));
            QVERIFY(doc.modified());
            QCOMPARE(doc.text(), QStringLiteral("unsaved"));
        }
        const auto hardLink = dir.filePath("hardlink");
        QVERIFY(!::link(QFile::encodeName(path), QFile::encodeName(hardLink)));
        QVERIFY(!doc.saveAs(QUrl::fromLocalFile(hardLink), true));
        QCOMPARE(readFile(path), QByteArray("old"));
        QCOMPARE(readFile(hardLink), QByteArray("old"));
    }

    void protectsReadOnlyFile()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath("read-only");
        QVERIFY(put(path, "original"));
        QVERIFY(!::chmod(QFile::encodeName(path), 0400));
        TextDocument doc;
        QVERIFY(doc.open(QUrl::fromLocalFile(path)));
        doc.setText("unsaved");
        QVERIFY(!doc.save());
        QVERIFY(doc.modified());
        QCOMPARE(readFile(path), QByteArray("original"));
        QVERIFY(doc.saveAs(QUrl::fromLocalFile(dir.filePath("copy"))));
        QCOMPARE(readFile(dir.filePath("copy")), QByteArray("unsaved"));
    }

    void excludesRecoveryStorage()
    {
        QTemporaryDir dir;
        const auto previous = qgetenv("XDG_STATE_HOME");
        const auto restore = qScopeGuard([&] {
            if (previous.isNull())
                qunsetenv("XDG_STATE_HOME");
            else
                qputenv("XDG_STATE_HOME", previous);
        });
        QVERIFY(dir.isValid());
        QVERIFY(qputenv("XDG_STATE_HOME", QFile::encodeName(dir.path())));
        const auto recovery = dir.filePath("hyprshelld/notepadd");
        QVERIFY(QDir().mkpath(recovery));
        const auto path = recovery + "/drafts.sqlite3";
        QVERIFY(put(path, "private"));
        TextDocument doc;
        doc.setText("unsaved");
        QVERIFY(!doc.open(QUrl::fromLocalFile(path)));
        QVERIFY(!doc.saveAs(QUrl::fromLocalFile(path), true));
        QVERIFY(!doc.saveAs(QUrl::fromLocalFile(path + "-journal")));
        const auto picture = QUrl::fromLocalFile(recovery + "/picture.jpg");
        QVERIFY(!TextDocument::saveOriginalImage(picture, "image", "image/jpeg").isEmpty());
        QVERIFY(!QFileInfo::exists(picture.toLocalFile()));
        QCOMPARE(readFile(path), "private");
        QVERIFY(doc.saveAs(QUrl::fromLocalFile(recovery + "-notes")));
    }

    void excludesPrivateMount()
    {
        QTemporaryDir dir;
        const auto previous = qgetenv("XDG_RUNTIME_DIR");
        const auto restore = qScopeGuard([&] {
            if (previous.isNull())
                qunsetenv("XDG_RUNTIME_DIR");
            else
                qputenv("XDG_RUNTIME_DIR", previous);
        });
        QVERIFY(dir.isValid());
        QVERIFY(qputenv("XDG_RUNTIME_DIR", QFile::encodeName(dir.path())));
        const auto mount = dir.filePath("private");
        QVERIFY(QDir().mkdir(mount));
        const auto marker = dir.filePath("hyprshelld-secret-mount");
        QVERIFY(put(marker, mount.toUtf8()));
        QVERIFY(!::chmod(QFile::encodeName(marker), 0600));
        const auto path = dir.filePath("private/document");
        QVERIFY(put(path, "private"));
        TextDocument doc;
        doc.setText("unsaved");
        QVERIFY(!doc.open(QUrl::fromLocalFile(path)));
        QVERIFY(!doc.saveAs(QUrl::fromLocalFile(path), true));
        QVERIFY(!doc.saveAs(QUrl::fromLocalFile(dir.filePath("private/new"))));
        const auto picture = QUrl::fromLocalFile(dir.filePath("private/picture.png"));
        QVERIFY(!TextDocument::saveOriginalImage(picture, "image", "image/png").isEmpty());
        QVERIFY(!QFileInfo::exists(picture.toLocalFile()));
        QCOMPARE(doc.text(), QStringLiteral("unsaved"));
        QCOMPARE(readFile(path), QByteArray("private"));
    }

    void limitsEncodedSizeAndPreservesDraft()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath("note");
        QVERIFY(put(path, "previous"));
        TextDocument doc;
        QVERIFY(doc.open(QUrl::fromLocalFile(path)));
        doc.setText(QString(1024 * 1024 + 1, u'Ω'));
        QVERIFY(!doc.save());
        QVERIFY(doc.modified());
        QCOMPARE(readFile(path), QByteArray("previous"));
        doc.setText(QString(1024 * 1024, u'Ω'));
        QVERIFY2(doc.save(), qPrintable(doc.error()));
        QCOMPARE(QFileInfo(path).size(), 2 * 1024 * 1024);
        doc.setText(QString(1, QChar(0xD800)));
        QVERIFY(!doc.save());
        QVERIFY(doc.modified());
        QCOMPARE(QFileInfo(path).size(), 2 * 1024 * 1024);
    }
};

QTEST_GUILESS_MAIN(NotepaddDocumentTest)
#include "notepadd_document_test.moc"
