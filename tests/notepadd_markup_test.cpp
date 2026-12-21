#include "notepadd/note_markup.h"

#include <QTest>

using namespace HyprShelld::NoteMarkup;

class NotepaddMarkupTest final : public QObject {
    Q_OBJECT

private slots:
    void plainText()
    {
        const QString text = "Café & \"words\" 📷\n  <img src='cid:asset'>\n\t<b>literal</b>";
        const auto parts = parse(text, false);
        QCOMPARE(parts.size(), 1);
        QVERIFY(!parts.first().image);
        QVERIFY(parts.first().cid.isEmpty());
        QCOMPARE(parts.first().html, "<pre>" + text.toHtmlEscaped() + "</pre>");
    }

    void richText()
    {
        const auto parts = parse(
            "<html><head><meta charset='iso-8859-1'></head><body>"
            "<h2 align='center'>Café 📷</h2><ol start='9'><li><strong>One</strong></li>"
            "<li><em>Two</em><br><u>under</u> <del>old</del></li></ol>"
            "<blockquote><code>&lt;em&gt;example &amp; text&lt;/em&gt;</code></blockquote>"
            "<div style='white-space: pre-wrap'>First\n   second</div></body></html>", true);
        QCOMPARE(parts.size(), 1);
        QCOMPARE(parts.first().html,
            "<h2>Café 📷</h2><ol><li><b>One</b></li><li><i>Two</i><br><u>under</u> <s>old</s></li></ol>"
            "<blockquote><code>&lt;em&gt;example &amp; text&lt;/em&gt;</code></blockquote>"
            "<div><pre>First\n   second</pre></div>");
    }

    void appleFormatting()
    {
        const auto parts = parse(
            "<div><span class='Apple-style-span' style='FONT-WEIGHT: 700; font-style: italic;"
            "text-decoration-line: underline\tline-through; color: red; background: url(https://example.test/)'>"
            "Styled</span> <span style='font-weight:bold !important'>words</span></div>", true);
        QCOMPARE(parts.size(), 1);
        QCOMPARE(parts.first().html, "<div><b><i><u><s>Styled</s></u></i></b> <b>words</b></div>");
    }

    void adjacentImagesSplitAndResumeFormatting()
    {
        const auto parts = parse(
            "<div><b>First <i>before<img src='CiD:Image%2B1%40example.test' width='300'>"
            "<object type='application/x-apple-msg-attachment' data='cid:%3CPic-2%3E'>"
            "<img src='cid:fallback'></object>after</i></b> last</div>", true);
        QCOMPARE(parts.size(), 4);
        QCOMPARE(parts[0].html, "<div><b>First <i>before</i></b></div>");
        QVERIFY(parts[1].image && parts[1].html.isEmpty());
        QCOMPARE(parts[1].cid, "Image+1@example.test");
        QVERIFY(parts[2].image && parts[2].html.isEmpty());
        QCOMPARE(parts[2].cid, "Pic-2");
        QCOMPARE(parts[3].html, "<div><b><i>after</i></b> last</div>");
    }

    void imageOnlyNotes()
    {
        QCOMPARE(parse("", true).size(), 1);
        const auto blank = parse("<html><body><div></div></body></html>", true);
        QCOMPARE(blank.size(), 1);
        QVERIFY(!blank.first().image && blank.first().html.isEmpty() && blank.first().cid.isEmpty());

        const auto parts = parse(
            "<div><object data='cid:Untyped'>ignored</object></div>\n"
            "<object type='IMAGE/PNG' data='cid:Photo%40example.test'></object>"
            "<object type='image/jpeg' data='https://example.test/remote'></object>", true);
        QCOMPARE(parts.size(), 3);
        for (const auto &part : parts)
            QVERIFY(part.image && part.html.isEmpty());
        QCOMPARE(parts[0].cid, "Untyped");
        QCOMPARE(parts[1].cid, "Photo@example.test");
        QVERIFY(parts[2].cid.isEmpty());
    }

    void inertLinksAndHiddenContent()
    {
        const auto parts = parse(
            "<!DOCTYPE html SYSTEM 'file:///does-not-exist'><html><head>"
            "<title>Hidden</title><link href='https://example.test/' rel='stylesheet'>"
            "<style>body { background:url(https://example.test/) }</style></head>"
            "<body background='file:///private'><div onclick='doSomething()'>"
            "<a href='https://example.test/' target='_blank'><strong>Visit</strong></a>"
            "<script>ignored</script><iframe src='file:///private'>ignored</iframe>"
            "<svg><image href='file:///private'/></svg>"
            "<div hidden><img src='cid:hidden'>ignored</div>"
            "<span style='display: none !important'>ignore</span>"
            "<span style='visibility:hidden'>ignore</span>"
            "<template>ignored</template><noscript>ignored</noscript>"
            "&lt;img src=&quot;cid:literal&quot;&gt;</div></body></html>", true);
        QCOMPARE(parts.size(), 1);
        QCOMPARE(parts.first().html, "<div><b>Visit</b>&lt;img src=&quot;cid:literal&quot;&gt;</div>");
    }

    void blockedReferences()
    {
        const QStringList urls = {"https://example.test/image", "file:///image", "data:image/png;base64,QQ==",
            "qrc:/image", "//example.test", "", "cid:", "cid:bad%20name", "cid:%00", "cid:%zz", "cid:%f",
            "cid:%0D%0A", "cid:raw utf8", "cid:é", "cid:one%3Atwo", "cid:x%2fy", "cid:x%5cy",
            "cid:%3Cbad", "cid:a%3Eb", "cid:" + QString(256, 'x')};
        for (const auto &url : urls) {
            const auto parts = parse("<img src='" + url + "' alt='ignore'>", true);
            QCOMPARE(parts.size(), 1);
            QVERIFY2(parts.first().image && parts.first().html.isEmpty() && parts.first().cid.isEmpty(),
                     qPrintable(url));
        }
        const auto parts = parse("<object data='cid:ignore' type='text/html'>fallback</object>"
                                 "<img srcset='cid:ignore'><img src='cid:exact%2540case'>", true);
        QCOMPARE(parts.size(), 3);
        QVERIFY(parts[0].image && parts[0].cid.isEmpty());
        QVERIFY(parts[1].image && parts[1].cid.isEmpty());
        QCOMPARE(parts[2].cid, "exact%40case");
    }

    void limitsRejectEntirePreview()
    {
        const auto images = QString("<img src='cid:x'>").repeated(64);
        QCOMPARE(parse(images, true).size(), 64);
        QVERIFY(parse(images + "tail", true).isEmpty());
        QVERIFY(parse("prefix" + images, true).isEmpty());
        QVERIFY(parse(QString("<b>").repeated(70) + "deep" + QString("</b>").repeated(70), true).isEmpty());
        QVERIFY(parse(QString("<br>").repeated(33000), true).isEmpty());
        QVERIFY(parse("<span style='" + QString(4097, 'x') + "'>large</span>", true).isEmpty());
        QVERIFY(parse(QString(2 * 1024 * 1024 + 1, 'a'), false).isEmpty());
        QVERIFY(parse(QString(1024 * 1024 + 1, QChar(0xe9)), true).isEmpty());
        QVERIFY(parse(QString(1024 * 1024, '&'), false).isEmpty());
        QVERIFY(parse(QString(1, QChar(0xd800)), false).isEmpty());
        QVERIFY(parse(QString::fromUtf8("ok\0lost", 7), true).isEmpty());
    }
};

QTEST_GUILESS_MAIN(NotepaddMarkupTest)

#include "notepadd_markup_test.moc"
