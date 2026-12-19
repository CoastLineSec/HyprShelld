#include "message_import.h"
#include "email_html.h"
#include "draft_message.h"
#include "email_attachment.h"

#include <QCoreApplication>
#include <QStringConverter>

#ifdef signals
#undef signals
#endif
#include <camel/camel.h>

#include <algorithm>
#include <memory>
#include <optional>

namespace HyprShelld::MessageImport {
namespace {

using namespace Qt::StringLiterals;

constexpr qsizetype maxHeaders = 128 * 1024;
constexpr qsizetype maxBody = 1024 * 1024;

QString tr(const char *text)
{
    return QCoreApplication::translate("MessageImport", text);
}

using Headers = QHash<QByteArray, QByteArray>;

// Bound each header block before asking Camel to decode encoded words or MIME
// parameters. Unknown fields (including Bcc) never enter the preview.
bool readHeaders(QByteArrayView &part, Headers &headers)
{
    qsizetype consumed = 0;
    QByteArray key;
    while (!part.isEmpty() && consumed < maxHeaders) {
        const auto end = part.first(qMin(part.size(), maxHeaders - consumed)).indexOf('\n');
        if (end < 0)
            return false;
        auto line = part.first(end);
        part.slice(end + 1);
        consumed += end + 1;
        if (line.endsWith('\r'))
            line.chop(1);
        if (line.isEmpty())
            return !key.isEmpty();
        if (line.contains('\0') || line.contains('\r'))
            return false;
        if (line.startsWith(' ') || line.startsWith('\t')) {
            if (key.isEmpty())
                return false;
            if (headers.contains(key))
                headers[key] += line;
            continue;
        }
        const auto colon = line.indexOf(':');
        if (colon <= 0 || !std::all_of(line.begin(), line.begin() + colon,
                                      [](uchar c) { return c > 32 && c < 127; }))
            return false;
        key = line.first(colon).toByteArray().toLower();
        if (key == "to" || key == "cc" || key == "subject" || key == "from"
            || key == "content-type" || key == "content-disposition" || key == "content-transfer-encoding") {
            if (headers.contains(key))
                return false;
            headers.insert(key, line.sliced(colon + 1).trimmed().toByteArray());
        }
    }
    return false;
}

// An initial U+FEFF can be literal text in a draft.
constexpr auto textFlags = QStringConverter::Flag::Stateless | QStringConverter::Flag::ConvertInitialBom;

QString utf8(const char *value)
{
    if (!value)
        return {};
    QStringDecoder decoder(QStringDecoder::Utf8, textFlags);
    return decoder.decode(QByteArrayView(value));
}

QString decodeWords(const QByteArray &value)
{
    const std::unique_ptr<char, decltype(&g_free)> decoded(
        camel_header_decode_string(value.constData(), "UTF-8"), g_free);
    return utf8(decoded.get());
}

// Decode display names separately from addresses. An encoded comma in a name
// must never create a second recipient. Preserve quoted mailbox local parts.
std::optional<QString> addresses(QByteArray value)
{
    value.replace('\t', ' ');
    if (!value.isValidUtf8())
        return std::nullopt;
    const QByteArrayView input(value);
    QStringList result;
    QStringList compact;
    qsizetype begin = 0;
    qsizetype angle = -1;
    bool quoted = false;
    for (qsizetype i = 0; i <= input.size(); ++i) {
        if (i < input.size()) {
            const char c = input[i];
            if (quoted && c == '\\') {
                if (++i == input.size())
                    return std::nullopt;
                continue;
            }
            if (c == '"')
                quoted = !quoted;
            if (!quoted && c == '<')
                angle = i;
            if (quoted || c != ',')
                continue;
        }
        if (quoted)
            return std::nullopt;
        const auto token = input.sliced(begin, i - begin).trimmed();
        if (angle >= 0 && token.contains("=?")) {
            const auto rawName = input.sliced(begin, angle - begin).trimmed();
            auto name = decodeWords(rawName.toByteArray());
            if (name != name.trimmed() || name.contains(u',') || name.contains(u';')
                || name.contains(u'"') || name.contains(u'\\') || name.contains(u'<')
                || name.contains(u'>') || name.contains(u'@') || name.contains(u':')) {
                name.replace(u"\\"_s, u"\\\\"_s).replace(u"\""_s, u"\\\""_s);
                name = u'"' + name + u'"';
            }
            const auto address = QString::fromUtf8(input.sliced(angle, i - angle).trimmed());
            result += name + u' ' + address;
            compact += name + address;
        } else if (!token.isEmpty()) {
            result += QString::fromUtf8(token);
            compact += result.last();
        }
        begin = i + 1;
        angle = -1;
    }
    // The composer can use the full field limit with compact separators.
    const auto spaced = result.join(u", "_s);
    return spaced.size() <= 4096 ? spaced : compact.join(u',');
}

bool validText(QStringView text, qsizetype limit, bool body = false)
{
    if (text.size() > limit)
        return false;
    for (const auto ch : text) {
        if (body && (ch == u'\t' || ch == u'\n'))
            continue;
        if (ch.category() == QChar::Other_Control
            || (!body && (ch == QChar::LineSeparator || ch == QChar::ParagraphSeparator)))
            return false;
    }
    return true;
}

bool envelope(const Headers &headers, QVariantMap &fields)
{
    const auto subject = decodeWords(headers.value("subject").trimmed().replace('\t', ' '));
    if (!validText(subject, 998))
        return false;
    fields.insert(u"subject"_s, subject);
    for (const auto &key : {"to"_ba, "cc"_ba, "from"_ba}) {
        if (key == "from" && !headers.contains(key))
            continue;
        const auto list = addresses(headers.value(key));
        if (!list || !validText(*list, 4096))
            return false;
        fields.insert(QString::fromLatin1(key), *list);
    }
    return true;
}

bool unencoded(QByteArrayView encoding)
{
    return encoding.isEmpty() || encoding == "7bit" || encoding == "8bit" || encoding == "binary";
}

std::optional<QByteArray> payload(QByteArrayView bytes, QByteArrayView encoding)
{
    if (unencoded(encoding))
        return bytes.toByteArray();
    if (encoding == "base64") {
        auto encoded = bytes.toByteArray();
        encoded.erase(std::remove_if(encoded.begin(), encoded.end(), [](char c) {
            return c == '\r' || c == '\n' || c == ' ' || c == '\t';
        }), encoded.end());
        auto decoded = QByteArray::fromBase64Encoding(std::move(encoded), QByteArray::AbortOnBase64DecodingErrors);
        if (decoded)
            return std::move(decoded.decoded);
    }
    if (encoding == "quoted-printable") {
        QByteArray decoded;
        decoded.reserve(bytes.size());
        while (!bytes.isEmpty()) {
            const auto equals = bytes.indexOf('=');
            if (equals < 0) {
                decoded += bytes;
                break;
            }
            decoded += bytes.first(equals);
            bytes.slice(equals + 1);
            if (bytes.startsWith("\r\n"))
                bytes.slice(2);
            else if (bytes.startsWith('\n'))
                bytes.slice(1);
            else if (bytes.size() >= 2 && g_ascii_isxdigit(bytes[0]) && g_ascii_isxdigit(bytes[1])) {
                decoded += char(16 * g_ascii_xdigit_value(bytes[0]) + g_ascii_xdigit_value(bytes[1]));
                bytes.slice(2);
            } else {
                return std::nullopt;
            }
        }
        return decoded;
    }
    return std::nullopt;
}

struct Decoder {
    Result result;
    Emaild::CleanEmailHtml formatted;
    int parts = 0;
    qsizetype remaining = EmailAttachment::maxTotalBytes;

