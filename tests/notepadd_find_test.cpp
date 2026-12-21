#include "notepadd/editor_tabs.h"

#include <QTemporaryDir>
#include <QTest>
#include <QTextDocument>

using namespace HyprShelld;

class NotepaddFindTest final : public QObject {
    Q_OBJECT
    QTemporaryDir home;

    struct Editor {
        EditorTabs tabs;
        EditorFind *find = tabs.finder();
        QTextDocument doc;
        QPoint selection;

        explicit Editor(const QString &text)
        {
            doc.setPlainText(text);
            auto *note = tabs.current();
            note->setText(text);
            connect(&doc, &QTextDocument::contentsChanged, note, [this, note] {
                note->setText(doc.toRawText().replace(QChar::ParagraphSeparator, u'\n'));
            });
            connect(find, &EditorFind::selectRange, &doc, [this](int from, int to) {
                selection = QPoint(from, to);
                find->selectionChanged(from, to);
            });
        }
    };

private slots:
    void initTestCase()
    {
        QVERIFY(home.isValid());
        for (const auto *name : {"XDG_DATA_HOME", "XDG_STATE_HOME", "HOME", "XDG_RUNTIME_DIR"})
            QVERIFY(qputenv(name, home.path().toUtf8()));
    }

    void scopedUndoAndNavigation()
    {
        Editor e("go go go go");
        auto *f = e.find;
        QVERIFY(f->open(&e.doc, 3, 8, Qt::yellow));
        f->query("go", true, true, false, true);
        QTRY_VERIFY(!f->busy());
        QCOMPARE(f->count(), 2);
        QCOMPARE(e.selection, QPoint(3, 5));
        f->navigate(true, 3, 5);
        QCOMPARE(e.selection, QPoint(6, 8));
        f->navigate(false, 6, 8);
        QCOMPARE(f->current(), 1);
        f->replace("begin", false, 3, 5);
        QTRY_VERIFY(!f->busy());
        QCOMPARE(e.doc.toPlainText(), "go begin go go");
        QCOMPARE(e.selection, QPoint(9, 11));
        f->query("begin|go", true, true, true, true);
        QTRY_VERIFY(!f->busy());
        QCOMPARE(f->count(), 2);
        f->replace("done", true, 9, 11);
        QTRY_VERIFY(!f->busy());
        QCOMPARE(f->replaced(), 2);
        QCOMPARE(e.doc.toPlainText(), "go done done go");
        e.doc.undo();
        QTRY_VERIFY(!f->busy());
        QCOMPARE(e.doc.toPlainText(), "go begin go go");
        QCOMPARE(f->count(), 2);
        e.doc.redo();
        QTRY_VERIFY(!f->busy());
        QCOMPARE(e.doc.toPlainText(), "go done done go");
        QCOMPARE(f->count(), 0);
        f->query("done", true, true, false, true);
        QTRY_VERIFY(!f->busy());
        QCOMPARE(f->count(), 2);
    }

    void emptySelectionStaysScoped()
    {
        Editor e("aaa");
        auto *f = e.find;
        QVERIFY(f->open(&e.doc, 1, 2, Qt::yellow));
        f->query("a", true, false, false, true);
        QTRY_VERIFY(!f->busy());
        f->replace("", true, 1, 2);
        QTRY_VERIFY(!f->busy());
        QCOMPARE(e.doc.toPlainText(), "aa");
        QCOMPARE(f->count(), 0);
        e.doc.undo();
        QTRY_VERIFY(!f->busy());
        QCOMPARE(f->count(), 1);
        f->navigate(false, 0, 0);
        QCOMPARE(e.selection, QPoint(1, 2));
    }

