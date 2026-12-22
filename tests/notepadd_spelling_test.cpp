#include "notepadd/editor_tabs.h"

#include <QTemporaryDir>
#include <QTest>
#include <QTextDocument>

using namespace HyprShelld;

class NotepaddSpellingTest final : public QObject {
    Q_OBJECT
    QTemporaryDir home;

    struct Editor {
        EditorTabs tabs;
        EditorSpelling *spelling = tabs.spelling();
        QTextDocument doc;

        explicit Editor(const QString &value)
        {
            tabs.startRecovery();
            auto *note = tabs.current();
            doc.setPlainText(value);
            note->setText(value);
            connect(&doc, &QTextDocument::contentsChanged, note, [this, note] {
                note->setText(doc.toRawText().replace(QChar::ParagraphSeparator, u'\n'));
            });
            spelling->attach(&doc, false, Qt::red);
        }
    };

private slots:
    void initTestCase()
    {
        QVERIFY(home.isValid());
        for (auto *key : {"HOME", "XDG_DATA_HOME", "XDG_CACHE_HOME", "XDG_CONFIG_HOME"})
            QVERIFY(qputenv(key, home.path().toUtf8()));
        QVERIFY(qputenv("ENCHANT_CONFIG_DIR", home.filePath("enchant").toUtf8()));
        QVERIFY(QDir().mkpath(home.filePath("enchant/hunspell")));
        for (auto *tag : {"zz_ZZ", "xx_XX"}) {
            const auto base = home.filePath(QStringLiteral("enchant/hunspell/") + tag);
            QFile aff(base + ".aff"), dic(base + ".dic");
            QVERIFY(aff.open(QIODevice::WriteOnly) && dic.open(QIODevice::WriteOnly));
            QVERIFY(aff.write("SET UTF-8\nTRY abcdefghijklmnopqrstuvwxyz\n") > 0);
            QVERIFY(dic.write(QString(tag) == "zz_ZZ" ? "2\nhello\nworld\n" : "1\nhelllo\n") > 0);
        }
    }

    void init()
    {
        const auto state = home.filePath(QTest::currentTestFunction());
        QVERIFY(qputenv("XDG_STATE_HOME", state.toUtf8()));
    }

    void correctionAndUndo()
    {
        Editor e("🌺 helllo world\nhello@example.test https://example.test/helllo");
        auto *s = e.spelling;
        QTRY_VERIFY(s->ready());
        QVERIFY(s->enabled() && !s->codeMode());
        QVERIFY(!s->configure(true, false, "../invalid"));
        QVERIFY(s->configure(true, false, "zz_ZZ"));
        QTRY_COMPARE(s->count(), 1);
        QVERIFY(!s->inspect(10));
        QVERIFY(s->inspect(4));
        QCOMPARE(s->word(), "helllo");
        QTRY_VERIFY(s->suggestions().contains("hello"));
        s->correct("arbitrary");
        QVERIFY(!e.doc.isUndoAvailable());
        s->correct("hello");
        QVERIFY(e.doc.toPlainText().startsWith("🌺 hello world"));
        QTRY_VERIFY(!s->checking());
        QCOMPARE(s->count(), 0);
        e.doc.undo();
        QTRY_COMPARE(s->count(), 1);
        QVERIFY(e.doc.toPlainText().startsWith("🌺 helllo world"));
        QVERIFY(!e.doc.isUndoAvailable());
    }

    void modesAndLanguage()
    {
        Editor e("helllo helllo world");
        auto *s = e.spelling;
        QTRY_VERIFY(s->ready());
        QVERIFY(s->configure(true, false, "zz_ZZ"));
        QTRY_COMPARE(s->count(), 2);
        s->attach(&e.doc, true, Qt::red);
        QCOMPARE(s->count(), 0);
        QVERIFY(!s->checking());
        QVERIFY(s->configure(true, true, "zz_ZZ"));
        QTRY_COMPARE(s->count(), 2);
        QVERIFY(s->inspect(3));
        s->ignore();
        QCOMPARE(s->ignored(), 1);
        QTRY_VERIFY(!s->checking());
        QCOMPARE(s->count(), 0);
        s->resetIgnored();
        QTRY_COMPARE(s->count(), 2);
        QVERIFY(s->configure(true, true, "xx_XX"));
        QTRY_COMPARE(s->count(), 1);
        QVERIFY(!s->inspect(1));
        QVERIFY(s->inspect(15));
        QVERIFY(s->configure(false, true, "xx_XX"));
        QTRY_VERIFY(s->ready());
        QVERIFY(!s->checking());
        QCOMPARE(s->count(), 0);
        QVERIFY(!e.doc.isUndoAvailable());
    }

    void readOnlyNote()
    {
        Editor e("helllo world");
        NoteLibrary::Note note;
        note.text = e.doc.toPlainText();
        note.readOnly = true;
        e.tabs.current()->acceptNote(note);
        auto *s = e.spelling;
        QTRY_VERIFY(s->ready());
        QVERIFY(s->configure(true, false, "zz_ZZ"));
        QTRY_COMPARE(s->count(), 1);
        QVERIFY(s->inspect(0));
        QTRY_VERIFY(s->suggestions().contains("hello"));
        s->correct("hello");
        QCOMPARE(e.doc.toPlainText(), note.text);
        QVERIFY(!e.doc.isUndoAvailable());
        QVERIFY(!e.tabs.current()->modified());
    }

    void staleResults()
    {
        Editor e("helllo world");
        auto *s = e.spelling;
        QTRY_VERIFY(s->ready());
        QVERIFY(s->configure(true, false, "zz_ZZ"));
        QTRY_COMPARE(s->count(), 1);
        QVERIFY(s->inspect(0));
        QTextCursor(&e.doc).insertText("new ");
        s->correct("hello");
        s->add();
        QCOMPARE(e.doc.toPlainText(), "new helllo world");
        QTRY_COMPARE(s->count(), 2);
        QVERIFY(s->inspect(5));
        e.tabs.newTab();
        QTRY_VERIFY(!s->suggesting());
        QVERIFY(s->word().isEmpty());
        QVERIFY(s->suggestions().isEmpty());
        s->correct("hello");
        QCOMPARE(e.doc.toPlainText(), "new helllo world");
        QVERIFY(e.tabs.current()->text().isEmpty());
    }

    void personalWord()
    {
        {
            Editor e("localwordd");
            auto *s = e.spelling;
            QTRY_VERIFY(s->ready());
            QVERIFY(s->configure(true, false, "zz_ZZ"));
            QTRY_COMPARE(s->count(), 1);
            QVERIFY(s->inspect(3));
            s->add();
            QTRY_COMPARE(s->count(), 0);
            QTRY_VERIFY(!s->checking());
            QVERIFY(s->error().isEmpty());
            QVERIFY(!e.doc.isUndoAvailable());
            QVERIFY(e.tabs.discardRecovery());
        }
        Editor e("localwordd incorrectwordd");
        auto *s = e.spelling;
        QTRY_COMPARE(s->dictionary(), "zz_ZZ");
        QTRY_COMPARE(s->count(), 1);
        QVERIFY(!s->inspect(3));
        QVERIFY(s->inspect(12));
        QVERIFY(s->configure(true, false, "xx_XX"));
        QTRY_COMPARE(s->count(), 2);
    }
};

QTEST_GUILESS_MAIN(NotepaddSpellingTest)
#include "notepadd_spelling_test.moc"
