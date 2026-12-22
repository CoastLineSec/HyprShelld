#include "notepadd/code_highlighter.h"
#include "notepadd/editor_spacing.h"

#include <QAbstractTextDocumentLayout>
#include <QTextBlock>
#include <QTextDocument>
#include <QtTest>

using namespace HyprShelld;

class NotepaddSpacingTest final : public QObject {
    Q_OBJECT

    static void verifyGeometry(QTextDocument &doc, qreal scale)
    {
        auto *view = doc.documentLayout();
        qreal y = 0;
        for (auto block = doc.begin(); block.isValid(); block = block.next()) {
            auto *layout = block.layout();
            QVERIFY(layout->lineCount() > 0);
            QVERIFY(qAbs(layout->position().y() - y) < 0.1);
            for (int i = 0; i < layout->lineCount(); ++i) {
                const auto line = layout->lineAt(i);
                QVERIFY(qAbs(layout->position().y() + line.y() - y) < 0.1);
                const auto x = line.cursorToX(line.textStart());
                QCOMPARE(view->hitTest({x, y + line.height() / 2}, Qt::FuzzyHit),
                         block.position() + line.textStart());
                y += scale * line.height();
            }
        }
        QVERIFY(qAbs(doc.size().height() - y) < 0.1);
    }

private slots:
    void wrappedLinesAndTyping()
    {
        QTextDocument doc;
        doc.setDocumentMargin(0);
        doc.setTextWidth(120);
        doc.setPlainText("Café on the ridge, all the way to the river and back.\n\nLast paragraph.\n");
        auto *native = doc.documentLayout()->metaObject();
        EditorSpacing::apply(&doc, 150);
        QVERIFY(doc.begin().layout()->lineCount() > 1);
        verifyGeometry(doc, 1.5);
        QTextCursor cursor(&doc);
        cursor.insertText("Early morning.\n");
        verifyGeometry(doc, 1.5);
        cursor.setPosition(5);
        cursor.setPosition(26, QTextCursor::KeepAnchor);
        cursor.removeSelectedText();
        verifyGeometry(doc, 1.5);
        doc.undo();
        verifyGeometry(doc, 1.5);
        doc.setTextWidth(275);
        EditorSpacing::apply(&doc, 175);
        verifyGeometry(doc, 1.75);
        doc.setPlainText("مرحبا بالعالم\nCafé\n");
        verifyGeometry(doc, 1.75);
        EditorSpacing::apply(&doc, 100);
        QCOMPARE(doc.documentLayout()->metaObject(), native);
    }

    void rightToLeftSpacing()
    {
        QTextDocument doc;
        doc.setDocumentMargin(0);
        auto option = doc.defaultTextOption();
        option.setTextDirection(Qt::RightToLeft);
        option.setAlignment(Qt::AlignTop);
        doc.setDefaultTextOption(option);
        doc.setTextWidth(360);
        doc.setPlainText("مرحبا بالعالم\nأهلا");
        EditorSpacing::apply(&doc, 125);
        verifyGeometry(doc, 1.25);
        auto right = [&] { return doc.lastBlock().layout()->lineAt(0).cursorToX(0); };
        QCOMPARE(right(), 360);
        option.setWrapMode(QTextOption::NoWrap);
        doc.setDefaultTextOption(option);
        QVERIFY(doc.size().width() < 360);
        QCOMPARE(right(), doc.size().width());
        QTextCursor(&doc).insertText("أهلا ");
        verifyGeometry(doc, 1.25);
        QCOMPARE(right(), doc.size().width());
    }

    void noWrapAndZoom()
    {
        QTextDocument doc;
        doc.setDocumentMargin(0);
        auto option = doc.defaultTextOption();
        option.setWrapMode(QTextOption::NoWrap);
        doc.setDefaultTextOption(option);
        doc.setTextWidth(90);
        doc.setPlainText("Short\nSecond\n");
        EditorSpacing::apply(&doc, 200);
        verifyGeometry(doc, 2);
        const auto initialWidth = doc.size().width();
        QTextCursor cursor(&doc);
        cursor.insertText(QString(256, 'w'));
        QCOMPARE(doc.begin().layout()->lineCount(), 1);
        verifyGeometry(doc, 2);
        QVERIFY(doc.size().width() > 90);
        QCOMPARE(doc.textWidth(), doc.size().width());
        doc.undo();
        QCOMPARE(doc.size().width(), initialWidth);
        auto font = doc.defaultFont();
        font.setPixelSize(36);
        doc.setDefaultFont(font);
        verifyGeometry(doc, 2);
        QVERIFY(doc.size().width() > initialWidth);
        doc.clear();
        verifyGeometry(doc, 2);
    }

    void preservesUndoRedoAndFormatting()
    {
        QTextDocument doc;
        doc.setPlainText("def edit():\n    return 'river'\n");
        QTextCursor cursor(&doc);
        cursor.insertText("# ");
        doc.undo();
        cursor.setPosition(8);
        cursor.setPosition(4, QTextCursor::KeepAnchor);
        doc.setModified(false);
        CodeHighlighter syntax(&doc);
        syntax.configure({}, "Python", true);
        CodeHighlighter::showSpelling(&doc, {{4, 8}}, Qt::red);
        CodeHighlighter::showMatches(&doc, {{5, 6}}, Qt::yellow);
        const auto formats = doc.begin().layout()->formats();
        QVERIFY(!formats.isEmpty());
        for (int percent : {150, 200, 145, 100, 99, 201}) {
            EditorSpacing::apply(&doc, percent);
            QVERIFY(!doc.isModified());
            QVERIFY(!doc.isUndoAvailable());
            QVERIFY(doc.isRedoAvailable());
            QCOMPARE(cursor.selectedText(), "edit");
            QCOMPARE(doc.begin().layout()->formats(), formats);
        }
        doc.redo();
        QCOMPARE(doc.toPlainText(), "# def edit():\n    return 'river'\n");
        EditorSpacing::apply(&doc, 125);
        doc.undo();
        QCOMPARE(doc.toPlainText(), "def edit():\n    return 'river'\n");
    }
};

QTEST_MAIN(NotepaddSpacingTest)
#include "notepadd_spacing_test.moc"
