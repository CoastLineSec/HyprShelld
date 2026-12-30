#include "email/reply_message.h"
#include "email_thread.h"
#include "email_identity.h"
#include "email_recipients.h"

#include <QTest>

using namespace HyprShelld;
using namespace HyprShelld::ReplyMessage;
using namespace Qt::StringLiterals;

namespace {

const QStringList identities{u"me@example.test"_s, u"Me <work@example.test>"_s};

Source original()
{
    return {
        .sender = u"Casey <casey@example.test>"_s,
        .to = {u"Me <ME@example.test>"_s, u"Taylor <taylor@example.test>"_s},
        .cc = {u"Taylor <TAYLOR@example.test>"_s, u"work@example.test"_s, u"Lee <lee@example.test>"_s},
        .replyTo = {u"Studio <team@example.test>"_s},
        .references = {u"<start@example.test>"_s, u"second@example.test"_s},
        .messageId = u"current@example.test"_s,
        .subject = u"Weekend workshop"_s,
        .plainBody = u"See you there!\r\n\r\n> Saturday?\rYes."_s,
    };
}

} // namespace

class EmailReplyMessageTest final : public QObject {
    Q_OBJECT

private slots:
    void reviewAccountsForEveryRecipient()
    {
        using EmailRecipients::validate;
        QCOMPARE(validate({}, {}, {}), u"missing-recipients"_s);
        QVERIFY(validate({}, {}, u"private@example.test").isEmpty());
        QVERIFY(validate(u"\"Taylor, Jo\" <jo@example.test>, Pat <pat@example.test>",
                         u"\"team,work\"@example.test", u"josé@exemple.test").isEmpty());
        QCOMPARE(validate(u"Jo <JO@example.test>", {}, u"jo@example.test"), u"duplicate-recipient"_s);
        QCOMPARE(validate({}, u"josé@example.test", u"jose\u0301@example.test"), u"duplicate-recipient"_s);
        for (QStringView text : {u"pat@", u"bad address", u"bad, ok@example.test",
                                 u"ok@example.test, ", u"a@example.test,,b@example.test",
                                 u"\"missing end <ok@example.test>", u"unfinished <ok@example.test",
                                 u"test@example.test\nBcc: x@example.test", u"a\u202eb@example.test",
                                 u"\"A, B\" <a@example.test>, \"partial\\"})
            QCOMPARE(validate(u"first@example.test", {}, text), u"invalid-recipient"_s);
    }

    void concreteSenderIdsAndBounds()
    {
        using namespace EmailIdentity;
        const auto first = make(u"jmap-1", u"Me+Shop@example.test", u"Shop", true);
        const auto again = make(u"jmap-1", u"me+shop@example.test", u"Other");
        QVERIFY(first && again && first->id == again->id);
        QVERIFY(make(u"jmap-2", u"me+shop@example.test")->id != first->id);
        QVERIFY(make(u"jmap-1", u"sales@example.test")->id != first->id);
        for (QStringView value : {u"*@example.test", u"x*foo@example.test", u"x <me@example.test>",
                                  u"@example.test", u"x..y@example.test", u"a@domain..test", u"b@-a.test",
                                  u"a@example.test\nCc: private@example.test", u"me@example.test,other@example.test"})
            QVERIFY(!make(u"jmap", value));
        QVERIFY(valid({*first}));
        QVERIFY(!valid({*first, *again}));
        QVERIFY(!valid({*first, *make(u"other", u"x@example.test", {}, true)}));
        QVERIFY(!make(u"", u"me@example.test"));
        QVERIFY(make(u"gmail", u"me@example.test", u"\u202eSpoofed")->name.isEmpty());
    }

    void chooseOnlyUnambiguousRecipientsFromThisAccount()
    {
        auto source = original();
        const QStringList known{"me@example.test", "work@example.test"};
        QCOMPARE(matchingAddress(source, known), "me@example.test");
        source.to = {"elsewhere@example.test"};
        QCOMPARE(matchingAddress(source, known), "work@example.test");
        source.to = {"me@example.test, Work <WORK@example.test>"};
        QVERIFY(matchingAddress(source, known).isEmpty());
        source.to = {"Other <other@example.test>"};
        source.cc.clear();
        source.replyTo = {"me@example.test"};
        source.sender = "work@example.test";
        QVERIFY(matchingAddress(source, known).isEmpty());
        source.sent = true;
        QCOMPARE(matchingAddress(source, known), "work@example.test");
        QVERIFY(matchingAddress(source, {"foreign@example.test"}).isEmpty());
    }

