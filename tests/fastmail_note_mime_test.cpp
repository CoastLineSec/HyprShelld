#include "accountsd/fastmail_note_mime.h"

#include <QTest>

using namespace HyprShelld::Accounts::FastmailNoteMime;

namespace {

const QString id = "550e8400-e29b-41d4-a716-446655440000";
const QByteArray note = "X-Uniform-Type-Identifier: com.apple.mail-note\r\n"
                        "X-Universally-Unique-Identifier: 550E8400-E29B-41D4-A716-446655440000\r\n";
const QByteArray headers = note + "Subject: Example\r\nMIME-Version: 1.0\r\n";

} // namespace

class FastmailNoteMimeTest final : public QObject {
  Q_OBJECT

private slots:
  void identityFromHeaders() {
    QCOMPARE(identity(note + "\r\n"), id);
    QCOMPARE(identity(note), id);
    QCOMPARE(identity(note.toLower()), id);
    QCOMPARE(identity(QByteArray(note).replace(": 550E", ":\r\n 550E")), id);
    QVERIFY(identity(note + note).isEmpty());
    QVERIFY(identity(QByteArray(note).replace("mail-note", "mail-message")).isEmpty());
    QVERIFY(identity(QByteArray(note).replace("550E", "bad")).isEmpty());
    QVERIFY(identity(QByteArray(note).replace("550E", "550E-")).isEmpty());
    QVERIFY(identity(QByteArray(note).replace(id.toUpper().toLatin1(),
                                              "00000000-0000-0000-0000-000000000000"))
                .isEmpty());
    QVERIFY(identity("Subject: unrelated\r\n\r\n" + note).isEmpty());
  }

  void roundTrip() {
    const QString title = QString("📒 Café – 予定 ").repeated(8) + "=?utf-8?B?WA==?=";
    const QString text = "\n  body\t & <div>\"text\"</div>  \n\n<script>literal</script>\n📷  \n";
    const auto raw = encode(id, title, text);
    QVERIFY(!raw.isEmpty());
    QCOMPARE(identity(raw), id);
    QVERIFY(raw.contains("X-Mail-Created-Date: "));
    QVERIFY(raw.contains("Message-ID: <"));
    QVERIFY(raw.contains("Content-Type: text/html; charset=UTF-8\r\n"));
    for (const auto &line : raw.split('\n')) {
      QVERIFY(line.isEmpty() || line.endsWith('\r'));
      QVERIFY(line.size() <= 79);
    }
    const auto html = QByteArray::fromBase64(raw.mid(raw.indexOf("\r\n\r\n") + 4));
    QVERIFY(html.contains("&lt;script&gt;literal&lt;/script&gt;"));
    QVERIFY(!html.contains("<script>"));
    const QJsonObject expected{{"title", title}, {"content", text}, {"images", 0}, {"html", true}};
    QCOMPARE(decode(raw), expected);
    for (const auto &body :
         QStringList{"", " ", "\n\n", "a\tb", "\ufeffinitial", "\nleading\n\n"}) {
      const auto fields = decode(encode(id, "Title", body));
      QCOMPARE(fields.value("title").toString(), "Title");
      QCOMPARE(fields.value("content").toString(), body);
    }
  }

  void plainAndHtml() {
    const auto plain = headers + "Content-Type: text/plain; charset=iso-8859-1\r\n"
                                 "Content-Transfer-Encoding: quoted-printable\r\n\r\n"
                                 "caf=E9\r\nsecond=\r\n line";
    QCOMPARE(decode(plain).value("content").toString(), "café\nsecond line");
    QCOMPARE(decode(plain).value("html").toBool(), false);
    const auto textSource = preview(plain);
    QVERIFY(textSource && !textSource->html && textSource->images.isEmpty());
    QCOMPARE(textSource->body, "café\nsecond line");

    const auto rich =
        headers +
        "Content-Type: text/html; charset=UTF-8\r\n\r\n"
        "<!DOCTYPE html SYSTEM 'file:///not-a-file'><html><head><title>not the title</title>"
        "<style>ignored</style></head><body><div>First &amp; <strong>second</strong></div>"
        "<div><script>hidden</script><em>last</em><br>line</div>"
        "<img src='https://invalid.example/private.png'><object "
        "data='file:///not-a-file'>ignored</object>"
        "<div hidden>hidden</div></body></html>";
    const QJsonObject expected{{"title", "Example"},
                               {"content", "First & second\nlast\nline"},
                               {"html", true},
                               {"images", 0}};
    QCOMPARE(decode(rich), expected);
  }