    void patternsAndAtomicFailure()
    {
        const QString original = QStringLiteral("1:a\u00a02:b");
        Editor e(original);
        auto *f = e.find;
        QVERIFY(f->open(&e.doc, 0, 0, Qt::yellow));
        f->query("(", true, false, true, false);
        QTRY_VERIFY(!f->busy());
        QVERIFY(!f->error().isEmpty());
        f->query("(\\d):(\\w)", true, false, true, false);
        QTRY_VERIFY(!f->busy());
        QCOMPARE(f->count(), 2);
        f->replace("$3", true, 0, 3);
        QTRY_VERIFY(!f->busy());
        QVERIFY(!f->error().isEmpty());
        QCOMPARE(e.doc.toRawText(), original);
        QVERIFY(!e.doc.isUndoAvailable());
        f->replace("$2\\n$1", true, 0, 3);
        QTRY_VERIFY(!f->busy());
        QCOMPARE(e.tabs.current()->text(), QStringLiteral("a\n1\u00a0b\n2"));
        e.doc.undo();
        QTRY_VERIFY(!f->busy());
        QCOMPARE(e.doc.toRawText(), original);
        f->query("(?=\\d)", true, false, true, false);
        QTRY_VERIFY(!f->busy());
        QCOMPARE(e.selection, QPoint(0, 0));
        f->replace("#", false, 0, 0);
        QTRY_VERIFY(!f->busy());
        QCOMPARE(e.selection, QPoint(5, 5));
    }

    void denseBatchKeepsEarlierUndo()
    {
        const QString original(6000, 'a');
        Editor e(original);
        QTextCursor(&e.doc).insertText("prefix ");
        auto *f = e.find;
        QVERIFY(f->open(&e.doc, 100, 200, Qt::yellow));
        f->query("a", true, false, false, false);
        QTRY_VERIFY(!f->busy());
        QCOMPARE(f->count(), 6000);
        QVERIFY(f->count() > f->highlightLimit());
        f->selectionChanged(0, 0);
        f->navigate(true, 0, 0);
        QCOMPARE(f->current(), 6000);
        QCOMPARE(e.selection, QPoint(6006, 6007));
        f->replace("bb", true, 0, 0);
        QTRY_VERIFY(!f->busy());
        QCOMPARE(f->replaced(), 6000);
        QCOMPARE(e.doc.toPlainText(), "prefix " + QString(12000, 'b'));
        QVERIFY(!f->hasScope());
        e.doc.undo();
        QTRY_VERIFY(!f->busy());
        QCOMPARE(e.doc.toPlainText(), "prefix " + original);
        QCOMPARE(f->count(), 6000);
        e.doc.undo();
        QCOMPARE(e.doc.toPlainText(), original);
    }

    void encodedLimit()
    {
        QFile file(home.filePath("dos.txt"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write("\xef\xbb\xbfX\r\n"), 6);
        file.close();
        Editor e("X\n");
        QVERIFY(e.tabs.current()->open(QUrl::fromLocalFile(file.fileName())));
        auto *f = e.find;
        QVERIFY(f->open(&e.doc, 0, 0, Qt::yellow));
        f->query("X", true, false, false, false);
        QTRY_VERIFY(!f->busy());
        f->replace(QString(2 * 1024 * 1024 - 4, 'x'), true, 0, 1);
        QTRY_VERIFY(!f->busy());
        QVERIFY(!f->error().isEmpty());
        QVERIFY(!e.doc.isUndoAvailable());
        QCOMPARE(e.doc.toPlainText(), "X\n");
        QVERIFY(!e.tabs.current()->modified());
    }

    void staleResults()
    {
        Editor e("a a b");
        auto *f = e.find;
        QVERIFY(f->open(&e.doc, 0, 0, Qt::yellow));
        f->query("b", false, false, false, false);
        f->query("a", false, false, false, false);
        QTRY_VERIFY(!f->busy());
        QCOMPARE(f->count(), 2);
        f->replace("gone", true, 0, 1);
        QVERIFY(f->replacing());
        QTextCursor(&e.doc).insertText("b ");
        QTRY_VERIFY(!f->busy());
        QCOMPARE(e.doc.toPlainText(), "b a a b");
        f->replace("gone", true, 0, 0);
        e.tabs.newTab();
        QVERIFY(!f->busy());
        QTest::qWait(100);
        QCOMPARE(f->count(), 0);
        QCOMPARE(e.doc.toPlainText(), "b a a b");
        QVERIFY(e.tabs.current()->text().isEmpty());
    }
};

QTEST_MAIN(NotepaddFindTest)
#include "notepadd_find_test.moc"