    void replyUsesReplyTo()
    {
        auto source = original();
        const auto result = build("reply", source, identities);
        QVERIFY(result.error.isEmpty());
        QCOMPARE(result.fields.size(), 7);
        QCOMPARE(result.fields.value("to").toString(), "Studio <team@example.test>");
        QCOMPARE(result.fields.value("cc").toString(), "");
        QCOMPARE(result.fields.value("bcc").toString(), "");
        QCOMPARE(result.fields.value("inReplyTo").toString(), "<current@example.test>");
        QCOMPARE(result.fields.value("references").toString(),
                 "<start@example.test> <second@example.test> <current@example.test>");
        QCOMPARE(result.fields.value("subject").toString(), "Re: Weekend workshop");
        QCOMPARE(result.fields.value("plainBody").toString(),
                 "\n\nCasey <casey@example.test> wrote:\n> See you there!\n> \n> > Saturday?\n> Yes.");

        source.replyTo.clear();
        QCOMPARE(build("reply", source, identities).fields.value("to").toString(), source.sender);
        source.replyTo = {"not an address"};
        QVERIFY(build("reply", source, identities).fields.value("to").toString().isEmpty());
        source.replyTo = {"me@example.test", "work@example.test"};
        QVERIFY(build("reply", source, identities).fields.value("to").toString().isEmpty());
    }

    void replyAllExcludesSelfAndDuplicatesAcrossFields()
    {
        auto source = original();
        source.replyTo << "TEAM@example.test" << "co-host@example.test";
        source.to << "team@example.test" << "ME+news@example.test";
        source.cc << "co-host@example.test" << "Lee@Example.test";
        const auto fields = build("replyAll", source, identities).fields;
        QCOMPARE(fields.value("to").toString(), "Studio <team@example.test>, co-host@example.test, "
                                               "Taylor <taylor@example.test>, ME+news@example.test");
        QCOMPARE(fields.value("cc").toString(), "Lee <lee@example.test>");
        QCOMPARE(fields.value("bcc").toString(), "");
        QVERIFY(!fields.value("plainBody").toString().contains("taylor@example.test"));
    }

    void missingRecipientsPreventPartialReplyAll()
    {
        auto source = original();
        source.to = {"<incomplete>"};
        const auto all = build("replyAll", source, identities);
        QVERIFY(all.fields.isEmpty() && all.error.contains("recipient"));
        QVERIFY(build("reply", source, identities).fields.value("to").toString() == source.replyTo.first());
        QVERIFY(build("forward", source, identities).error.isEmpty());
        source.sent = true;
        QVERIFY(build("reply", source, identities).fields.value("to").toString().isEmpty());
        source = original();
        source.replyTo = {"<incomplete>"};
        QVERIFY(build("reply", source, identities).fields.value("to").toString().isEmpty());
        QVERIFY(build("replyAll", source, identities).fields.isEmpty());
        source = original();
        source.cc = {"<incomplete>"};
        QVERIFY(build("replyAll", source, identities).fields.isEmpty());
        source.cc = {"<>"}; // A malformed mailbox alone is not an omitted field.
        QVERIFY(build("replyAll", source, identities).error.isEmpty());
    }

    void mailboxForms()
    {
        auto source = original();
        source.replyTo = {u"\"Doe, \\\"Jamie\\\"\" <jamie@example.test>, \"two, words\"@example.test"_s};
        source.to = {u"Zoë Martin <mél@example.test>"_s, u"王明 <王@例子.测试>"_s};
        source.cc = {u"me\u0301l@example.test"_s, u"jamie@example.test"_s, u"o'brien@example.test"_s};
        const auto fields = build("replyAll", source, {u"Customer o'brien@example.test"_s}).fields;
        QCOMPARE(fields.value("to").toString(), source.replyTo.first() + u", "_s + source.to.join(u", "_s));
        QCOMPARE(fields.value("cc").toString(), "o'brien@example.test");
        source.sender = "A name only";
        source.replyTo.clear();
        QVERIFY(build("reply", source, identities).fields.value("to").toString().isEmpty());
    }

