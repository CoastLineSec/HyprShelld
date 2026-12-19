#include "email/draft_message.h"
#include "email/message_import.h"
#include "email_attachment.h"

#include <QTest>

using namespace HyprShelld;
using namespace Qt::StringLiterals;

namespace {

QVariantMap file(const QString &name, const QByteArray &data)
{
    return {{u"name"_s, name}, {u"data"_s, data}};
}

void roundTrip(const QVariantMap &fields, const QVariantList &files = {})
{
    const auto encoded = DraftMessage::encode(fields, files);
    QVERIFY(encoded);
    const auto result = MessageImport::decode(*encoded);
    QVERIFY2(result.error.isEmpty(), qPrintable(result.error));
    QVERIFY(result.warning.isEmpty());
    QCOMPARE(result.fields, fields);
    QCOMPARE(result.files, files);
}

void reject(const QByteArray &message)
{
    const auto result = MessageImport::decode(message);
    QVERIFY(!result.error.isEmpty());
    QVERIFY(result.fields.isEmpty());
    QVERIFY(result.files.isEmpty());
    QVERIFY(result.warning.isEmpty());
}

} // namespace

class EmailMessageImportTest final : public QObject {
    Q_OBJECT

private slots:
    void exportAndReopen();
    void multipart();
    void contactAttachments()
    {
        const QByteArray data = "BEGIN:VCARD\r\nVERSION:4.0\r\nFN:Alice\r\nEND:VCARD\r\n";
        for (const auto &mime : {"text/vcard", "TEXT/X-VCARD; charset=utf-8", "application/vcard", "application/x-vcard"}) {
            const auto result = MessageImport::decode(QByteArray("Subject: Contact\r\nContent-Type: ") + mime
                + "\r\nContent-Transfer-Encoding: base64\r\n\r\n" + data.toBase64());
            QVERIFY2(result.error.isEmpty(), qPrintable(result.error));
            QCOMPARE(result.files, QVariantList{file(u"contact.vcf"_s, data)});
            QVERIFY(result.fields.value(u"plainBody"_s).toString().isEmpty());
        }
        const QVariantMap fields{{u"to"_s, QString{}}, {u"cc"_s, QString{}},
                                 {u"subject"_s, u"Contact"_s}, {u"plainBody"_s, u"Hello"_s}};
        const QVariantList files{file(u"contact.vcf"_s, data)};
        const auto encoded = DraftMessage::encode(fields, files);
        QVERIFY(encoded && encoded->contains("Content-Type: text/vcard; charset=UTF-8"));
        roundTrip(fields, files);
    }

    void exportedFormatting()
    {
        const QVariantMap fields{{u"to"_s, QString{}}, {u"cc"_s, QString{}},
                                 {u"subject"_s, u"Styled"_s}, {u"plainBody"_s, u"Hello\n<img> & 🌻"_s},
                                 {u"formatting"_s, u"[[0,5,1]]"_s}};
        for (const auto &files : {QVariantList{}, QVariantList{file(u"notes.txt"_s, "Hello")}}) {
            const auto encoded = DraftMessage::encode(fields, files);
            QVERIFY(encoded);
            const auto result = MessageImport::decode(*encoded);
            QVERIFY2(result.error.isEmpty(), qPrintable(result.error));
            const auto html = result.fields.value(u"htmlText"_s).toString();
            QVERIFY(html.contains(u"<b>Hello</b>"_s));
            QVERIFY(!html.contains(u"<img>"_s));
            QCOMPARE(result.fields.value(u"plainBody"_s), fields.value(u"plainBody"_s));
            QVERIFY(!result.fields.contains(u"formatting"_s));
            QVERIFY(!result.warning.isEmpty());
            QCOMPARE(result.files, files);
        }
    }
    void formatted()
    {
        const auto html = MessageImport::decode("Content-Type: text/html; charset=UTF-8\n\n"
            "<h1>Hello</h1><p>World</p><img src='https://example.test/track'><script>hidden</script>");
        QVERIFY2(html.error.isEmpty(), qPrintable(html.error));
        const auto fragment = html.fields.value("htmlText").toString();
        QVERIFY(fragment.contains("<h1>Hello</h1>"));
        QVERIFY(!fragment.contains("example.test") && !fragment.contains("hidden"));
        QVERIFY(html.fields.value("plainBody").toString().contains("World"));
        QVERIFY(!html.fields.contains("links"));
        const auto web = MessageImport::decode("Content-Type: text/html; charset=UTF-8\n\n"
            "<a href='https://example.test/info'>Read more</a>");
        QCOMPARE(web.fields.value("links").toList().size(), 1);
        QVERIFY(!web.fields.value("htmlText").toString().contains("example.test"));
        const auto mixed = MessageImport::decode("Content-Type: multipart/alternative; boundary=x\n\n"
            "--x\nContent-Type: text/plain\n\nOriginal\n--x\nContent-Type: text/html\n\n<b>Other</b>\n--x--\n");
        QVERIFY(mixed.error.isEmpty());
        QCOMPARE(mixed.fields.value("plainBody").toString(), "Original");
        QVERIFY(mixed.fields.value("htmlText").toString().contains("Other"));
    }
    void malformed();
    void limits();
};

