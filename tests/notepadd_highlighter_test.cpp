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

    void transientMatches()
    {
        QTextDocument doc;
        const QString source = QStringLiteral("🌲 North\nSouth\nWest");
        doc.setPlainText(source);
        QTextCursor cursor(&doc);
        cursor.insertText("!");
        doc.undo();
        doc.setModified(false);
        cursor.setPosition(3);
        cursor.setPosition(8, QTextCursor::KeepAnchor);
        const QColor tint(218, 179, 43, 110);
        CodeHighlighter::showMatches(&doc, {{0, 0}, {3, 11}, {13, 13}, {15, 19}}, tint);
        for (int i = 0; i < source.size(); ++i) {
            if (source[i] == u'\n')
                continue;
            const auto background = formatAt(doc, i).background();
            if ((i >= 3 && i < 11) || i >= 15)
                QCOMPARE(background.color(), tint);
            else
                QCOMPARE(background.style(), Qt::NoBrush);
        }
        CodeHighlighter::showMatches(&doc, {{0, 2}}, Qt::yellow);
        QCOMPARE(formatAt(doc, 0).background().color(), QColor(Qt::yellow));
        QCOMPARE(formatAt(doc, 4).background().style(), Qt::NoBrush);
        CodeHighlighter::showMatches(&doc, {}, {});
        QVERIFY(!doc.findChild<CodeHighlighter *>());
        QCOMPARE(cursor.selectedText(), "North");
        QCOMPARE(doc.toPlainText(), source);
        QVERIFY(!doc.isModified());
        QVERIFY(!doc.isUndoAvailable());
        QVERIFY(doc.isRedoAvailable());
        for (auto block = doc.begin(); block.isValid(); block = block.next())
            QVERIFY(block.layout()->formats().isEmpty());
        doc.redo();
        QCOMPARE(doc.toPlainText(), "!" + source);
    }

    void matchesSurviveCodeMode()
    {
        QTextDocument doc;
        const QString source = QStringLiteral("def test():\n    return '()'\n");
        doc.setPlainText(source);
        const int quote = source.indexOf(u'\'');
        const QList<QPoint> hits{{0, 8}, {quote, quote + 4}};
        const QColor tint(38, 133, 255, 88);
        CodeHighlighter::showMatches(&doc, hits, tint);
        auto *syntax = doc.findChild<CodeHighlighter *>();
        QVERIFY(syntax);
        QCOMPARE(formatAt(doc, 0).background().color(), tint);
        QCOMPARE(syntax->configure({}, "Python", true), "Python");
        const auto token = formatAt(doc, 0).foreground();
        QVERIFY(token.style() != Qt::NoBrush);
        QCOMPARE(formatAt(doc, 0).background().color(), tint);
        QCOMPARE(formatAt(doc, quote).background().color(), tint);
        syntax->setCursorPosition(quote + 1);
        QVERIFY(!formatAt(doc, quote + 1).fontUnderline());
        syntax->setCursorPosition(8);
        QVERIFY(formatAt(doc, 8).fontUnderline());
        QCOMPARE(formatAt(doc, 0).background().color(), tint);
        CodeHighlighter::showMatches(&doc, {}, {});
        QCOMPARE(formatAt(doc, 0).foreground(), token);
        QVERIFY(formatAt(doc, 0).background().color() != tint);
        QVERIFY(formatAt(doc, 8).fontUnderline());
        CodeHighlighter::showMatches(&doc, hits, tint);
        CodeHighlighter::disableSyntax(&doc);
        QCOMPARE(formatAt(doc, 0).foreground().style(), Qt::NoBrush);
        QCOMPARE(formatAt(doc, 0).background().color(), tint);
        QVERIFY(!formatAt(doc, 8).fontUnderline());
        CodeHighlighter::showMatches(&doc, {}, {});
        QVERIFY(!doc.findChild<CodeHighlighter *>());
        QVERIFY(!doc.isUndoAvailable());
    }

    void changedMatchesAndShiftedLines()
    {
        QTextDocument doc;
        const QString source = QStringLiteral("def test():\n    return True\n");
        doc.setPlainText(source);
        CodeHighlighter syntax(&doc);
        QCOMPARE(syntax.configure({}, "Python", true), "Python");
        const auto token = formatAt(doc, 0).foreground();
        const int keyword = source.indexOf("return");
        const QColor tint(38, 133, 255, 88);
        CodeHighlighter::showMatches(&doc, {{0, 3}, {4, 8}}, tint);
        QCOMPARE(formatAt(doc, 0).background().color(), tint);
        QCOMPARE(formatAt(doc, 4).background().color(), tint);
        CodeHighlighter::showMatches(&doc, {{keyword, keyword + 6}}, tint);
        QVERIFY(formatAt(doc, 0).background().color() != tint);
        QVERIFY(formatAt(doc, 4).background().color() != tint);
        QCOMPARE(formatAt(doc, keyword).background().color(), tint);
        QTextCursor cursor(&doc);
        const QString prefix = QStringLiteral("# comment preceding the match\n");
        cursor.insertText(prefix);
        CodeHighlighter::showMatches(&doc, {}, {});
        QCOMPARE(formatAt(doc, prefix.size()).foreground(), token);
        QVERIFY(formatAt(doc, prefix.size() + keyword).background().color() != tint);
        doc.undo();
        QCOMPARE(doc.toPlainText(), source);
        QVERIFY(!doc.isUndoAvailable());
    }

    void boundedMatchHighlighting()
    {
        constexpr int count = CodeHighlighter::maxHighlights;
        QTextDocument doc;
        doc.setPlainText(QString((count + 1) * 2, u'x'));
        QList<QPoint> matches;
        for (int i = 0; i <= count; ++i)
            matches.append({2 * i, 2 * i + 1});
        CodeHighlighter::showMatches(&doc, matches, Qt::cyan);
        QCOMPARE(doc.firstBlock().layout()->formats().size(), count);
        QCOMPARE(formatAt(doc, count * 2).background().style(), Qt::NoBrush);
        CodeHighlighter::showMatches(&doc, {}, {});
        QVERIFY(doc.firstBlock().layout()->formats().isEmpty());
    }

    void spellingAndFindAreIndependent()
    {
        QTextDocument doc;
        const QString source = QStringLiteral("🌲 trale\nsecond trale");
        doc.setPlainText(source);
        QTextCursor cursor(&doc);
        cursor.insertText("!");
        doc.undo();
        doc.setModified(false);
        cursor.setPosition(8);
        cursor.setPosition(3, QTextCursor::KeepAnchor);
        const int last = source.lastIndexOf("trale");
        const QList<QPoint> mistakes{{3, 8}, {last, last + 5}};
        const QColor tint(38, 133, 255, 88);
        CodeHighlighter::showSpelling(&doc, mistakes, Qt::red);
        CodeHighlighter::showMatches(&doc, {{4, 6}, {last - 2, last + 3}}, tint);
        QCOMPARE(doc.findChildren<CodeHighlighter *>().size(), 1);
        for (int i = 0; i < source.size(); ++i) {
            const auto format = formatAt(doc, i);
            const bool underlined = (i >= 3 && i < 8) || i >= last;
            QCOMPARE(format.fontUnderline(), underlined);
            if (underlined)
                QCOMPARE(format.underlineColor(), QColor(Qt::red));
            if ((i >= 4 && i < 6) || (i >= last - 2 && i < last + 3))
                QCOMPARE(format.background().color(), tint);
            else
                QCOMPARE(format.background().style(), Qt::NoBrush);
        }
        CodeHighlighter::showSpelling(&doc, mistakes, Qt::magenta);
        QCOMPARE(formatAt(doc, 4).underlineColor(), QColor(Qt::magenta));
        QCOMPARE(formatAt(doc, 4).background().color(), tint);
        QSignalSpy changes(&doc, &QTextDocument::contentsChanged);
        CodeHighlighter::showSpelling(&doc, mistakes, Qt::magenta);
        QCOMPARE(changes.size(), 0);
        CodeHighlighter::showMatches(&doc, {}, {});
        QCOMPARE(formatAt(doc, 4).background().style(), Qt::NoBrush);
        QVERIFY(formatAt(doc, 4).fontUnderline());
        CodeHighlighter::showMatches(&doc, {{4, 6}}, tint);
        CodeHighlighter::showSpelling(&doc, {}, {});
        QVERIFY(!formatAt(doc, 4).fontUnderline());
        QCOMPARE(formatAt(doc, 4).background().color(), tint);
        CodeHighlighter::showMatches(&doc, {}, {});
        QVERIFY(!doc.findChild<CodeHighlighter *>());
        QCOMPARE(cursor.position(), 3);
        QCOMPARE(cursor.selectedText(), "trale");
        QCOMPARE(doc.toPlainText(), source);
        QVERIFY(!doc.isModified());
        QVERIFY(!doc.isUndoAvailable());
        QVERIFY(doc.isRedoAvailable());
        doc.redo();
        QCOMPARE(doc.toPlainText(), "!" + source);
    }

    void spellingAcrossEditsAndCodeMode()
    {
        QTextDocument doc;
        const QString source = QStringLiteral("def f():\n    return 'trale ()'\n");
        doc.setPlainText(source);
        const int start = source.indexOf("trale");
        const int bracket = source.indexOf(u'(');
        auto *syntax = new CodeHighlighter(&doc);
        QCOMPARE(syntax->configure({}, "Python", true), "Python");
        const auto token = formatAt(doc, start);
        syntax->setCursorPosition(bracket);
        CodeHighlighter::showSpelling(&doc, {{start, start + 5}}, Qt::red);
        QCOMPARE(formatAt(doc, start).foreground(), token.foreground());
        QVERIFY(formatAt(doc, start).hasProperty(QTextFormat::UserProperty));
        QVERIFY(formatAt(doc, start).fontUnderline());
        QVERIFY(formatAt(doc, bracket).fontUnderline());
        syntax->setCursorPosition(source.lastIndexOf(u'('));
        QVERIFY(!formatAt(doc, source.lastIndexOf(u'(')).fontUnderline());
        CodeHighlighter::disableSyntax(&doc);
        QVERIFY(formatAt(doc, start).fontUnderline());
        QCOMPARE(formatAt(doc, start).foreground().style(), Qt::NoBrush);
        QTextCursor cursor(&doc);
        cursor.insertText("header\n");
        CodeHighlighter::showMatches(&doc, {{0, 6}}, Qt::cyan);
        CodeHighlighter::showSpelling(&doc, {{start + 7, start + 12}}, Qt::red);
        QVERIFY(!formatAt(doc, start).fontUnderline());
        QVERIFY(formatAt(doc, start + 7).fontUnderline());
        doc.undo();
        CodeHighlighter::showSpelling(&doc, {{start, start + 5}}, Qt::red);
        CodeHighlighter::showMatches(&doc, {}, {});
        QVERIFY(formatAt(doc, start).fontUnderline());
        QVERIFY(!formatAt(doc, start + 7).fontUnderline());
        CodeHighlighter::showSpelling(&doc, {}, {});
        QVERIFY(!doc.findChild<CodeHighlighter *>());
        QCOMPARE(doc.toPlainText(), source);
        QVERIFY(!doc.isUndoAvailable());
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
