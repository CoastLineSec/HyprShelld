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

  void separatesDestinationsFromRenderedContent() {
    const auto result = cleanEmailHtml(
        u"<p>Read <a href='HTTPS://Guide.Example.test/café?a=1&amp;b=2#one' "
        u"ping='https://hidden.test/'>our <b>field</b> guide</a>.</p>"
        u"<script><a href='https://hidden.test/'>trap</a></script>"
        u"<a href='https://empty.example.test/'></a>"
        u"<a href='/local'>Next</a>");
    QCOMPARE(result.plainText, u"Read our field guide.\nNext");
    QCOMPARE(result.fragment, u"<p>Read our <b>field</b> guide.</p>Next");
    QVERIFY(!result.linksJson.contains(u"hidden"));
    const auto links = reviewLinks(result.linksJson);
    QCOMPARE(links.size(), 1);
    const auto link = links.first().toMap();
    QCOMPARE(link.size(), 5);
    QCOMPARE(link.value(u"label"_s).toString(), u"our field guide"_s);
    QCOMPARE(link.value(u"url"_s).toString(),
             u"https://guide.example.test/caf%C3%A9?a=1&b=2#one"_s);
    QCOMPARE(link.value(u"host"_s).toString(), u"guide.example.test"_s);
    QVERIFY(link.value(u"warning"_s).toString().isEmpty());
    QVERIFY(link.value(u"canOpen"_s).toBool());
  }

  void recognizesPlainDestinationsWithoutChangingTheText() {
    const auto json =
        plainLinksJson(u"See (https://example.test/page_(a)), then "
                       u"<https://other.test/?q=1&b=2>.\n"
                       u"https://example.test/page_(a) file:///tmp/document "
                       u"mailto:sam@example.test xhttps://not.example.test/");
    const auto links = reviewLinks(json);
    QCOMPARE(links.size(), 2);
    const auto first = links.first().toMap();
    QCOMPARE(first.value(u"url"_s).toString(),
             u"https://example.test/page_(a)"_s);
    QVERIFY(first.value(u"label"_s).toString().isEmpty());
    QCOMPARE(links.last().toMap().value(u"url"_s).toString(),
             u"https://other.test/?q=1&b=2"_s);
    const auto escaped = reviewLinks(plainLinksJson(u"https://example.test/a%20b"));
    QCOMPARE(escaped.size(), 1);
    QCOMPARE(escaped.first().toMap().value(u"url"_s).toString(), u"https://example.test/a%20b"_s);
    QVERIFY(plainLinksJson(u"No web links").isEmpty());
    QVERIFY(plainLinksJson(u"https://example.test/\0extra"_s).isEmpty());
    QVERIFY(plainLinksJson(QString(maximumPlainBodyBytes + 1, u'x') +
                           u" https://example.test/")
                .isEmpty());
  }

  void warningsRequireReview() {
    const auto result = cleanEmailHtml(
        u"<a href='https://landing.test/'>https://billing.test/pay</a>"
        u"<a href='https://landing.test/'>Go to billing.test</a>"
        u"<a href='http://example.test/'>Unencrypted</a>"
        u"<a href='https://bücher.example/'>International</a>"
        u"<a href='https://xn--bcher-kva.example/'>Encoded name</a>"
        u"<a href='https://192.0.2.1/'>Address</a>"
        u"<a href='https://[::1]/'>Loopback</a>"
        u"<a href='https://localhost/'>Local</a>"
        u"<a href='https://printer.local/'>Printer</a>"
        u"<a href='https://example.test:444/'>Another port</a>");
    const auto links = reviewLinks(result.linksJson);
    QCOMPARE(links.size(), 10);
    for (const auto &entry : links) {
      const auto link = entry.toMap();
      QVERIFY(!link.value(u"canOpen"_s).toBool());
      QVERIFY(!link.value(u"warning"_s).toString().isEmpty());
      QVERIFY(!link.value(u"url"_s).toString().contains(u'ü'));
    }
    QCOMPARE(links.at(3).toMap().value(u"host"_s).toString(),
             u"xn--bcher-kva.example"_s);
    const auto same = cleanEmailHtml(
        u"<a href='https://guide.example.test/'>Guide.Example.Test</a>");
    QVERIFY(reviewLinks(same.linksJson)
                .value(0)
                .toMap()
                .value(u"canOpen"_s)
                .toBool());
  }

  void dropsAmbiguousAddresses() {
    for (const auto *url : {u"file:///tmp/mail",
                            u"data:text/html,hidden",
                            u"javascript:void(0)",
                            u"mailto:user@example.test",
                            u"//example.test",
                            u"https:///name",
                            u"https://a@host.test/",
                            u"https://@host.test/",
                            u"https://a:pass@host.test/",
                            u"https://localhost:0",
                            u"https://host.test:",
                            u"https://host.test:65536",
                            u"https://host.test./",
                            u"https://bad..test/",
                            u"https://host%2Etest/",
                            u"https://host.test\\@other.test/",
                            u"https://host.test/space here",
                            u"https://host.test/%0d%0a",
                            u"https://host.test/%zz",
                            u"https://host.test/%ff",
                            u"https://host.test/\u202etrick",
                            u"https://host.test/%E2%80%AEtrick",
                            u"https://host.test/%00",
                            u"https://host.test/%5cname"}) {
      const auto result =
          cleanEmailHtml(u"<a href='"_s + url + u"'>Details</a>");
      QCOMPARE(result.plainText, u"Details");
      QVERIFY2(result.linksJson.isEmpty(), qPrintable(QString::fromUtf16(url)));
    }
    QVERIFY(cleanEmailHtml(u"<a href='https://example.test/'>x\u202eabc</a>")
                .linksJson.isEmpty());
  }

  void rejectsAlteredOrOversizedMetadata() {
    const auto json = plainLinksJson(u"https://example.test/");
    QVERIFY(!json.isEmpty());
    const auto row = json.mid(1, json.size() - 2);
    const QStringList bad{
        u"{}"_s,
        u"["_s,
        u"[null]"_s,
        json + u" ",
        u"["_s + row + u',' + row + u']',
        uR"([{"label":false,"url":"https://example.test/"}])"_s,
        uR"([{"label":"","url":"https://example.test/","extra":1}])"_s,
        uR"([{"label":"","label":"","url":"https://example.test/"}])"_s,
        uR"([{"label":"","url":"file:///tmp/mail"}])"_s,
        uR"([{"label":"","url":"https://Example.test/"}])"_s,
        uR"([{"label":"A\nB","url":"https://example.test/"}])"_s,
        QString(65537, u' ')};
    for (const auto &data : bad)
      QVERIFY(reviewLinks(data).isEmpty());
    const auto address = u"https://example.test/"_s;
    const auto max = address + QString(2048 - address.size(), u'x');
    QCOMPARE(reviewLinks(plainLinksJson(max)).size(), 1);
    QVERIFY(plainLinksJson(max + u'x').isEmpty());
    QVERIFY(cleanEmailHtml(u"<a href='https://example.test/'>"_s +
                           QString(161, u'x') + u"</a>")
                .linksJson.isEmpty());

    QString many;
    for (int i = 0; i < 40; ++i)
      many += u"https://example.test/%1 "_s.arg(i);
    QCOMPARE(reviewLinks(plainLinksJson(many)).size(), 24);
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