    void sentAndSelf()
    {
        auto source = original();
        source.sent = true;
        QCOMPARE(build("reply", source, identities).fields.value("to").toString(), "Taylor <taylor@example.test>");
        source.to << "ben@example.test";
        const auto sent = build("replyAll", source, identities).fields;
        QCOMPARE(sent.value("to").toString(), "Taylor <taylor@example.test>, ben@example.test");
        QCOMPARE(sent.value("cc").toString(), "Lee <lee@example.test>");
        source.sent = false;
        source.sender = "Personal <ME@example.test>";
        source.to = {"work@example.test"};
        const auto personal = build("replyAll", source, identities).fields;
        QCOMPARE(personal.value("to").toString(), "Taylor <TAYLOR@example.test>");
        QCOMPARE(personal.value("cc").toString(), "Lee <lee@example.test>");
        source.cc.clear();
        QVERIFY(build("reply", source, identities).fields.value("to").toString().isEmpty());
    }

    void forwardStartsANewConversation()
    {
        auto source = original();
        source.receivedAtUtcMs = 1730401200000;
        const auto fields = build("forward", source, {u"hidden@example.test"_s}).fields;
        QCOMPARE(fields.value("subject").toString(), "Fwd: Weekend workshop");
        for (const auto name : {"to", "cc", "bcc", "inReplyTo", "references"}) {
            QVERIFY(fields.contains(name));
            QCOMPARE(fields.value(name).typeId(), QMetaType::QString);
            QVERIFY(fields.value(name).toString().isEmpty());
        }
        const auto text = fields.value("plainBody").toString();
        QVERIFY(text.startsWith("\n\n---------- Forwarded message ----------\nFrom: Casey <casey@example.test>\nDate: "));
        QVERIFY(text.contains("\nSubject: Weekend workshop\nTo: Me <ME@example.test>, Taylor <taylor@example.test>"));
        QVERIFY(text.contains("\nCc: Taylor <TAYLOR@example.test>, work@example.test, Lee <lee@example.test>"));
        QVERIFY(text.endsWith("\n\nSee you there!\n\n> Saturday?\nYes."));
        for (const auto hidden : {"Bcc:", "hidden@example.test", "team@example.test", "current@example.test"})
            QVERIFY(!text.contains(hidden));

        source.plainBody = "Bcc: literal body text";
        QVERIFY(build("reply", source, identities).fields.value("plainBody").toString().endsWith("> Bcc: literal body text"));
    }

    void invalidTargets_data()
    {
        QTest::addColumn<QString>("address");
        int row = 0;
        for (const auto bad : {"a@localhost", "a@.example.test", "b@-example.test", "bad@a.123",
                               "me..you@example.test", "mailto:a@example.test", "a@@example.test",
                               "not a mailbox", "X <a@example.test> <b@example.test>",
                               "g@example.test\r\nBcc: hidden@example.test", "g@example.test; b@example.test",
                               "g@example.test, bad\n<g@example.test>", "\"broken <g@example.test>"})
            QTest::newRow(QByteArray::number(++row).constData()) << QString::fromUtf8(bad);
        QTest::newRow("domain whitespace") << u"a@\u2000example.test"_s;
        QTest::newRow("bidi") << u"A\u202e <a@example.test>"_s;
        QTest::newRow("too long") << QString(65, u'x') + u"@example.test"_s;
    }

    void invalidTargets()
    {
        QFETCH(QString, address);
        auto source = original();
        source.replyTo = {address};
        const auto fields = build("reply", source, identities).fields;
        QVERIFY(fields.contains("to"));
        QVERIFY(fields.value("to").toString().isEmpty());
        QVERIFY(fields.value("bcc").toString().isEmpty());
        const auto all = build("replyAll", source, identities).fields;
        QVERIFY(all.value("to").toString().isEmpty());
        QVERIFY(all.value("cc").toString().isEmpty());
    }

