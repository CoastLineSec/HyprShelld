#include "notepadd/code_indent.h"

#include <QTest>
#include <QTextDocument>

using namespace HyprShelld::CodeIndent;

class NotepaddIndentTest final : public QObject {
    Q_OBJECT

private slots:
    void newline_data()
    {
        QTest::addColumn<QString>("before");
        QTest::addColumn<QString>("after");
        QTest::addColumn<bool>("spaces");
        QTest::addColumn<bool>("python");
        QTest::newRow("blank") << QString("|") << QString("\n|") << true << false;
        QTest::newRow("keep indentation") << QString("\t  code|") << QString("\t  code\n\t  |") << false << false;
        QTest::newRow("split line") << QString("  a|b") << QString("  a\n  |b") << true << false;
        QTest::newRow("Python colon") << QString("if a:  |") << QString("if a:  \n  |") << true << true;
        QTest::newRow("other colon") << QString("label:|") << QString("label:\n|") << true << false;
        QTest::newRow("open") << QString("  data = [|") << QString("  data = [\n    |") << true << false;
        QTest::newRow("parentheses") << QString("call(|)") << QString("call(\n  |\n)") << true << false;
        QTest::newRow("braces") << QString("\t{|}") << QString("\t{\n\t\t|\n\t}") << false << false;
        QTest::newRow("mismatch") << QString("[|}") << QString("[\n  |}") << true << false;
    }

    void newline()
    {
        QFETCH(QString, before);
        QFETCH(QString, after);
        QFETCH(bool, spaces);
        QFETCH(bool, python);
        QTextDocument doc;
        const int at = before.indexOf(u'|');
        const int target = after.indexOf(u'|');
        doc.setPlainText(before.remove(u'|'));
        QTextCursor cursor(&doc);
        cursor.setPosition(at);
        cursor = apply(cursor, Action::Newline, 2, spaces, python);
        QCOMPARE(doc.toPlainText(), after.remove(u'|'));
        QCOMPARE(cursor.position(), target);
        QVERIFY(!cursor.hasSelection());
        doc.undo();
        QCOMPARE(doc.toPlainText(), before);
        QVERIFY(!doc.isUndoAvailable());
    }

    void replaceSelectionWithNewline()
    {
        QTextDocument doc("  {start\nend}");
        QTextCursor cursor(&doc);
        cursor.setPosition(12);
        cursor.setPosition(3, QTextCursor::KeepAnchor);
        cursor = apply(cursor, Action::Newline, 4, true, false);
        QCOMPARE(doc.toPlainText(), "  {\n      \n  }");
        QCOMPARE(cursor.position(), 10);
        doc.undo();
        QCOMPARE(doc.toPlainText(), "  {start\nend}");
    }

    void tabStops()
    {
        QTextDocument doc(QStringLiteral("xx\t🪴z"));
        QTextCursor cursor(&doc);
        cursor.setPosition(5);
        cursor = apply(cursor, Action::Indent, 4, true, false);
        QCOMPARE(doc.toPlainText(), QStringLiteral("xx\t🪴   z"));
        QCOMPARE(cursor.position(), 8);
        cursor = apply(cursor, Action::Indent, 4, false, false);
        QCOMPARE(doc.toPlainText(), QStringLiteral("xx\t🪴   \tz"));
        QCOMPARE(cursor.position(), 9);
    }

    void shiftWholeLines()
    {
        for (const bool reverse : {false, true}) {
            QTextDocument doc;
            doc.setPlainText("one\n  two\nthree");
            QTextCursor cursor(&doc);
            cursor.setPosition(reverse ? 10 : 0);
            cursor.setPosition(reverse ? 0 : 10, QTextCursor::KeepAnchor);
            cursor = apply(cursor, Action::Indent, 2, true, false);
            QCOMPARE(doc.toPlainText(), "  one\n    two\nthree");
            QCOMPARE(cursor.position(), reverse ? 0 : 14);
            QCOMPARE(cursor.anchor(), reverse ? 14 : 0);
            cursor = apply(cursor, Action::Unindent, 2, true, false);
            QCOMPARE(doc.toPlainText(), "one\n  two\nthree");
            QCOMPARE(cursor.position(), reverse ? 0 : 10);
            QCOMPARE(cursor.anchor(), reverse ? 10 : 0);
            doc.undo();
            QCOMPARE(doc.toPlainText(), "  one\n    two\nthree");
            doc.undo();
            QCOMPARE(doc.toPlainText(), "one\n  two\nthree");
            QVERIFY(!doc.isUndoAvailable());
        }
    }

    void shiftPartialSelection()
    {
        QTextDocument doc("one\n\n  two\n");
        QTextCursor cursor(&doc);
        cursor.setPosition(8);
        cursor.setPosition(1, QTextCursor::KeepAnchor);
        cursor = apply(cursor, Action::Indent, 4, false, false);
        QCOMPARE(doc.toPlainText(), "\tone\n\t\n\t  two\n");
        QCOMPARE(cursor.anchor(), 11);
        QCOMPARE(cursor.position(), 2);
        cursor = apply(cursor, Action::Unindent, 4, false, false);
        QCOMPARE(doc.toPlainText(), "one\n\n  two\n");
        QCOMPARE(cursor.anchor(), 8);
        QCOMPARE(cursor.position(), 1);
    }

    void unindentAtCaret()
    {
        QTextDocument doc("   code");
        QTextCursor cursor(&doc);
        cursor.setPosition(2);
        cursor = apply(cursor, Action::Unindent, 4, true, false);
        QCOMPARE(doc.toPlainText(), "code");
        QCOMPARE(cursor.position(), 0);
        cursor = apply(cursor, Action::Unindent, 4, true, false);
        QCOMPARE(doc.toPlainText(), "code");
        doc.undo();
        QCOMPARE(doc.toPlainText(), "   code");
    }
};

QTEST_GUILESS_MAIN(NotepaddIndentTest)

#include "notepadd_indent_test.moc"