  void preferredAlternativeAndEmbeddedImage() {
    const auto original =
        headers + "Content-Type: multipart/related; boundary=outer; start=\"<body>\"\r\n\r\n"
                  "--outer\r\nContent-ID: <picture>\r\nContent-Type: image/png\r\n"
                  "Content-Transfer-Encoding: base64\r\n\r\niVBORw0KGgo=\r\n"
                  "--outer\r\nContent-ID: <body>\r\nContent-Type: multipart/alternative; "
                  "boundary=inner\r\n\r\n"
                  "--inner\r\nContent-Type: text/html; charset=utf-8\r\n\r\n"
                  "<div>Original <b>Web edit</b><object type='application/x-apple-msg-attachment' "
                  "data='cid:picture'></object></div>\r\n"
                  "--inner\r\nContent-Type: text/plain\r\n\r\nOriginal Phone edit\r\n--inner--\r\n"
                  "--outer\r\nContent-Type: text/html\r\nContent-Disposition: attachment\r\n\r\n"
                  "<p>Other text</p>\r\n--outer--\r\n";
    const QByteArray copy(original.constData(), original.size());
    const QJsonObject expected{
        {"title", "Example"}, {"content", "Original Web edit"}, {"html", true}, {"images", 1}};
    QCOMPARE(identity(original), id);
    QCOMPARE(decode(original), expected);
    const auto source = preview(original);
    QVERIFY(source && source->html);
    QCOMPARE(source->title, "Example");
    QCOMPARE(source->body,
             "<div>Original <b>Web edit</b><object type='application/x-apple-msg-attachment' "
             "data='cid:picture'></object></div>");
    QCOMPARE(source->images.size(), 1);
    QCOMPARE(source->images.first().cid, "picture");
    QCOMPARE(source->images.first().mimeType, "image/png");
    QCOMPARE(source->images.first().bytes, QByteArray::fromHex("89504e470d0a1a0a"));
    QCOMPARE(original, copy);
    QVERIFY(
        decode(QByteArray(original).replace("start=\"<body>\"", "start=\"<missing>\"")).isEmpty());
    QVERIFY(decode(original.first(original.lastIndexOf("--outer--"))).isEmpty());
    QVERIFY(!preview(original.first(original.lastIndexOf("--outer--"))));
  }

  void scopedPreviewResources() {
    const auto raw =
        headers +
        "Content-Type: multipart/alternative; boundary=a\r\n\r\n"
        "--a\r\nContent-Type: multipart/related; boundary=b\r\n\r\n"
        "--b\r\nContent-Type: text/html\r\n\r\n<b>Old</b>\r\n"
        "--b\r\nContent-Type: image/png\r\nContent-ID: <PHOTO>\r\n\r\nold\r\n--b--\r\n"
        "--a\r\nContent-Type: multipart/related; boundary=c\r\n\r\n"
        "--c\r\nContent-Type: text/html; charset=iso-8859-1\r\n"
        "Content-Transfer-Encoding: quoted-printable\r\n\r\n"
        "<i>Caf=E9</i><img src=3D'cid:PHOTO'>\r\n"
        "--c\r\nContent-Type: IMAGE/JPEG; name=\"photo.jpg\"\r\n"
        "Content-Disposition: attachment; filename=\"photo.jpg\"\r\nContent-ID: <PHOTO>\r\n"
        "Content-Transfer-Encoding: quoted-printable\r\n\r\n=FF=D8=00=FF=D9\r\n"
        "--c\r\nContent-Type: image/png\r\nContent-Disposition: inline\r\n\r\nunlinked\r\n"
        "--c\r\nContent-Type: image/png\r\nContent-Disposition: attachment\r\n\r\nignored\r\n"
        "--c\r\nContent-Type: image/png\r\nContent-ID: <bad id>\r\n\r\nignored\r\n"
        "--c\r\nContent-Type: image/png\r\nContent-Transfer-Encoding: base64\r\n\r\n???\r\n"
        "--c--\r\n--a--\r\n";
    const auto source = preview(raw);
    QVERIFY(source && source->html);
    QCOMPARE(source->body, "<i>Café</i><img src='cid:PHOTO'>");
    QCOMPARE(source->images.size(), 2);
    QCOMPARE(source->images.at(0).cid, "PHOTO");
    QCOMPARE(source->images.at(0).mimeType, "image/jpeg");
    QCOMPARE(source->images.at(0).bytes, QByteArray::fromHex("ffd800ffd9"));
    QVERIFY(source->images.at(1).cid.isEmpty());
    QCOMPARE(source->images.at(1).bytes, "unlinked");
    QCOMPARE(decode(raw).value("images").toInt(), 6);
  }

