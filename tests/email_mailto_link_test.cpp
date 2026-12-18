#include "email/mailto_link.h"

#include <QTest>

using HyprShelld::MailtoLink::parse;
using namespace Qt::StringLiterals;

class EmailMailtoLinkTest final : public QObject {
    Q_OBJECT

private slots:
    void blankAndPartialLinks()
    {
        const auto blank = parse(u"mailto:"_s);
        QVERIFY(blank);
        QCOMPARE(blank->size(), 4);
        for (const auto &field : {u"to"_s, u"cc"_s, u"subject"_s, u"plainBody"_s}) {
            QCOMPARE(blank->value(field).typeId(), QMetaType::QString);
            QVERIFY(blank->value(field).toString().isEmpty());
        }
        const auto partial = parse(u"mailto:?subject=Hello&body="_s);
        QVERIFY(partial);
        QCOMPARE(partial->value("subject").toString(), "Hello");
        QVERIFY(partial->value("to").toString().isEmpty());
    }

    void decodesOnceIntoPlainText()
    {
        const auto fields = parse(u"MailTo:alex+print@example.test,jo%40example.test"
                                  "?CC=team%2Bsupport%40example.test&SuBjEcT=Caf%C3%A9%20%26%20C++"
                                  "&body=%3Cb%3EHello%3C%2Fb%3E%0D%0A%F0%9F%8C%BF%0A"
                                  "%09%2526bcc%3Dtest%3F%23%25"_s);
        QVERIFY(fields);
        QCOMPARE(fields->size(), 4);
        QCOMPARE(fields->value("to").toString(), "alex+print@example.test,jo@example.test");
        QCOMPARE(fields->value("cc").toString(), "team+support@example.test");
        QCOMPARE(fields->value("subject").toString(), u"Café & C++"_s);
        QCOMPARE(fields->value("plainBody").toString(), u"<b>Hello</b>\n🌿\n\t%26bcc=test?#%"_s);
    }

    void queryRecipientsAndEncodedDelimiters()
    {
        const auto fields = parse(u"mailto:?%54O=project%26sales@example.test%2C%22team%2Cwest%22@example.test"
                                  "&cc=jos%C3%A9@example.test&subject=Press%20%23%3D4&body=A%26B"_s);
        QVERIFY(fields);
        QCOMPARE(fields->value("to").toString(), u"project&sales@example.test,\"team,west\"@example.test"_s);
        QCOMPARE(fields->value("cc").toString(), u"josé@example.test"_s);
        QCOMPARE(fields->value("subject").toString(), "Press #=4");
        QCOMPARE(fields->value("plainBody").toString(), "A&B");
    }

    void rejectsAmbiguousOrUnsafeInput()
    {
        for (const QStringView link : {
                 u"", u"https://example.test", u" mailto:", u"mailto://user@example.test",
                 u"mailto:%2F%2Fuser@example.test", u"mailto:/user@example.test",
                 u"mailto:a@example.test#fragment", u"mailto:a@invalid", u"mailto:unfinished@",
                 u"mailto:Alex%20%3Ca@example.test%3E", u"mailto:%3Ca@example.test%3E",
                 u"mailto:a@example.test,,b@example.test", u"mailto:a@example.test,",
                 u"mailto:a@example.test;b@example.test", u"mailto:a@example.test,A@example.test",
                 u"mailto:a@example.test?cc=A%40example.test",
                 u"mailto:jos%C3%A9@example.test?cc=jose%CC%81@example.test",
                 u"mailto:a@example.test?to=b@example.test", u"mailto:?to=&To=a@example.test",
                 u"mailto:?subject=old&%53UBJECT=new", u"mailto:?BODY=&body=second",
                 u"mailto:?Cc=a@example.test&cC=b@example.test",
                 u"mailto:?bcc=hidden@example.test", u"mailto:?%42cC=hidden@example.test",
                 u"mailto:?from=sender@example.test", u"mailto:?reply-to=sender@example.test",
                 u"mailto:?attach=/tmp/file", u"mailto:?attachment=file:///tmp/file",
                 u"mailto:?headers=X", u"mailto:?send=1", u"mailto:?html=true",
                 u"mailto:?subject", u"mailto:?=empty", u"mailto:?body=x&", u"mailto:?subject=x?body=y",
                 u"mailto:?subject=bad%0D%0ABcc%3Ahidden@example.test",
                 u"mailto:?subject=bad%0A", u"mailto:?subject=bad%09", u"mailto:?subject=raw space",
                 u"mailto:a@example.test%0D%0A", u"mailto:?cc=%0Auser@example.test",
                 u"mailto:?body=raw\nnewline", u"mailto:?body=bad%0D", u"mailto:?body=%00",
                 u"mailto:?body=%7f", u"mailto:?body=%C2%85", u"mailto:?body=%E2%80%A8",
                 u"mailto:?subject=%E2%80%AEabc", u"mailto:?subject=%EF%BB%BF",
                 u"mailto:?subject=%", u"mailto:?subject=%0", u"mailto:%zz@example.test",
                 u"mailto:?%GG=x", u"mailto:?body=%FF", u"mailto:?body=%C0%80",
                 u"mailto:?body=%ED%A0%80", u"mailto:?body=%E2%82"}) {
            QVERIFY(!parse(link.toString()));
        }
        QVERIFY(!parse(u"mailto:?body="_s + QChar(0xd800)));
    }

    void enforcesBoundsWithoutTruncation()
    {
        const auto subject = u"mailto:?subject="_s + QString(998, u'x');
        QVERIFY(parse(subject));
        QVERIFY(!parse(subject + u'x'));

        QStringList recipients;
        for (int i = 0; i < 32; ++i)
            recipients.append(QString::number(i) + QString(60, u'x') + u"@example.test"_s);
        const auto addresses = u"mailto:"_s + recipients.join(u',');
        QVERIFY(parse(addresses));
        const auto longList = recipients.join(u',') + u',' + recipients.join(u',').replace(u'x', u'y');
        QVERIFY(longList.size() > 4096);
        QVERIFY(!parse(u"mailto:?cc="_s + longList));
        QVERIFY(!parse(u"mailto:"_s + longList));

        const auto prefix = u"mailto:?body="_s;
        const auto exact = prefix + QString(65536 - prefix.size() - 2, u'x') + u'é';
        QCOMPARE(exact.toUtf8().size(), 65536);
        QVERIFY(parse(exact));
        QVERIFY(!parse(exact + u'x'));
    }
};

QTEST_GUILESS_MAIN(EmailMailtoLinkTest)
#include "email_mailto_link_test.moc"