void EmailMessageImportTest::exportAndReopen()
{
    QVariantMap fields{{u"to"_s, QString{}}, {u"cc"_s, QString{}},
                       {u"subject"_s, QString{}}, {u"plainBody"_s, QString{}}};
    roundTrip(fields);
    fields[u"to"_s] = u"\"Brooks, Théo\" <theo@example.test>, \"Alex, B\"@example.test"_s;
    fields[u"cc"_s] = u"李明 <lee@example.test>"_s;
    fields[u"subject"_s] = u"Trip 🧳 Привет "_s.repeated(45);
    fields[u"plainBody"_s] = u"One\nTwo\n\n☕\t<text>\nBcc: body text\n"_s;
    const auto name = u"旅の写真 🏔️"_s.repeated(10) + u".jpg"_s;
    roundTrip(fields, {file(name, QByteArray("a\0b\xff", 4)), file(name, {}),
                       file(u"Report \"final\" 50%;.txt"_s, QByteArray(1024, 'x'))});
    fields[u"subject"_s] = u"\ufeffLiteral text"_s;
    fields[u"plainBody"_s] = u"\ufeffFirst line"_s;
    roundTrip(fields, {file(u"=?UTF-8?Q?Test?="_s, {}), file(u"=?UTF-8?Q?Long_filename?="_s, {})});
    fields[u"to"_s] = u"a@b.com,"_s.repeated(511) + u"a@b.com"_s;
    roundTrip(fields);
    fields[u"to"_s] = QString(4083, u'A') + u"<a@x.example>"_s;
    roundTrip(fields);
    fields[u"to"_s] = QString(4080, u'茶') + u" <a@x.example>"_s;
    fields[u"subject"_s] = QString(998, u'字');
    fields[u"plainBody"_s] = QString(1024 * 1024, u'旅');
    roundTrip(fields, {file(QString(85, u'桃'), QByteArray(EmailAttachment::maxFileBytes, 'a'))});
}

