#include "notepadd/markdown.h"

#include <QTest>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextTable>

using namespace HyprShelld::Markdown;

class Document final : public QTextDocument {
public:
    int requests = 0;

private:
    QVariant loadResource(int, const QUrl &) override
    {
        ++requests;
        return {};
    }
};

class NotepaddMarkdownTest final : public QObject {
    Q_OBJECT

private slots:
    void structure()
    {
        QString error = "old";
        const auto html = render("# Field guide\n\n> North **ridge**\n\n- [ ] Water\n- [x] Café ☕\n\n"
                                 "| Stop | Distance |\n| --- | ---: |\n| *Lake* | 2 km |\n\n"
                                 "~~Crossing~~ and `weather`  \ncheck &amp; go", false, error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        Document doc;
        doc.setHtml(html);
        doc.setTextWidth(360);
        QCOMPARE(doc.begin().blockFormat().headingLevel(), 1);
        const auto plain = doc.toPlainText();
        for (const auto *text : {"North ridge", "☐ Water", "☑ Café ☕", "Crossing and weather\ncheck & go"})
            QVERIFY2(plain.contains(text), qPrintable(plain));
        auto *table = doc.find("Lake").currentTable();
        QVERIFY(table);
        QCOMPARE(table->columns(), 2);
        QCOMPARE(table->rows(), 2);
        QVERIFY(doc.find("Lake").charFormat().fontItalic());
        QVERIFY(doc.find("Crossing").charFormat().fontStrikeOut());
        QCOMPARE(doc.requests, 0);
    }

    void linksAndOfflineContent()
    {
        const auto input = QStringLiteral(
            "<script>ignored</script><img src=\"file:///tmp/secret\">\n\n"
            "![north **slope**](https://example.org/pixel) ![photo](file:///tmp/picture)\n\n"
            "[page](https://example.org/notes?a=1&amp;b=2) [plain](http://example.org/)\n"
            "[secret](file:///etc/passwd) [credentials](https://name:pass@example.org/) "
            "[local](../private.txt) [bad](javascript:test) [data](data:abc)\n\n"
            "&lt;img src=&quot;https://example.org/offline&quot;&gt;");
        QString error;
        const auto html = render(input, true, error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QVERIFY(!html.contains("<img") && !html.contains("<script"));
        QVERIFY(!html.contains("pixel") && !html.contains("passwd") && !html.contains("name:pass"));
        Document doc;
        doc.setHtml(html);
        doc.setTextWidth(360);
        QVERIFY(doc.size().height() > 0);
        const auto plain = doc.toPlainText();
        QVERIFY(plain.contains("<script>ignored</script>"));
        QVERIFY(plain.contains("[north slope]") && plain.contains("[photo]"));
        QCOMPARE(doc.find("page").charFormat().anchorHref(), "https://example.org/notes?a=1&b=2");
        QCOMPARE(doc.find("plain").charFormat().anchorHref(), "http://example.org/");
        QCOMPARE(html.count("href="), 2);
        QCOMPARE(doc.requests, 0);
    }

    void fencedCode()
    {
        const auto code = QStringLiteral("def show(a):\n    if a < 4:\n        print(\"<img>&amp;\")");
        const auto source = "```python\n" + code + "\n```";
        QString error;
        const auto day = render(source, false, error);
        const auto night = render(source, true, error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QVERIFY(day != night);
        for (const auto &html : {day, night}) {
            QVERIFY(html.contains("<span style=\"color:"));
            Document doc;
            doc.setHtml(html);
            QCOMPARE(doc.toPlainText(), code);
            QCOMPARE(doc.requests, 0);
        }
        Document plain;
        plain.setHtml(render("```unknown-code-type\n<tag>&\n```", false, error));
        QCOMPARE(plain.toPlainText(), "<tag>&");
    }

    void limits()
    {
        QString error;
        for (const auto &input : {QString(256 * 1024 + 1, u'a'), QString(150000, u'ü'), QString(50, u'>') + " deep",
                                  QString("x\n\n").repeated(8193), QString("- list\n").repeated(1025),
                                  QString(16385, u'w'), "~~~\n" + QString("code\n").repeated(8193),
                                  "a | b\n---|---\n" + QString("1 | 2\n").repeated(1100)}) {
            QVERIFY(render(input, false, error).isEmpty());
            QVERIFY(!error.isEmpty());
            QCOMPARE(render("again", false, error), "<p>again</p>");
            QVERIFY(error.isEmpty());
        }
        QVERIFY(render({}, false, error).isEmpty());
        QVERIFY(error.isEmpty());
    }
};

QTEST_MAIN(NotepaddMarkdownTest)
#include "notepadd_markdown_test.moc"