  void ambiguousAndExcessImages() {
    QByteArray raw = headers +
                     "Content-Type: multipart/mixed; boundary=a\r\n\r\n"
                     "--a\r\nContent-Type: text/plain\r\n\r\nText\r\n"
                     "--a\r\nContent-Type: image/png\r\nContent-Disposition: attachment\r\n"
                     "Content-ID: <file>\r\n\r\nignore\r\n";
    for (int i = 0; i < 19; ++i)
      raw += "--a\r\nContent-Type: image/png\r\nContent-ID: <id" + QByteArray::number(i) +
             ">\r\n\r\nphoto\r\n";
    raw += "--a\r\nContent-Type: image/png\r\nContent-ID: id0\r\n\r\nduplicate\r\n--a--\r\n";
    const auto source = preview(raw);
    QVERIFY(source && !source->html);
    QCOMPARE(source->images.size(), 16);
    QCOMPARE(source->images.first().cid, "id1");
    QCOMPARE(source->images.last().cid, "id16");
    QCOMPARE(decode(raw).value("images").toInt(), 21);
    QVERIFY(!preview(raw + QByteArray(8 * 1024 * 1024, 'x')));
  }

  void malformedAndOversized() {
    for (const QByteArray &part : QList<QByteArray>{
             "Subject: ambiguous\r\n\r\ntext", "Content-Type: application/octet-stream\r\n\r\ntext",
             "Content-Type: text/plain\r\nContent-Disposition: attachment\r\n\r\nignored",
             "Content-Transfer-Encoding: base64\r\n\r\ninvalid??",
             "Content-Transfer-Encoding: base64\r\n\r\nAA==",
             "Content-Transfer-Encoding: quoted-printable\r\n\r\nabc=X0",
             "Content-Transfer-Encoding: unknown\r\n\r\nabc",
             "Content-Type: text/plain; charset=utf-8\r\n\r\n\xc3",
             "Content-Type: multipart/related; boundary=missing\r\n\r\nnothing",
             "Content-Type: message/rfc822\r\n\r\nSubject: nested\r\n\r\ntext"})
      QVERIFY2(decode(headers + part).isEmpty(), part.constData());
    QVERIFY(decode("Subject: unrelated\r\n\r\ntext").isEmpty());
    QVERIFY(decode(headers).isEmpty());
    QVERIFY(decode(headers + "\r\n" + QByteArray(2 * 1024 * 1024 + 1, 'a')).isEmpty());
    QVERIFY(decode(headers + "\r\n" + QByteArray(8 * 1024 * 1024, 'x')).isEmpty());
    QVERIFY(encode(id, "First\r\nInjected: mail", "body").isEmpty());
    QVERIFY(encode(id, QString(121, 'a'), "body").isEmpty());
    QVERIFY(encode(id + "\n", "title", "body").isEmpty());
    QVERIFY(encode(id, "title", QString(1024 * 1024 + 1, u'é')).isEmpty());
    QVERIFY(encode(id, "title", QString(2 * 1024 * 1024, '&')).isEmpty());
    const auto limit = QString(2 * 1024 * 1024, 'x');
    QCOMPARE(decode(encode(id, "title", limit)).value("content").toString(), limit);
  }

  void nestedAndBinaryParts() {
    const QByteArray first = "Content-Type: text/plain\r\n\r\nvisible";
    const QByteArray image = "Content-Type: image/png\r\nContent-Transfer-Encoding: binary\r\n\r\n";
    const auto mixed = headers + "Content-Type: multipart/mixed; boundary=z\r\n\r\n--z\r\n" +
                       first + "\r\n--z\r\n" + image + QByteArray("a\0b", 3) + "\r\n--z--\r\n";
    const QJsonObject expected{
        {"title", "Example"}, {"content", "visible"}, {"html", false}, {"images", 1}};
    QCOMPARE(decode(mixed), expected);
    const auto source = preview(mixed);
    QVERIFY(source);
    QCOMPARE(source->images.size(), 1);
    QCOMPARE(source->images.first().bytes, QByteArray("a\0b", 3));

    QByteArray nested = first;
    for (int i = 0; i < 15; ++i) {
      const auto boundary = QByteArray::number(i);
      nested = "Content-Type: multipart/alternative; boundary=" + boundary + "\r\n\r\n--" +
               boundary + "\r\n" + nested + "\r\n--" + boundary + "--\r\n";
    }
    QVERIFY(decode(headers + nested).isEmpty());
    const auto deep = headers + "Content-Type: text/html\r\n\r\n" +
                      QByteArray("<div>").repeated(80) + "nested" +
                      QByteArray("</div>").repeated(80);
    QVERIFY(decode(deep).isEmpty());
  }
};

QTEST_GUILESS_MAIN(FastmailNoteMimeTest)
#include "fastmail_note_mime_test.moc"