void EmailMessageImportTest::multipart()
{
    const auto message =
        "From: =?UTF-8?Q?Andr=C3=A9?= <andre@example.test>\n"
        "To: =?UTF-8?Q?Brooks=2C_Ada?= <ada@example.test>,\n sam@example.test\n"
        "Bcc: private@example.test\nX-Other: internal\n"
        "Subject: =?ISO-8859-1?Q?R=E9sum=E9?=\n"
        "Content-Type: multipart/mixed; boundary=outer\n\nPreamble\n"
        "--outer\nContent-Type: multipart/alternative; boundary=\"inner\"\n\n"
        "--inner\nContent-Type: text/plain; charset=iso-8859-1\n"
        "Content-Transfer-Encoding: quoted-printable\n\nCaf=E9=\n shop\n"
        "--inner\nContent-Type: text/html\n\n<img src='https://example.test/remote'>\n"
        "--inner--\n--outer\nContent-Type: text/plain\n"
        "Content-Disposition: attachment; filename=\"notes.txt\"\n\nfiles\n--outer--\nEpilogue"_ba;
    const auto result = MessageImport::decode(message);
    QVERIFY2(result.error.isEmpty(), qPrintable(result.error));
    QVERIFY(!result.warning.isEmpty());
    QCOMPARE(result.fields.size(), 5);
    QCOMPARE(result.fields[u"from"_s], u"André <andre@example.test>"_s);
    QCOMPARE(result.fields[u"to"_s], u"\"Brooks, Ada\" <ada@example.test>, sam@example.test"_s);
    QCOMPARE(result.fields[u"cc"_s], QString{});
    QCOMPARE(result.fields[u"subject"_s], u"Résumé"_s);
    QCOMPARE(result.fields[u"plainBody"_s], u"Café shop"_s);
    QCOMPARE(result.files, QVariantList{file(u"notes.txt"_s, "files")});
    const auto plain = MessageImport::decode("Subject: Plain\r\n\r\nFirst\r\nSecond");
    QVERIFY(plain.error.isEmpty());
    QCOMPARE(plain.fields[u"plainBody"_s], u"First\nSecond"_s);
}

void EmailMessageImportTest::malformed()
{
    reject({});
    reject("not a message");
    reject("Subject: no blank line\ntext");
    reject("To: \"unfinished\\\n\ntext");
    reject("Subject: duplicate\nSubject: second\n\ntext");
    reject("Content-Type: text/html\n\n<script>unsupported</script>");
    reject("Content-Type: text/plain; charset=x-unknown-1234\n\ntext");
    reject("Content-Type: text/plain; charset=utf-8\n\n\xff");
    reject("Content-Transfer-Encoding: base64\n\nYWJj!!==");
    reject("Content-Transfer-Encoding: quoted-printable\n\n=GG");
    reject("Content-Transfer-Encoding: x-unknown\n\ntext");
    reject("Content-Type: multipart/mixed\n\ntext");
    reject("Content-Type: multipart/encrypted; boundary=a\n\n--a--");
    const auto mixed = "Content-Type: multipart/mixed; boundary=a\n\n"
                       "--a\nContent-Type: text/plain\n\nfirst\n"
                       "--a\nContent-Disposition: attachment; "_ba;
    reject(mixed + "filename=x\n\ntruncated");
    reject(mixed + "filename=\"../outside\"\n\ndata\n--a--");
    reject(mixed + "filename*=UTF-8''folder%2Fname\n\ndata\n--a--");
    reject(mixed + "filename=x\nContent-Transfer-Encoding: base64\n\n====\n--a--");
}

void EmailMessageImportTest::limits()
{
    reject(QByteArray(DraftMessage::maxBytes + 1, 'a'));
    reject("Subject: "_ba + QByteArray(999, 'a') + "\n\ntext");
    reject("To: "_ba + QByteArray(4097, 'a') + "\n\ntext");
    reject("Subject: A\n\n"_ba + QByteArray(1024 * 1024 + 1, 'a'));
    const auto mixed = "Content-Type: multipart/mixed; boundary=a\n\n"
                       "--a\nContent-Type: text/plain\n\nfirst\n"_ba;
    const auto attachment = "--a\nContent-Disposition: attachment; filename=x\n\n"_ba;
    reject(mixed + (attachment + "a\n").repeated(EmailAttachment::maxFiles + 1) + "--a--");
    reject(mixed + attachment + QByteArray(EmailAttachment::maxFileBytes + 1, 'a') + "\n--a--");
    reject(mixed + (attachment + QByteArray(EmailAttachment::maxFileBytes, 'a') + "\n").repeated(3) + "--a--");
}

QTEST_GUILESS_MAIN(EmailMessageImportTest)
#include "email_message_import_test.moc"
