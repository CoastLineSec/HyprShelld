#include "emaild/email_html.h"

#include <QTest>

using namespace HyprShelld::Emaild;
using namespace Qt::StringLiterals;

class EmaildHtmlTest final : public QObject {
  Q_OBJECT

private slots:
  void preservesReadableStructureAndFallback() {
    const auto result = cleanEmailHtml(
        u"<!doctype html><html><head><title>Unused</title></head><body>"
        u"<h2>Trip details</h2><p>Meet <strong>us</strong> "
        u"at&nbsp;noon.<br>Bring a coat.</p>"
        u"<table><thead><tr><th>City</th><th>Time</th></tr></thead>"
        u"<tbody><tr><td>Montréal</td><td>12:00</td></tr></tbody></table>"
        u"<ul><li>One</li><li>Two</li></ul></body></html>");
    QVERIFY(result.fragment.startsWith(u"<h2>Trip details</h2>"));
    QVERIFY(result.fragment.contains(u"<strong>us</strong>"));
    QVERIFY(
        result.fragment.contains(u"<tr><td>Montréal</td><td>12:00</td></tr>"));
    QVERIFY(result.fragment.endsWith(u"<ul><li>One</li><li>Two</li></ul>"));
    QCOMPARE(result.plainText, u"Trip details\nMeet us at noon.\nBring a "
                               u"coat.\nCity\tTime\nMontréal\t12:00\nOne\nTwo");
  }

  void discardsResourcesAndActiveContent() {
    const auto result = cleanEmailHtml(
        u"<!doctype html SYSTEM 'https://example.test/unused'><html>"
        u"<head><base href='https://example.test/'>"
        u"<link rel=stylesheet href=theme.css><meta http-equiv=refresh "
        u"content='0;url=/login'>"
        u"<style>p {background:url(beacon)}</style></head>"
        u"<body onload='run()'><p id='header' class='remote'>Hello "
        u"<a href='https://example.test/redirect' ping='track'>Sam</a> "
        u"<img src='cid:secret' srcset='file:///private' onerror='run()' "
        u"alt='A &amp; B'></p>"
        u"<script>secret()</script><noscript>hidden</noscript>"
        u"<iframe srcdoc='hidden'>hidden</iframe><object "
        u"data='file:///private'>hidden</object>"
        u"<svg><text>hidden</text></svg><math><mi>hidden</mi></math>"
        u"<template>hidden</template><form action='/submit'><input "
        u"value='secret'></form>"
        u"<!-- secret --></body></html>");
    QCOMPARE(result.fragment, u"<p>Hello Sam A &amp; B</p>");
    QCOMPARE(result.plainText, u"Hello Sam A & B");
  }

  void restrictsInlineFormatting() {
    const auto result = cleanEmailHtml(
        u"<p dir=rtl style='position:fixed; BACKGROUND: "
        u"url(https://example.test/); "
        u"TEXT-ALIGN: center; color:red; font-weight:700; '>عنوان</p>"
        u"<span "
        u"style='font-style:italic;text-decoration:underline;display:none'>"
        u"News</span>"
        u"<div align=right><b style='font-weight:bold "
        u"!important'>Test</b></div>"
        u"<p dir='ltr extra' style='text-align: left&amp;quot; onclick=alert; "
        u"font-weight:var(--heavy); font-style:italic/**/'>End</p>");
    QCOMPARE(
        result.fragment,
        u"<p dir=\"rtl\" "
        u"style=\"font-weight:bold;text-align:center;\">عنوان</p>"
        u"<span "
        u"style=\"font-style:italic;text-decoration:underline;\">News</span>"
        u"<div style=\"text-align:right;\"><b>Test</b></div><p>End</p>");
    QCOMPARE(result.plainText, u"عنوان\nNews\nTest\nEnd");
  }

  void alwaysEscapesTextAndImageDescriptions() {
    const auto result = cleanEmailHtml(
        u"<p>&lt;script&gt; &amp; &lt;/script&gt; "
        u"<img alt='&lt;img src=&quot;https://example.test/&quot;&gt;'></p>");
    QCOMPARE(result.fragment,
             u"<p>&lt;script&gt; &amp; &lt;/script&gt; "
             u"&lt;img src=&quot;https://example.test/&quot;&gt;</p>");
    QCOMPARE(result.plainText,
             u"<script> & </script> <img src=\"https://example.test/\">");
    QCOMPARE(cleanEmailHtml(result.fragment).fragment, result.fragment);
  }

  void preservesUtf8AndPreformattedText() {
    const auto result =
        cleanEmailHtml(u"<meta charset=windows-1252><p>Crème ☕ 🍵</p>\n"
                       u"<pre>line 1\n  line 2\n\tline 3</pre><p>Next</p>");
    QCOMPARE(result.plainText,
             u"Crème ☕ 🍵\nline 1\n  line 2\n\tline 3\nNext");
  }

  void handlesIncompleteMarkupWithoutTrustingAttributes() {
    const auto result =
        cleanEmailHtml(u"<div data-x=unused><P>Text <i onclick='run()'>still "
                       u"here<!-- unfinished");
    QCOMPARE(result.plainText, u"Text still here");
    QCOMPARE(result.fragment, u"<div><p>Text <i>still here</i></p></div>");
  }

  void rejectsUnreadableInput_data() {
    QTest::addColumn<QString>("input");
    QTest::newRow("empty") << QString();
    QTest::newRow("whitespace") << u"  <p>&nbsp;   </p>"_s;
    QTest::newRow("script-only") << u"<script>hello()</script>"_s;
    QTest::newRow("tracking-only")
        << u"<img src='https://example.test/pixel'>"_s;
    QTest::newRow("nul") << u"hello\0world"_s;
    QTest::newRow("invalid-utf16") << QString(1, QChar(0xd800));
    QTest::newRow("bytes") << QString(maximumHtmlBodyBytes / 2 + 1, u'é');
    QTest::newRow("length") << QString(maximumHtmlBodyBytes + 1, u'a');
    QTest::newRow("depth") << (u"header<div>"_s.repeated(80) + u"leaf");
    QTest::newRow("count") << (u"body"_s + u"<br>"_s.repeated(35000));
  }

  void rejectsUnreadableInput() {
    QFETCH(QString, input);
    const auto result = cleanEmailHtml(input);
    QVERIFY(result.fragment.isEmpty());
    QVERIFY(result.plainText.isEmpty());
  }

  void acceptsFullUtf8ByteBudget() {
    const auto text = QString(maximumHtmlBodyBytes / 2, u'é');
    const auto result = cleanEmailHtml(text);
    QCOMPARE(result.fragment, text);
    QCOMPARE(result.plainText, text);
  }

  void escapingOverBudgetKeepsPlainFallback() {
    const auto text = QString(maximumHtmlBodyBytes / 2, u'"');
    const auto result = cleanEmailHtml(u"<p>"_s + text + u"</p>");
    QVERIFY(result.fragment.isEmpty());
    QCOMPARE(result.plainText, text);
  }
};

QTEST_GUILESS_MAIN(EmaildHtmlTest)
#include "emaild_html_test.moc"
