#include "email_attachment.h"
#include "email_formatting.h"
#include "email_storage.h"
#include "email_rsvp.h"
#include "email_thread.h"
#include "outbound_message.h"
#include "graph_submission.h"

#include <QProcess>
#include <QTest>
#include <QUuid>

using namespace HyprShelld;
using namespace HyprShelld::Emaild;
using namespace Qt::StringLiterals;

namespace {

constexpr qint64 queuedAt = 1700000000123;

QString uuid()
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

LocalDraft savedDraft()
{
    LocalDraft draft;
    draft.draftId = uuid();
    draft.revision = 1;
    draft.to = u"Avery <avery@example.test>"_s;
    draft.bcc = u"\"Private, Reader\" <blind@example.test>"_s;
    draft.subject = u"Proof"_s;
    draft.plainBody = u"First line\nSecond line"_s;
    draft.identityId = uuid();
    draft.identityAddress = u"studio@example.test"_s;
    draft.identitySpecified = true;
    draft.attachments.emplace();
    return draft;
}

void reopen(const QString &scenario, const QByteArray &mime)
{
    QProcess reader;
    reader.start(QStringLiteral(HYPRSHELLD_OUTBOUND_PYTHON),
                 {u"-I"_s, QStringLiteral(HYPRSHELLD_OUTBOUND_REOPEN), scenario});
    QVERIFY(reader.waitForStarted());
    QCOMPARE(reader.write(mime), mime.size());
    reader.closeWriteChannel();
    QVERIFY(reader.waitForFinished(10000));
    QCOMPARE(reader.exitStatus(), QProcess::NormalExit);
    QVERIFY2(reader.exitCode() == 0, reader.readAllStandardError().constData());
}

} // namespace

class EmaildOutboundMessageTest final : public QObject {
    Q_OBJECT

private slots:
    void formattingRanges()
    {
        using namespace EmailFormatting;
        const auto body = u"Hi🌻<img>\r\n&"_s;
        QVERIFY(valid(body, {}));
        QVERIFY(render(body, {}).isEmpty());
        QCOMPARE(render(body, u"[[0,2,1],[2,2,7],[11,1,4]]"),
                 u"<b>Hi</b><b><i><u>🌻</u></i></b>&lt;img&gt;<br><u>&amp;</u>"_s);
        for (const auto &invalid : {u"[]"_s, u"[[0, 1,1]]"_s, u"[[0,1,1.0]]"_s, u"[[0,1,true]]"_s,
                                    u"[[0,1,0]]"_s, u"[[0,1,8]]"_s, u"[[0,1,1,2]]"_s, u"[[0,0,2]]"_s,
                                    u"[[-1,1,2]]"_s, u"[[0,2147483647,2]]"_s, u"[[11,2,1]]"_s,
                                    u"[[0,3,1]]"_s, u"[[3,1,1]]"_s, u"[[9,1,1]]"_s,
                                    u"[[0,2,1],[1,1,2]]"_s, u"[[0,1,1],[1,1,1]]"_s,
                                    u"[[4,2,2],[0,2,4]]"_s, u"<b>hi</b>"_s, QString(8193, u'[')})
            QVERIFY2(!valid(body, invalid), qPrintable(invalid));

        QStringList spans;
        for (int i = 0; i < 256; ++i)
            spans << u"[%1,1,1]"_s.arg(i * 2);
        const auto text = QString(513, u'a');
        QVERIFY(valid(text, u"["_s + spans.join(u',') + u']'));
        spans << u"[512,1,1]"_s;
        QVERIFY(!valid(text, u"["_s + spans.join(u',') + u']'));

        const auto limit = QString(512 * 1024 - 7, u'x');
        QVERIFY(valid(limit, u"[[0,1,1]]"));
        QVERIFY(!valid(limit + u'x', u"[[0,1,1]]"));
        QVERIFY(!valid(QString(180000, u'旅'), u"[[0,1,1]]"));
        QVERIFY(!valid(QString(110000, u'&'), u"[[0,1,1]]"));
        QVERIFY(valid(QString(1024 * 1024, u'x'), {}));
    }

