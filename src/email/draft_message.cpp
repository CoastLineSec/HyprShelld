#include "draft_message.h"
#include "email_attachment.h"
#include "email_thread.h"

#include <QDateTime>
#include <QUuid>

namespace HyprShelld::DraftMessage {

std::optional<QByteArray> encode(const QVariantMap &fields, const QVariantList &files)
{
    using namespace Qt::StringLiterals;
    const auto to = fields.value(u"to"_s);
    const auto cc = fields.value(u"cc"_s);
    const auto subject = fields.value(u"subject"_s);
    const auto body = fields.value(u"plainBody"_s);
    const auto formatting = fields.value(u"formatting"_s, QString{});
    const auto fieldCount = fields.size() - fields.contains(u"formatting"_s);
    const QVariantMap thread{{u"inReplyTo"_s, fields.value(u"inReplyTo"_s)},
                             {u"references"_s, fields.value(u"references"_s)}};
    if ((fieldCount != 4 && (fieldCount != 6 || !EmailThread::validFields(thread)))
        || formatting.typeId() != QMetaType::QString
        || to.typeId() != QMetaType::QString || cc.typeId() != QMetaType::QString
        || subject.typeId() != QMetaType::QString || body.typeId() != QMetaType::QString
        || files.size() > EmailAttachment::maxFiles)
        return std::nullopt;

    EmailMime::Content content{.to = to.toString(), .cc = cc.toString(),
        .subject = subject.toString(), .plainBody = body.toString(),
        .inReplyTo = thread.value(u"inReplyTo"_s).toString(), .references = thread.value(u"references"_s).toString(),
        .formatting = formatting.toString()};
    for (const auto &file : files) {
        const auto item = file.toMap();
        const auto name = item.value(u"name"_s);
        const auto data = item.value(u"data"_s);
        if (name.typeId() != QMetaType::QString || data.typeId() != QMetaType::QByteArray)
            return std::nullopt;
        content.attachments.append({name.toString(), data.toByteArray()});
    }

    QByteArray message = "X-Unsent: 1\r\nDate: ";
    message += QDateTime::currentDateTimeUtc().toString(Qt::RFC2822Date).toLatin1();
    message += "\r\n";
    const auto boundary = "=_email_"_ba + QUuid::createUuid().toByteArray(QUuid::WithoutBraces);
    if (!EmailMime::appendContent(message, content, boundary))
        return std::nullopt;
    return message;
}

} // namespace HyprShelld::DraftMessage