    QString readPart(QByteArrayView part, int depth, bool alternative = false);
    QString multipart(QByteArrayView data, const QByteArray &boundary, int depth, bool alternative);
};

// Work only on views of the original bytes. Require the closing delimiter so
// a truncated attachment cannot be silently saved as if it were complete.
QString Decoder::multipart(QByteArrayView data, const QByteArray &boundary, int depth, bool alternative)
{
    if (boundary.isEmpty() || boundary.size() > 70 || boundary.contains('\n') || boundary.contains('\r'))
        return tr("The message has an invalid multipart boundary.");
    const auto marker = "--"_ba + boundary;
    qsizetype start = -1;
    qsizetype pos = 0;
    while (pos < data.size()) {
        auto end = data.indexOf('\n', pos);
        if (end < 0)
            end = data.size();
        auto line = data.sliced(pos, end - pos);
        if (line.startsWith(marker)) {
            const auto rest = line.sliced(marker.size()).trimmed();
            if (rest.isEmpty() || rest == "--") {
                if (start >= 0) {
                    auto part = data.sliced(start, pos - start);
                    if (part.endsWith('\n'))
                        part.chop(1);
                    if (part.endsWith('\r'))
                        part.chop(1);
                    const auto error = readPart(part, depth + 1, alternative);
                    if (!error.isEmpty())
                        return error;
                }
                if (rest == "--")
                    return start < 0 ? tr("The message has no parts.") : QString{};
                start = end + 1;
            }
        }
        pos = end + 1;
    }
    return tr("The message is incomplete. Check the original .eml file.");
}

QString Decoder::readPart(QByteArrayView part, int depth, bool alternative)
{
    if (depth > 6 || ++parts > 32)
        return tr("The message has too many nested parts.");
    Headers headers;
    if (!readHeaders(part, headers) || (depth == 0 && (headers.isEmpty() || !envelope(headers, result.fields))))
        return tr("The message headers are invalid or too long.");

    const auto content = headers.value("content-type", "text/plain").trimmed();
    auto disposition = headers.value("content-disposition").trimmed();
    const auto encoding = headers.value("content-transfer-encoding").trimmed().toLower();
    if (content.size() > 4096 || disposition.size() > 4096 || content.contains("%00") || disposition.contains("%00"))
        return tr("The message contains invalid file information.");
    const std::unique_ptr<CamelContentType, decltype(&camel_content_type_unref)> type(
        camel_content_type_decode(content.constData()), camel_content_type_unref);
    if (!type || !type->type || !type->subtype)
        return tr("The message has an invalid content type.");
    // Camel also decodes encoded words in already percent-decoded parameters.
    // Protect a literal "=?..." at the start of a UTF-8 filename from that
    // second pass. The first segment may be numbered on longer names.
    const bool protectName = disposition.startsWith("attachment; filename*=UTF-8''%3D%3F")
        || disposition.startsWith("attachment; filename*0*=UTF-8''%3D%3F");
    if (protectName)
        disposition.insert(disposition.indexOf('%'), '_');
    const std::unique_ptr<CamelContentDisposition, decltype(&camel_content_disposition_unref)> info(
        camel_content_disposition_decode(disposition.constData()), camel_content_disposition_unref);
    const auto filename = info ? camel_header_param(info->params, "filename") : nullptr;
    const auto name = filename ? filename : camel_content_type_param(type.get(), "name");
    const bool contact = EmailAttachment::contactPart(QString::fromLatin1(content));
    const bool file = contact || name || (info && info->disposition && !g_ascii_strcasecmp(info->disposition, "attachment"));
    if (camel_content_type_is(type.get(), "multipart", "*")) {
        const bool choose = camel_content_type_is(type.get(), "multipart", "alternative");
        if (alternative || file || !unencoded(encoding)
            || (!choose && !camel_content_type_is(type.get(), "multipart", "mixed")))
            return tr("This multipart message format isn’t supported.");
        return multipart(part, camel_content_type_param(type.get(), "boundary"), depth, choose);
    }
    if (file) {
        if (protectName && (!filename || !g_str_has_prefix(filename, "_=?")))
            return tr("An attachment has an invalid filename.");
        const auto safeName = contact && (!name || !*name) ? u"contact.vcf"_s
            : utf8(protectName ? filename + 1 : name);
        if ((alternative && !contact) || !EmailAttachment::validName(safeName))
            return tr("An attachment has a missing or unsafe filename.");
        if (result.files.size() >= EmailAttachment::maxFiles)
            return tr("The message contains more than 10 attachments.");
        const auto data = payload(part, encoding);
        if (!data)
            return tr("An attachment is damaged or uses an unsupported encoding.");
        if (data->size() > EmailAttachment::maxFileBytes || data->size() > remaining)
            return tr("Attachments must fit within 10 MiB each and 25 MiB combined.");
        remaining -= data->size();
        result.files += QVariantMap{{u"name"_s, safeName}, {u"data"_s, *data}};
        if (contact && depth == 0)
            result.fields.insert(u"plainBody"_s, QString{});
        return {};
    }

    if (camel_content_type_is(type.get(), "text", "html")) {
        if (!formatted.fragment.isEmpty() || (!alternative && result.fields.contains(u"plainBody"_s)))
            return tr("Choose a message with a single body.");
        const auto charset = camel_content_type_param(type.get(), "charset");
        QStringDecoder decoder(charset ? charset : "UTF-8", textFlags);
        const auto data = payload(part, encoding);
        if (decoder.isValid() && data && data->size() <= Emaild::maximumHtmlBodyBytes) {
            const QString body = decoder.decode(*data);
            if (!decoder.hasError())
                formatted = Emaild::cleanEmailHtml(body);
        }
        result.warning = formatted.fragment.isEmpty()
            ? tr("Formatting is unavailable. Only plain text is shown.")
            : tr("Importing a draft keeps the plain text and attachments.");
        return {};
    }
    if (!camel_content_type_is(type.get(), "text", "plain") || result.fields.contains(u"plainBody"_s)
        || (!alternative && !formatted.fragment.isEmpty()))
        return tr("Choose a message with a single plain-text body.");
    const auto data = payload(part, encoding);
    if (!data || data->size() > 4 * maxBody)
        return tr("The message body is too large or uses an invalid encoding.");
    const auto charset = camel_content_type_param(type.get(), "charset");
    QStringDecoder decoder(charset ? charset : "UTF-8", textFlags);
    if (!decoder.isValid())
        return tr("This character set isn’t supported.");
    QString body = decoder.decode(*data);
    body.replace(u"\r\n"_s, u"\n"_s).replace(u'\r', u'\n');
    if (decoder.hasError() || !validText(body, maxBody, true))
        return tr("The plain text is invalid or exceeds 1,048,576 characters.");
    result.fields.insert(u"plainBody"_s, body);
    return {};
}

} // namespace

Result decode(const QByteArray &message)
{
    if (message.size() > DraftMessage::maxBytes)
        return {{}, {}, tr("Choose an .eml file of 40 MiB or less."), {}};
    Decoder decoder;
    const auto error = decoder.readPart(message, 0);
    if (!error.isEmpty())
        return {{}, {}, error, {}};
    auto &fields = decoder.result.fields;
    const auto plain = fields.value(u"plainBody"_s).toString();
    if (!decoder.formatted.plainText.isEmpty() && plain.trimmed().isEmpty())
        fields.insert(u"plainBody"_s, decoder.formatted.plainText);
    if (!fields.contains(u"plainBody"_s))
        return {{}, {}, tr("This message has no readable text."), {}};
    if (!decoder.formatted.fragment.isEmpty())
        fields.insert(u"htmlText"_s, decoder.formatted.fragment);
    const auto links = Emaild::reviewLinks(decoder.formatted.linksJson.isEmpty()
        ? Emaild::plainLinksJson(plain) : decoder.formatted.linksJson);
    if (!links.isEmpty())
        fields.insert(u"links"_s, links);
    return std::move(decoder.result);
}

} // namespace HyprShelld::MessageImport
