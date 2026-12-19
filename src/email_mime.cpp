#include "email_mime.h"
#include "email_attachment.h"
#include "email_formatting.h"
#include "email_recipients.h"
#include "email_thread.h"

#include <algorithm>

namespace HyprShelld::EmailMime {
namespace {

using namespace Qt::StringLiterals;

bool validText(QStringView text, qsizetype limit, bool body = false)
{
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

// The mailbox parser already checked the quoted string and escapes.
// Encode its semantic display value rather than the surrounding quotes.
QString displayName(QStringView text)
{
    const auto name = text.left(text.lastIndexOf(u'<')).trimmed();
    if (!name.startsWith(u'"'))
        return name.toString();
    QString result;
    for (qsizetype i = 1; i < name.size() - 1; ++i) {
        if (name[i] == u'\\')
            ++i;
        result += name[i];
    }
    return result;
}

bool appendRecipients(QByteArray &message, QByteArrayView header, QStringView recipients)
{
    if (recipients.trimmed().isEmpty())
        return true;
    message += header;
    bool first = true;
    const auto append = [&](const EmailRecipients::Mailbox &item) {
        if (item.key.isEmpty())
            return false;
        if (!first)
            message += ",\r\n ";
        first = false;
        if (!item.text.endsWith(u'>')) {
            message += item.address.toUtf8();
            return true;
        }
        const auto name = displayName(item.text);
        if (!name.isEmpty()) {
            appendWords(message, name.toUtf8());
            message += "\r\n ";
        }
        message += '<' + item.address.toUtf8() + '>';
        return true;
    };
    if (!EmailRecipients::visitMailboxes(recipients, append))
        return false;
    message += "\r\n";
    return true;
}

void appendIds(QByteArray &message, QByteArrayView name, const QString &ids)
{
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

bool appendContent(QByteArray &message, const Content &content, const QByteArray &boundary)
{
    if (!validText(content.to, 4096) || !validText(content.cc, 4096)
        || !validText(content.subject, 998) || !validText(content.plainBody, 1024 * 1024, true)
        || !EmailThread::valid(content.inReplyTo, content.references)
        || content.attachments.size() > EmailAttachment::maxFiles
        || (!content.calendarReply.isEmpty() && !content.attachments.isEmpty()))
        return false;
    const auto html = EmailFormatting::render(content.plainBody, content.formatting);
    if (!content.formatting.isEmpty() && html.isEmpty())
        return false;
    int remaining = EmailAttachment::maxTotalBytes;
    for (const auto &file : content.attachments) {
        if (!EmailAttachment::validName(file.name) || file.data.size() > EmailAttachment::maxFileBytes
            || file.data.size() > remaining)
            return false;
        remaining -= file.data.size();
    }

    if (!appendRecipients(message, "To: ", content.to) || !appendRecipients(message, "Cc: ", content.cc))
        return false;
    if (!content.inReplyTo.isEmpty()) {
        appendIds(message, "In-Reply-To:", content.inReplyTo);
        appendIds(message, "References:", content.references);
    }
    message += "Subject: ";
    const auto title = content.subject.toUtf8();
    if (title.size() <= 68 && title == title.trimmed()
        && !title.contains("=?") && std::all_of(title.begin(), title.end(), [](uchar ch) { return ch < 128; }))
        message += title;
    else
        appendWords(message, title);
    message += "\r\nMIME-Version: 1.0\r\n";
    if (!content.attachments.isEmpty()) {
        message += "Content-Type: multipart/mixed;\r\n boundary=\"" + boundary + "\"\r\n\r\n";
        message += "--" + boundary + "\r\n";
    }
    QByteArray alternative;
    if (!html.isEmpty() || !content.calendarReply.isEmpty()) {
        alternative = "alt_" + boundary;
        message += "Content-Type: multipart/alternative;\r\n boundary=\"" + alternative + "\"\r\n\r\n";
        message += "--" + alternative + "\r\n";
    }
    message += "Content-Type: text/plain; charset=UTF-8\r\n";
    auto text = content.plainBody;
    text.replace(u"\r\n"_s, u"\n"_s).replace(u'\r', u'\n').replace(u"\n"_s, u"\r\n"_s);
    appendPayload(message, text.toUtf8());
    if (!html.isEmpty()) {
        message += "--" + alternative + "\r\nContent-Type: text/html; charset=UTF-8\r\n";
        appendPayload(message, html.toUtf8());
    }
    if (!content.calendarReply.isEmpty()) {
        message += "--" + alternative + "\r\nContent-Type: text/calendar; method=REPLY; charset=UTF-8;\r\n"
                                       " component=VEVENT\r\nContent-Disposition: inline\r\n";
        appendPayload(message, content.calendarReply);
    }
    if (!alternative.isEmpty())
        message += "--" + alternative + "--\r\n";

    for (const auto &file : content.attachments) {
        message += "--" + boundary + "\r\nContent-Type: ";
        message += file.name.endsWith(u".vcf", Qt::CaseInsensitive) && EmailAttachment::contactEnvelope(file.data)
            ? "text/vcard; charset=UTF-8\r\n" : "application/octet-stream\r\n";
        message += "Content-Disposition: attachment";
        appendFilename(message, file.name);
        appendPayload(message, file.data);
    }
    if (!content.attachments.isEmpty())
        message += "--" + boundary + "--\r\n";
    return message.size() <= maxBytes;
}

} // namespace HyprShelld::EmailMime