    void referencesAndThreadValidation()
    {
        auto source = original();
        source.references = {"<one@example.test> <two@example.test>", "two@example.test", "bogus",
                             "<current@example.test>", "bad@host\r\nBcc: hidden@example.test"};
        const auto fields = build("reply", source, identities).fields;
        const auto parent = fields.value("inReplyTo").toString();
        const auto chain = fields.value("references").toString();
        QCOMPARE(chain, "<one@example.test> <two@example.test> <current@example.test>");
        QVERIFY(EmailThread::valid(parent, chain));
        QVERIFY(EmailThread::valid({}, {}));
        QVERIFY(!EmailThread::valid(parent, {}));
        QVERIFY(!EmailThread::valid({}, chain));
        QVERIFY(!EmailThread::valid(parent, chain + u" "_s + parent));
        QVERIFY(!EmailThread::valid(parent, chain + u" <next@example.test>"_s));
        QVERIFY(!EmailThread::valid(parent, u" "_s + chain));
        QVERIFY(!EmailThread::valid(parent, u"<one@example.test>\t"_s + parent));
        QVERIFY(EmailThread::valid(u"<alias+id.1@[IPv6:2001:db8::1]>", u"<alias+id.1@[IPv6:2001:db8::1]>"));
        const auto longest = u'<' + QString(993, u'x') + u"@t>"_s;
        QVERIFY(EmailThread::valid(longest, longest));
        const auto oversized = u'<' + QString(994, u'x') + u"@t>"_s;
        QVERIFY(!EmailThread::valid(oversized, oversized));
        for (const auto bad : {"missing", "<x..y@test>", "<x@.test>", "<x@@test>", "x y@test", "<x@y> <x@y>",
                               "<x@host>\r\nBcc: hidden@example.test", "<x@host>\n"}) {
            source.messageId = QString::fromLatin1(bad);
            QVERIFY(!EmailThread::valid(source.messageId, source.messageId));
            const auto reply = build("reply", source, identities).fields;
            QVERIFY(reply.value("inReplyTo").toString().isEmpty());
            QVERIFY(reply.value("references").toString().isEmpty());
        }
    }

    void largeChainsKeepRootAndParent()
    {
        auto source = original();
        for (int i = 0; i < 25; ++i)
            source.references.append(QString(300, u'r') + QString::number(i) + u"@example.test"_s);
        const auto fields = build("reply", source, identities).fields;
        const auto chain = fields.value("references").toString();
        QVERIFY(chain.startsWith("<start@example.test> "));
        QVERIFY(chain.endsWith("24@example.test> <current@example.test>"));
        QVERIFY(chain.size() <= 4096);
        QVERIFY(EmailThread::valid(fields.value("inReplyTo").toString(), chain));
    }

    void subjectAndQuoteBounds()
    {
        auto source = original();
        source.subject = "  RE: re: Hi";
        QCOMPARE(build("reply", source, identities).fields.value("subject").toString(), "Re: Hi");
        source.subject = "Fw: FWD: Re: Hello";
        QCOMPARE(build("forward", source, identities).fields.value("subject").toString(), "Fwd: Re: Hello");
        source.subject = u"🚀"_s.repeated(600);
        source.plainBody = QString(512 * 1024, u'\n');
        const auto fields = build("reply", source, identities).fields;
        QCOMPARE(fields.value("subject").toString().size(), 997);
        QVERIFY(fields.value("subject").toString().isValidUtf16());
        const auto body = fields.value("plainBody").toString();
        QVERIFY(body.size() < 1024 * 1024);
        QVERIFY(body.endsWith("[Quoted message shortened]"));
        source.plainBody = QString(1, QChar::Null);
        QVERIFY(!build("reply", source, identities).error.isEmpty());
        source.plainBody = "hello";
        source.subject = "subject\nBcc: hidden@example.test";
        QVERIFY(!build("forward", source, identities).error.isEmpty());
        QVERIFY(!build("send", original(), identities).error.isEmpty());
    }

    void neverSilentlyDropRecipientsForLength()
    {
        auto source = original();
        source.replyTo = {QString(4096, u'x') + u" <test@example.test>"_s};
        QCOMPARE(build("reply", source, identities).fields.value("to").toString(), "test@example.test");
        source.to.clear();
        for (int i = 0; i < 256; ++i)
            source.to.append(u"recipient"_s + QString::number(i) + u"@example.test"_s);
        const auto result = build("replyAll", source, identities);
        QVERIFY(!result.error.isEmpty());
        QVERIFY(result.fields.isEmpty());
    }
};

QTEST_GUILESS_MAIN(EmailReplyMessageTest)
#include "email_reply_message_test.moc"