    void formattedAlternatives()
    {
        auto draft = savedDraft();
        const auto id = uuid();
        const auto plain = prepareMessage(draft, id, queuedAt);
        QVERIFY(plain);
        QVERIFY(plain->mime.endsWith("MIME-Version: 1.0\r\nContent-Type: text/plain; charset=UTF-8\r\n"
                                     "Content-Transfer-Encoding: base64\r\n\r\n"_ba
                                     + "First line\r\nSecond line"_ba.toBase64() + "\r\n"));
        draft.formatting = u"[[0,99,3]]"_s;
        QVERIFY(!prepareMessage(draft, id, queuedAt));

        draft.formatting = u"[[0,5,1],[11,6,6]]"_s;
        draft.attachments->append({uuid(), u"sample.bin"_s, QByteArray(3 * 1024 * 1024, 'x')});
        draft.attachmentCount = 1;
        const auto sent = prepareMessage(draft, id, queuedAt);
        QVERIFY(sent);
        QCOMPARE(sent->files.size(), 1);
        reopen(u"styled"_s, sent->mime);
        reopen(u"detached"_s, sent->detachedMime);
        const auto upload = privateSubmissionMime(*sent, true);
        QVERIFY(upload);
        reopen(u"gmail-detached"_s, *upload);
        const auto retry = prepareMessage(draft, id, queuedAt);
        QVERIFY(retry);
        QVERIFY(retry->mime == sent->mime);
        QCOMPARE(retry->detachedMime, sent->detachedMime);
    }

    void calendarRepliesAreAlternatives()
    {
        auto draft = savedDraft();
        draft.bcc.clear();
        draft.subject = u"Meeting response"_s;
        const auto id = uuid();
        const auto uid = u"meeting-;,\\"_s + u"夏"_s.repeated(52);
        const auto stamp = QDateTime::fromMSecsSinceEpoch(queuedAt, QTimeZone::UTC);
        for (const auto &decision : {u"ACCEPTED"_s, u"TENTATIVE"_s, u"DECLINED"_s}) {
            draft.plainBody = decision;
            draft.formatting = decision == u"TENTATIVE" ? u"[[0,1,1]]"_s : QString{};
            const auto bytes = EmailRsvp::encode(uid, 17, u"avery@example.test"_s,
                                                draft.identityAddress, decision, stamp);
            QVERIFY(!bytes.isEmpty());
            QVERIFY(EmailRsvp::matches(bytes, draft.identityAddress, draft.to, {}, {}));
            const auto attachment = EmailRsvp::attachmentId(bytes);
            QVERIFY(!QUuid(attachment).isNull());
            *draft.attachments = {{attachment, EmailRsvp::fileName.toString(), bytes}};
            draft.attachmentCount = 1;
            QVERIFY(validReplyAttachments(draft));
            const auto prepared = prepareMessage(draft, id, queuedAt);
            QVERIFY(prepared);
            QVERIFY(!prepared->hasAttachments);
            QVERIFY(prepared->detachedMime.isEmpty() && prepared->files.isEmpty());
            QVERIFY(!prepared->mime.contains(attachment.toLatin1()));
            const auto upload = privateSubmissionMime(*prepared);
            QVERIFY(upload && *upload == prepared->mime);
            reopen(u"rsvp-"_s + decision, *upload);
            const auto retry = prepareMessage(draft, id, queuedAt);
            QVERIFY(retry && retry->mime == prepared->mime);
        }
    }

