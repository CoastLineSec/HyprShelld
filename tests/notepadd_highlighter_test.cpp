#include "notepadd/code_highlighter.h"

#include <QTextDocument>
#include <QTextLayout>
#include <QtTest>

using namespace HyprShelld;

namespace {
QTextCharFormat formatAt(const QTextDocument &doc, int position)
{
    const auto block = doc.findBlock(position);
    const int offset = position - block.position();
    for (const auto &range : block.layout()->formats())
        if (range.start <= offset && offset < range.start + range.length)
            return range.format;
    return {};
}
}

class NotepaddHighlighterTest final : public QObject {
    Q_OBJECT

private slots:
    void definitionsAndOverrides()
    {
        auto names = CodeHighlighter::languages();
        for (const auto *language : {"C++", "Python", "QML", "Rust", "JavaScript"})
            QVERIFY2(names.contains(language), language);
        QVERIFY(!names.contains("None"));
        QVERIFY(!names.contains("Plain Text"));
        QVERIFY(!names.contains("Automatic"));
        QCOMPARE(names.removeDuplicates(), 0);
        names.sort(Qt::CaseInsensitive);
        QCOMPARE(names, CodeHighlighter::languages());

        QTextDocument doc;
        CodeHighlighter syntax(&doc);
        QCOMPARE(doc.findChild<CodeHighlighter *>(Qt::FindDirectChildrenOnly), &syntax);
        const QUrl file = QUrl::fromLocalFile("/tmp/not opened.py");
        QCOMPARE(syntax.configure(file, {}, true), "Python");
        QCOMPARE(syntax.configure(file, "Plain Text", true), "Plain Text");
        QCOMPARE(syntax.configure(file, "C++", false), "C++");
        QCOMPARE(syntax.configure({}, "Rust", false), "Rust");
        QCOMPARE(syntax.configure({}, {}, true), "Plain Text");
        QCOMPARE(syntax.configure(QUrl::fromLocalFile("/tmp/Makefile"), {}, false), "Makefile");
        QCOMPARE(syntax.configure(QUrl::fromLocalFile("/tmp/notes.unknown"), {}, true), "Plain Text");
    }

    void formattingKeepsUndoAndSelection()
    {
        QTextDocument doc;
        const QString original = QStringLiteral("def run():\n    return 'café ☕'\n");
        doc.setPlainText(original);
        QTextCursor cursor(&doc);
        cursor.insertText("# ");
        doc.undo();
        doc.setModified(false);
        cursor.setPosition(7);
        cursor.setPosition(4, QTextCursor::KeepAnchor);
        {
            CodeHighlighter syntax(&doc);
            syntax.configure({}, "Python", true);
            const auto dark = formatAt(doc, 0).foreground();
            QVERIFY(dark.style() != Qt::NoBrush);
            QVERIFY(dark != formatAt(doc, 23).foreground());
            syntax.configure({}, "Python", false);
            QVERIFY(dark != formatAt(doc, 0).foreground());
            syntax.setCursorPosition(7);
            QVERIFY(formatAt(doc, 7).fontUnderline());
        }
        QCOMPARE(doc.toPlainText(), original);
        QCOMPARE(cursor.selectedText(), "run");
        QCOMPARE(cursor.position(), 4);
        QVERIFY(!doc.isModified());
        QVERIFY(doc.firstBlock().layout()->formats().isEmpty());
        QVERIFY(doc.isRedoAvailable());
        doc.redo();
        QCOMPARE(doc.toPlainText(), "# " + original);
        doc.undo();
        QCOMPARE(doc.toPlainText(), original);
    }

    void pairedAcrossLines()
    {
        const QString source = QStringLiteral("{\n  f(\"] }\"); /* } */\n  int x[2];\n}");
        QTextDocument doc;
        doc.setPlainText(source);
        CodeHighlighter syntax(&doc);
        syntax.configure({}, "C++", true);
        for (int pos : {0, 1, int(source.size() - 1), int(source.size())}) {
            syntax.setCursorPosition(pos);
            QVERIFY(formatAt(doc, 0).fontUnderline());
            QVERIFY(formatAt(doc, source.size() - 1).fontUnderline());
        }
        const int left = source.indexOf(u'(');
        const int right = source.indexOf(u')');
        syntax.setCursorPosition(left);
        QVERIFY(formatAt(doc, left).fontUnderline());
        QVERIFY(formatAt(doc, right).fontUnderline());
        QVERIFY(!formatAt(doc, 0).fontUnderline());
        syntax.setCursorPosition(source.indexOf(u'}'));
        QVERIFY(!formatAt(doc, left).fontUnderline());
        QVERIFY(!formatAt(doc, 0).fontUnderline());
        syntax.setCursorPosition(source.indexOf("} */"));
        QVERIFY(!formatAt(doc, 0).fontUnderline());
        syntax.setCursorPosition(-1);
        QCOMPARE(doc.toPlainText(), source);
    }

    void editsAndLanguageChangesClearOldMatches()
    {
        QTextDocument doc;
        doc.setPlainText("foo(\n  value\n)");
        CodeHighlighter syntax(&doc);
        syntax.configure({}, "Plain Text", false);
        syntax.setCursorPosition(3);
        QVERIFY(formatAt(doc, 3).fontUnderline());
        QTextCursor cursor(&doc);
        cursor.setPosition(3);
        cursor.deleteChar();
        syntax.setCursorPosition(3);
        QVERIFY(!formatAt(doc, doc.characterCount() - 2).fontUnderline());
        doc.undo();
        syntax.setCursorPosition(3);
        QVERIFY(formatAt(doc, doc.characterCount() - 2).fontUnderline());

        doc.setPlainText("# ()");
        syntax.setCursorPosition(2);
        QVERIFY(formatAt(doc, 2).fontUnderline());
        syntax.configure({}, "Python", false);
        syntax.setCursorPosition(2);
        QVERIFY(!formatAt(doc, 2).fontUnderline());
        syntax.configure({}, "Plain Text", false);
        QVERIFY(doc.firstBlock().layout()->formats().isEmpty());
    }

    void malformedAndLongInput()
    {
        QTextDocument doc;
        doc.setPlainText(QStringLiteral("([)]\n") + QString(2 * 1024 * 1024 - 9, u'(') + "\n[]\n");
        CodeHighlighter syntax(&doc);
        syntax.configure({}, "Python", false);
        syntax.setCursorPosition(0);
        QVERIFY(!formatAt(doc, 0).fontUnderline());
        const auto large = doc.firstBlock().next();
        syntax.setCursorPosition(large.position());
        QVERIFY(large.layout()->formats().isEmpty());
        const auto last = large.next();
        syntax.setCursorPosition(last.position());
        QVERIFY(formatAt(doc, last.position()).fontUnderline());
        syntax.setCursorPosition(doc.characterCount() - 1);
        QVERIFY(!formatAt(doc, last.position()).fontUnderline());
        QCOMPARE(doc.characterCount() - 1, 2 * 1024 * 1024);
    }
};

QTEST_MAIN(NotepaddHighlighterTest)
#include "notepadd_highlighter_test.moc"
