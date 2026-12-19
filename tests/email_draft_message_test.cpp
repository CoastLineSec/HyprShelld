#include "email/draft_message.h"
#include "email_attachment.h"

#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>

using namespace HyprShelld;
using namespace Qt::StringLiterals;

namespace {

QVariantMap draft()
{
    return {{u"subject"_s, u"Weekend"_s}, {u"plainBody"_s, u"First line\nSecond line"_s},
            {u"to"_s, QString{}}, {u"cc"_s, QString{}}};
}

QVariantMap file(const QString &name, const QByteArray &bytes)
{
    return {{u"id"_s, u"internal-only"_s}, {u"name"_s, name}, {u"data"_s, bytes}};
}

void reopen(const QString &name, const QVariantMap &fields, const QVariantList &files = {})
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto message = DraftMessage::encode(fields, files);
    QVERIFY(message);
    QFile output(directory.filePath(name + u".eml"_s));
    QVERIFY(output.open(QFile::WriteOnly));
    QCOMPARE(output.write(*message), message->size());
    output.close();

    QProcess reader;
    reader.start(QStringLiteral(HYPRSHELLD_DRAFT_PYTHON),
                 {u"-I"_s, QStringLiteral(HYPRSHELLD_DRAFT_REOPEN), output.fileName()});
    QVERIFY(reader.waitForFinished(10000));
    QCOMPARE(reader.exitStatus(), QProcess::NormalExit);
    QVERIFY2(reader.exitCode() == 0, reader.readAllStandardError().constData());
}

} // namespace

class EmailDraftMessageTest final : public QObject {
    Q_OBJECT

private slots:
    void roundTrip();
    void formattedReply();
    void rejectsPrivateAndInvalidInput();
    void replyThread();
    void maximumSize();
};

void EmailDraftMessageTest::roundTrip()
{
    auto fields = draft();
    reopen(u"plain"_s, fields);
    fields[u"to"_s] = u"\"Brooks, Théo\" <theo@example.test>, sam@example.test"_s;
    fields[u"cc"_s] = u"李明 <lee@example.test>"_s;
    fields[u"subject"_s] = u"Trip 🧳 Привет "_s.repeated(45);
    fields[u"plainBody"_s] = u"One\rTwo\r\n\n☕\t<text>\nBcc: body text"_s;
    const auto name = u"旅の写真 🏔️"_s.repeated(10) + u".jpg"_s;
    reopen(u"mixed"_s, fields, {file(name, QByteArray("a\0b\xff", 4)), file(name, {}),
        file(u"Report \"final\" 50%;.txt"_s, QByteArray(1024, 'x'))});

    fields = draft();
    fields[u"to"_s] = u"Alice <alice@example.test>,"_s.repeated(100) + u"last@example.test"_s;
    fields[u"subject"_s] = QString(998, u'A');
    fields[u"plainBody"_s] = QString{};
    reopen(u"long"_s, fields, {file(u"empty"_s, {})});
}

void EmailDraftMessageTest::formattedReply()
{
    auto fields = draft();
    fields[u"inReplyTo"_s] = u"<parent@example.test>"_s;
    fields[u"references"_s] = u"<parent@example.test>"_s;
    fields[u"formatting"_s] = u"[[0,5,5]]"_s;
    const auto encoded = DraftMessage::encode(fields, {});
    QVERIFY(encoded);
    QVERIFY(encoded->contains("In-Reply-To: <parent@example.test>\r\n"));
    QVERIFY(encoded->contains("Content-Type: multipart/alternative;"));
    fields[u"bcc"_s] = u"private@example.test"_s;
    QVERIFY(!DraftMessage::encode(fields, {}));
    fields.remove(u"bcc"_s);
    fields[u"formatting"_s] = u"<script>"_s;
    QVERIFY(!DraftMessage::encode(fields, {}));
    fields[u"formatting"_s] = 0;
    QVERIFY(!DraftMessage::encode(fields, {}));
}

void EmailDraftMessageTest::rejectsPrivateAndInvalidInput()
{
    auto fields = draft();
    fields[u"bcc"_s] = u"private@example.test"_s;
    QVERIFY(!DraftMessage::encode(fields, {}));
    for (const auto &key : {u"to"_s, u"cc"_s, u"subject"_s}) {
        fields = draft();
        fields[key] = u"person@example.test\r\nBcc: hidden@example.test"_s;
        QVERIFY(!DraftMessage::encode(fields, {}));
        fields[key] = QString(4097, u'x');
        QVERIFY(!DraftMessage::encode(fields, {}));
    }
    QVERIFY(!DraftMessage::encode(draft(), {file(u"cover\nBcc: hidden"_s, {})}));
    QVERIFY(!DraftMessage::encode(draft(), {QVariantMap{{u"id"_s, u"missing"_s}}}));
    QVERIFY(!DraftMessage::encode(draft(), {file(u"big"_s, QByteArray(EmailAttachment::maxFileBytes + 1, 'a'))}));
}

void EmailDraftMessageTest::replyThread()
{
    auto fields = draft();
    fields[u"inReplyTo"_s] = u"<parent@example.test>"_s;
    QVERIFY(!DraftMessage::encode(fields, {}));
    fields[u"references"_s] = u"<root@example.test> <intermediate-message@example.test> <parent@example.test>"_s;
    const auto bytes = DraftMessage::encode(fields, {});
    QVERIFY(bytes);
    QVERIFY(bytes->contains("In-Reply-To: <parent@example.test>\r\n"));
    QVERIFY(bytes->contains("References: <root@example.test> <intermediate-message@example.test>\r\n <parent@example.test>\r\n"));
    fields[u"references"_s] = u"<root@example.test>\r\nBcc: secret@example.test <parent@example.test>"_s;
    QVERIFY(!DraftMessage::encode(fields, {}));
    fields[u"references"_s] = u"<other@example.test>"_s;
    QVERIFY(!DraftMessage::encode(fields, {}));
}

void EmailDraftMessageTest::maximumSize()
{
    auto fields = draft();
    fields[u"plainBody"_s] = QString(1024 * 1024, u'旅');
    const auto fileA = file(u"first"_s, QByteArray(EmailAttachment::maxFileBytes, 'x'));
    const auto fileB = file(u"last"_s, QByteArray(5 * 1024 * 1024, 'y'));
    const auto message = DraftMessage::encode(fields, {fileA, fileA, fileB});
    QVERIFY(message);
    QVERIFY(message->size() > EmailAttachment::maxTotalBytes);
    QVERIFY(message->size() <= DraftMessage::maxBytes);
    QVERIFY(!DraftMessage::encode(fields, {fileA, fileA, fileA}));
}

QTEST_GUILESS_MAIN(EmailDraftMessageTest)
#include "email_draft_message_test.moc"
