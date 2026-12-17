#include "draft_message.h"
#include "email_attachment.h"
#include "email_thread.h"

#include <QDateTime>
#include <QUuid>

#include <algorithm>

namespace HyprShelld::DraftMessage {
namespace {

using namespace Qt::StringLiterals;

bool validText(const QVariant &value, qsizetype limit, bool body = false)
{
    if (value.metaType().id() != QMetaType::QString)
        return false;
    const auto text = value.toString();
    if (text.size() > limit || !text.isValidUtf16())
        return false;
    for (const auto ch : text) {
        if (body && (ch == u'\t' || ch == u'\n' || ch == u'\r'))
            continue;
        if (ch.category() == QChar::Other_Control
            || (!body && (ch == QChar::LineSeparator || ch == QChar::ParagraphSeparator)))
            return false;
    }
    return true;
}

// Keep every encoded word independently decodable, even at a fold.
QByteArray takeUtf8(QByteArrayView &bytes, qsizetype limit)
{
    auto count = qMin(bytes.size(), limit);
    while (count < bytes.size() && (bytes[count] & 0xc0) == 0x80)
        --count;
    const auto chunk = bytes.first(count).toByteArray();
    bytes = bytes.sliced(count);
    return chunk;
}

void appendWords(QByteArray &message, QByteArrayView text)
{
    while (!text.isEmpty()) {
        message += "=?UTF-8?B?";
        message += takeUtf8(text, 42).toBase64();
        message += "?=";
        if (!text.isEmpty())
            message += "\r\n ";
    }
}

bool appendRecipients(QByteArray &message, QByteArrayView header, QStringView recipients)
{
    if (recipients.isEmpty())
        return true;
    message += header;
    bool quoted = false;
    qsizetype start = 0;
    qsizetype angle = -1;
    for (qsizetype i = 0; i <= recipients.size(); ++i) {
        if (i < recipients.size()) {
            const auto ch = recipients[i];
            if (quoted && ch == u'\\') {
                if (++i == recipients.size())
                    return false;
                continue;
            }
            if (ch == u'"')
                quoted = !quoted;
            if (!quoted && ch == u'<')
                angle = i;
            if (quoted || ch != u',')
                continue;
        }
        if (quoted)
            return false;
        auto address = recipients.sliced(start, i - start).trimmed();
        if (angle >= 0) {
            if (!address.endsWith(u'>'))
                return false;
            const auto name = recipients.sliced(start, angle - start).trimmed();
            if (!name.isEmpty()) {
                QString display;
                if (name.startsWith(u'"') && name.endsWith(u'"')) {
                    for (qsizetype j = 1; j < name.size() - 1; ++j) {
                        if (name[j] == u'\\')
                            ++j;
                        display += name[j];
                    }
                } else {
                    display = name.toString();
                }
                appendWords(message, display.toUtf8());
                message += "\r\n ";
            }
            address = recipients.sliced(angle, i - angle).trimmed();
        }
        if (!address.contains(u'@') || address.size() > 256)
            return false;
        message += address.toUtf8();
        if (i < recipients.size())
            message += ",\r\n ";
        start = i + 1;
        angle = -1;
    }
    message += "\r\n";
    return true;
}

void appendFilename(QByteArray &message, const QString &name)
{
    const auto utf8 = name.toUtf8();
    QByteArrayView rest(utf8);
    int part = 0;
    while (!rest.isEmpty()) {
        const auto bytes = takeUtf8(rest, 18);
        message += ";\r\n filename*";
        if (part || !rest.isEmpty()) {
            message += QByteArray::number(part);
            message += '*';
        }
        message += part++ ? "=" : "=UTF-8''";
        message += bytes.toPercentEncoding();
    }
    message += "\r\n";
}

void appendPayload(QByteArray &message, const QByteArray &bytes)
{
    message += "Content-Transfer-Encoding: base64\r\n\r\n";
    const auto base64 = bytes.toBase64();
    for (qsizetype i = 0; i < base64.size(); i += 76) {
        message.append(base64.constData() + i, qMin<qsizetype>(76, base64.size() - i));
        message += "\r\n";
    }
    if (base64.isEmpty())
        message += "\r\n";
}

} // namespace

std::optional<QByteArray> encode(const QVariantMap &fields, const QVariantList &files)
{
    const auto to = fields.value(u"to"_s);
    const auto cc = fields.value(u"cc"_s);
    const auto subject = fields.value(u"subject"_s);
    const auto body = fields.value(u"plainBody"_s);
    const QVariantMap thread{{u"inReplyTo"_s, fields.value(u"inReplyTo"_s)},
                             {u"references"_s, fields.value(u"references"_s)}};
    if ((fields.size() != 4 && (fields.size() != 6 || !EmailThread::validFields(thread)))
        || !validText(to, 4096) || !validText(cc, 4096)
        || !validText(subject, 998) || !validText(body, 1024 * 1024, true)
        || files.size() > EmailAttachment::maxFiles)
        return std::nullopt;

    QByteArray message = "X-Unsent: 1\r\nDate: ";
    message += QDateTime::currentDateTimeUtc().toString(Qt::RFC2822Date).toLatin1();
    message += "\r\n";
    if (!appendRecipients(message, "To: ", to.toString()) || !appendRecipients(message, "Cc: ", cc.toString()))
        return std::nullopt;
    if (fields.size() == 6) {
        const auto appendIds = [&message](QByteArrayView name, const QString &ids) {
            message.append(name);
            qsizetype length = name.size();
            for (const auto &id : ids.split(u' ')) {
                if (length + 1 + id.size() > 78) {
                    message += "\r\n";
                    length = 0;
                }
                message += ' ' + id.toLatin1();
                length += 1 + id.size();
            }
            message += "\r\n";
        };
        appendIds("In-Reply-To:", fields.value(u"inReplyTo"_s).toString());
        appendIds("References:", fields.value(u"references"_s).toString());
    }
    message += "Subject: ";
    const auto title = subject.toString().toUtf8();
    if (title.size() <= 68 && title == title.trimmed()
        && !title.contains("=?") && std::all_of(title.begin(), title.end(), [](uchar ch) { return ch < 128; }))
        message += title;
    else
        appendWords(message, title);
    message += "\r\nMIME-Version: 1.0\r\n";
    const auto boundary = "=_email_"_ba + QUuid::createUuid().toByteArray(QUuid::WithoutBraces);
    if (!files.isEmpty()) {
        message += "Content-Type: multipart/mixed;\r\n boundary=\"" + boundary + "\"\r\n\r\n";
        message += "--" + boundary + "\r\n";
    }
    message += "Content-Type: text/plain; charset=UTF-8\r\n";
    auto text = body.toString();
    text.replace(u"\r\n"_s, u"\n"_s).replace(u'\r', u'\n').replace(u"\n"_s, u"\r\n"_s);
    appendPayload(message, text.toUtf8());

    int remaining = EmailAttachment::maxTotalBytes;
    for (const auto &file : files) {
        const auto item = file.toMap();
        const auto name = item.value(u"name"_s);
        const auto data = item.value(u"data"_s);
        if (name.metaType().id() != QMetaType::QString || !EmailAttachment::validName(name.toString())
            || data.metaType().id() != QMetaType::QByteArray)
            return std::nullopt;
        const auto bytes = data.toByteArray();
        if (bytes.size() > EmailAttachment::maxFileBytes || bytes.size() > remaining)
            return std::nullopt;
        remaining -= bytes.size();
        message += "--" + boundary + "\r\nContent-Type: application/octet-stream\r\n";
        message += "Content-Disposition: attachment";
        appendFilename(message, name.toString());
        appendPayload(message, bytes);
    }
    if (!files.isEmpty())
        message += "--" + boundary + "--\r\n";
    if (message.size() > maxBytes)
        return std::nullopt;
    return message;
}

} // namespace HyprShelld::DraftMessage