    void graphUsesInlineCalendarMime()
    {
        auto draft = savedDraft();
        draft.bcc.clear();
        const auto bytes = EmailRsvp::encode(u"event-23"_s, 1, u"avery@example.test"_s, draft.identityAddress,
                                            u"DECLINED"_s, QDateTime::fromMSecsSinceEpoch(queuedAt, QTimeZone::UTC));
        *draft.attachments = {{EmailRsvp::attachmentId(bytes), EmailRsvp::fileName.toString(), bytes}};
        draft.attachmentCount = 1;
        const auto message = prepareMessage(draft, uuid(), queuedAt);
        QVERIFY(message);
        QList<GraphSubmission::Request> requests;
        const auto exchange = [&](const GraphSubmission::Request &request) -> ApiMailAdapter::Response {
            requests.append(request);
            if (requests.size() == 1)
                return {201, R"({"id":"draft","changeKey":"one","isDraft":true})"};
            if (requests.size() == 2)
                return {200, R"({"id":"draft","changeKey":"one","isDraft":true,"hasAttachments":false,
                    "subject":"Proof","from":{"emailAddress":{"address":"studio@example.test"}},
                    "toRecipients":[{"emailAddress":{"address":"avery@example.test"}}]})"};
            return {202, {}};
        };
        const auto result = GraphSubmission::submit(*message, exchange, [](const QString &id) { return id == u"draft"; });
        QCOMPARE(result, SubmissionOutcome::Accepted);
        QCOMPARE(requests.size(), 3);
        QCOMPARE(requests.first().contentType, "text/plain");
        QCOMPARE(QByteArray::fromBase64(requests.first().body), message->mime);
        QVERIFY(message->mime.contains("text/calendar; method=REPLY"));
        QVERIFY(requests.last().url.path().endsWith(u"/send"));
        for (const auto &request : requests)
            QVERIFY(!request.url.path().contains(u"/attachments"));
    }

    void calendarReplyEnvelopeCannotChange()
    {
        auto draft = savedDraft();
        draft.bcc.clear();
        const auto stamp = QDateTime::fromMSecsSinceEpoch(queuedAt, QTimeZone::UTC);
        const auto bytes = EmailRsvp::encode(u"event-42"_s, 0, u"avery@example.test"_s,
                                            draft.identityAddress, u"ACCEPTED"_s, stamp);
        QVERIFY(!bytes.isEmpty());
        *draft.attachments = {{EmailRsvp::attachmentId(bytes), EmailRsvp::fileName.toString(), bytes}};
        draft.attachmentCount = 1;
        const auto refuse = [](const LocalDraft &candidate) {
            QVERIFY(!validReplyAttachments(candidate));
            QVERIFY(!prepareMessage(candidate, uuid(), queuedAt));
        };
        for (const auto field : {&LocalDraft::to, &LocalDraft::cc, &LocalDraft::bcc,
                                 &LocalDraft::identityAddress}) {
            auto other = draft;
            other.*field = u"other@example.test"_s;
            refuse(other);
        }
        auto other = draft;
        other.to += u", other@example.test";
        refuse(other);
        other = draft;
        other.attachments->append({uuid(), u"notes.txt"_s, "Extra"_ba});
        ++other.attachmentCount;
        refuse(other);
        other = draft;
        other.attachments->first().id = uuid();
        refuse(other);
        for (const auto &altered : {
                 QByteArray(bytes).replace("METHOD:REPLY", "METHOD:REQUEST"),
                 QByteArray(bytes).replace("ACCEPTED", "DELEGATED"),
                 QByteArray(bytes).replace("SEQUENCE:0", "SEQUENCE:-1"),
                 QByteArray(bytes).replace("20231114", "20231344"),
                 QByteArray(bytes).replace("END:VEVENT", "ATTENDEE:mailto:other@example.test\r\nEND:VEVENT"),
                 QByteArray(bytes).replace("END:VEVENT", "BEGIN:VALARM\r\nEND:VALARM\r\nEND:VEVENT"),
                 QByteArray(bytes).replace("UID:event-42", "UID:event-42\\nextra"),
                 QByteArray(bytes).replace("\r\n", "\n"),
                 QByteArray(5000, 'a')}) {
            other = draft;
            auto &file = other.attachments->first();
            file.data = altered;
            file.id = EmailRsvp::attachmentId(altered);
            refuse(other);
        }
        for (const auto &name : {u"invitation.ics"_s, u"hyprshelld-rsvp.ICS"_s, u"ordinary.bin"_s}) {
            other = draft;
            other.attachments->first().name = name;
            other.attachments->first().id = uuid();
            const auto ordinary = prepareMessage(other, uuid(), queuedAt);
            QVERIFY(ordinary && ordinary->hasAttachments);
            QVERIFY(ordinary->mime.contains("Content-Type: application/octet-stream"));
            QVERIFY(!ordinary->mime.contains("text/calendar"));
        }
    }

    void replyWithAttachments()
    {
        auto draft = savedDraft();
        draft.to = u"\"Brooks, Théo\" <Theo@example.test>, sam@example.test"_s;
        draft.cc = u"李明 <lee@example.test>"_s;
        draft.subject = u"Re: "_s + u"夏の写真 📷 "_s.repeated(40);
        draft.plainBody = u"One\rTwo\r\n\n☕\t<plain>\n.\nBcc: part of the body"_s;
        draft.inReplyTo = u"<parent@example.test>"_s;
        draft.references = u"<root@example.test> <long-intermediate-message@example.test> "_s + draft.inReplyTo;
        const auto name = u"旅の写真 🏔️"_s.repeated(10) + u".jpg"_s;
        *draft.attachments = {{uuid(), name, QByteArray("a\0b\xff", 4)},
                              {uuid(), name, QByteArray{}},
                              {uuid(), u"Proof \"final\" 50%;.txt"_s, QByteArray(1024, 'x')}};
        draft.attachmentCount = draft.attachments->size();
        const auto id = uuid();
        const auto message = prepareMessage(draft, id, queuedAt);
        QVERIFY(message);
        QCOMPARE(message->sender, draft.identityAddress);
        const QStringList recipients{"Theo@example.test", "sam@example.test", "lee@example.test", "blind@example.test"};
        QCOMPARE(message->recipients, recipients);
        QVERIFY(!message->requiresSmtpUtf8);
        QVERIFY(EmailThread::validId(message->messageId));
        QVERIFY(message->mime.contains(message->messageId.toLatin1()));
        for (const auto &privateId : {id, draft.draftId, draft.identityId, draft.attachments->first().id})
            QVERIFY(!message->mime.contains(privateId.toLatin1()));
        QCOMPARE(message->inReplyTo, draft.inReplyTo);
        QCOMPARE(message->references, draft.references);
        QCOMPARE(message->subject, draft.subject);
        QCOMPARE(message->blindCount, 1);
        const auto gmail = privateSubmissionMime(*message);
        QVERIFY(gmail);
        reopen(u"gmail-reply"_s, *gmail);
        reopen(u"reply"_s, message->mime);

        // Rebuilding the same queue entry must not change its date, message
        // identity, MIME boundary, envelope order or attachment bytes.
        const auto retry = prepareMessage(draft, id, queuedAt);
        QVERIFY(retry);
        QCOMPARE(retry->messageId, message->messageId);
        QCOMPARE(retry->recipients, message->recipients);
        QVERIFY(retry->mime == message->mime);
        const auto independent = prepareMessage(draft, uuid(), queuedAt);
        QVERIFY(independent);
        QVERIFY(independent->messageId != message->messageId);
    }

    void blindRecipientsStayInEnvelope()
    {
        auto draft = savedDraft();
        draft.to.clear();
        draft.bcc += u", second@example.test"_s;
        const auto blind = prepareMessage(draft, uuid(), queuedAt);
        QVERIFY(blind);
        const QStringList recipients{"blind@example.test", "second@example.test"};
        QCOMPARE(blind->recipients, recipients);
        QCOMPARE(blind->blindCount, 2);
        const auto gmail = privateSubmissionMime(*blind);
        QVERIFY(gmail);
        reopen(u"gmail-blind"_s, *gmail);
        reopen(u"blind"_s, blind->mime);

        // Even when no visible header needs UTF-8, the envelope can require it.
        draft.bcc = u"josé@example.test"_s;
        const auto hidden = prepareMessage(draft, uuid(), queuedAt);
        QVERIFY(hidden && hidden->requiresSmtpUtf8);
        QCOMPARE(hidden->recipients, QStringList{draft.bcc});
        QVERIFY(!hidden->mime.contains(draft.bcc.toUtf8()));
        draft.to = draft.bcc;
        draft.bcc.clear();
        const auto direct = prepareMessage(draft, uuid(), queuedAt);
        QVERIFY(direct && direct->requiresSmtpUtf8);
        QCOMPARE(direct->recipients, QStringList{draft.to});
        QVERIFY(direct->mime.contains(draft.to.toUtf8()));

        // SMTP measures local parts in bytes, including for blind recipients.
        draft.to.clear();
        draft.bcc = QString(32, u'é') + u"@example.test"_s;
        QVERIFY(prepareMessage(draft, uuid(), queuedAt));
        draft.bcc.prepend(u'é');
        QVERIFY(!prepareMessage(draft, uuid(), queuedAt));
    }

    void gmailCopyKeepsTheEnvelopePrivate()
    {
        auto draft = savedDraft();
        draft.bcc.clear();
        auto message = prepareMessage(draft, uuid(), queuedAt);
        QVERIFY(message);
        const auto plain = privateSubmissionMime(*message);
        QVERIFY(plain && *plain == message->mime);

        draft.bcc = u"\"Name, hidden\" <blind@example.test>, \"with,comma\"@example.test"_s;
        message = prepareMessage(draft, uuid(), queuedAt);
        QVERIFY(message);
        const auto upload = privateSubmissionMime(*message);
        QVERIFY(upload && upload->contains("\r\nBcc: blind@example.test,\r\n \"with,comma\"@example.test\r\n"));
        QVERIFY(!upload->contains("Name, hidden"));
        QVERIFY(!message->mime.contains("blind@example.test"));
        QVERIFY(!message->mime.contains("with,comma"));

        auto bad = *message;
        bad.blindCount = 4;
        QVERIFY(!privateSubmissionMime(bad));
        bad.blindCount = -1;
        QVERIFY(!privateSubmissionMime(bad));
        bad = *message;
        bad.recipients.last() = u"blind@example.test\r\nTo: outsider@example.test"_s;
        QVERIFY(!privateSubmissionMime(bad));
        bad = *message;
        bad.mime.prepend("bCC: unexpected@example.test\r\n");
        QVERIFY(!privateSubmissionMime(bad));
        bad = *message;
        bad.sender = u"another@example.test"_s;
        QVERIFY(!privateSubmissionMime(bad));
        bad = *message;
        bad.messageId = u"<other@example.test>"_s;
        QVERIFY(!privateSubmissionMime(bad));
        bad = *message;
        bad.mime.prepend("From: somebody@example.test\r\n");
        QVERIFY(!privateSubmissionMime(bad));
        bad = *message;
        bad.mime.resize(35 * 1024 * 1024, 'a');
        QVERIFY(!privateSubmissionMime(bad)); // Include the private header in the size limit.
    }

    void rejectsUnsafeAndIncompleteHeaders()
    {
        const auto draft = savedDraft();
        const auto id = uuid();
        QVERIFY(!prepareMessage(draft, u"not-a-uuid", queuedAt));
        QVERIFY(!prepareMessage(draft, id, 0));
        for (auto field : {&LocalDraft::identityAddress, &LocalDraft::to, &LocalDraft::cc,
                           &LocalDraft::bcc, &LocalDraft::subject, &LocalDraft::references, &LocalDraft::inReplyTo}) {
            auto bad = draft;
            bad.*field += u"\r\nBcc: injected@example.test"_s;
            QVERIFY(!prepareMessage(bad, id, queuedAt));
        }
        for (auto sender : {u"", u"*@example.test", u"Team <team@example.test>"}) {
            auto bad = draft;
            bad.identityAddress = QStringView(sender).toString();
            QVERIFY(!prepareMessage(bad, id, queuedAt));
        }
        auto invalid = draft;
        invalid.cc = u"AVERY@example.test"_s;
        QVERIFY(!prepareMessage(invalid, id, queuedAt));
        invalid.cc = u"blind@example.test"_s;
        QVERIFY(!prepareMessage(invalid, id, queuedAt));
        invalid.cc.clear();
        invalid.bcc = u"unfinished@"_s;
        QVERIFY(!prepareMessage(invalid, id, queuedAt));
        invalid.to.clear();
        invalid.bcc.clear();
        QVERIFY(!prepareMessage(invalid, id, queuedAt));

        auto threaded = draft;
        threaded.inReplyTo = u"<parent@example.test>"_s;
        QVERIFY(!prepareMessage(threaded, id, queuedAt));
        threaded.references = u"<other@example.test>"_s;
        QVERIFY(!prepareMessage(threaded, id, queuedAt));
        threaded.references = u"<parent@example.test> <parent@example.test>"_s;
        QVERIFY(!prepareMessage(threaded, id, queuedAt));
    }

    void rejectsMissingFilesAndExcessData()
    {
        auto draft = savedDraft();
        const auto id = uuid();
        draft.subject = QString(999, u'A');
        QVERIFY(!prepareMessage(draft, id, queuedAt));
        draft.subject.clear();
        draft.plainBody = QString(1024 * 1024 + 1, u'X');
        QVERIFY(!prepareMessage(draft, id, queuedAt));
        draft.plainBody.clear();
        draft.attachmentCount = 1;
        QVERIFY(!prepareMessage(draft, id, queuedAt));
        draft.attachments->append({uuid(), u"preview.jpg"_s, std::nullopt});
        QVERIFY(!prepareMessage(draft, id, queuedAt));
        auto &file = draft.attachments->first();
        file.data = QByteArray{};
        file.name = u"preview\r\nBcc: hidden@example.test"_s;
        QVERIFY(!prepareMessage(draft, id, queuedAt));
        file.name = u"preview.jpg"_s;
        file.data = QByteArray(EmailAttachment::maxFileBytes + 1, 'x');
        QVERIFY(!prepareMessage(draft, id, queuedAt));
        file.data->chop(1);
        for (int i = 0; i < 2; ++i)
            draft.attachments->append({uuid(), u"another.jpg"_s, QByteArray(EmailAttachment::maxFileBytes, 'y')});
        draft.attachmentCount = draft.attachments->size();
        QVERIFY(!prepareMessage(draft, id, queuedAt));
        draft.attachments->last().data->resize(EmailAttachment::maxTotalBytes - 2 * EmailAttachment::maxFileBytes);
        const auto largest = prepareMessage(draft, id, queuedAt);
        QVERIFY(largest);
        QVERIFY(largest->mime.size() > EmailAttachment::maxTotalBytes);
        draft.attachments->clear();
        for (int i = 0; i <= EmailAttachment::maxFiles; ++i)
            draft.attachments->append({uuid(), u"small.txt"_s, QByteArray{}});
        draft.attachmentCount = draft.attachments->size();
        QVERIFY(!prepareMessage(draft, id, queuedAt));
    }
};

QTEST_GUILESS_MAIN(EmaildOutboundMessageTest)
#include "emaild_outbound_message_test.moc"
