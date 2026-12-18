#include "mailto_link.h"
#include "email_recipients.h"

#include <QRegularExpression>
#include <QSet>
#include <QStringDecoder>

namespace HyprShelld::MailtoLink {
namespace {

using namespace Qt::StringLiterals;

constexpr qsizetype maximumBytes = 64 * 1024;

std::optional<QString> decode(QStringView encoded, bool body = false)
{
    // Split URI delimiters before decoding. '+' is literal in mailto links.
    const auto bytes = QByteArray::fromPercentEncoding(encoded.toUtf8());
    QStringDecoder decoder(QStringDecoder::Utf8,
        QStringConverter::Flag::Stateless | QStringConverter::Flag::ConvertInitialBom);
    QString text = decoder.decode(bytes);
    if (decoder.hasError())
        return std::nullopt;
    if (body)
        text.replace(u"\r\n"_s, u"\n"_s);
    // Only a plain body may contain tabs and line breaks. Reject invisible
    // direction overrides and replacement characters even inside addresses.
    static const QRegularExpression unsafe(uR"([\x00-\x08\x0b-\x1f\x7f-\x9f\p{Cf}\p{Zl}\p{Zp}\x{fffd}])"_s);
    if (unsafe.match(text).hasMatch() || (!body && (text.contains(u'\t') || text.contains(u'\n'))))
        return std::nullopt;
    return text;
}

bool validRecipients(QStringView text, QSet<QString> &seen)
{
    if (text.isEmpty())
        return true;
    return text.size() <= 4096 && EmailRecipients::visitMailboxes(text, [&](const auto &item) {
        if (item.key.isEmpty() || item.address != item.text || item.address.startsWith(u'/')
            || seen.contains(item.key))
            return false;
        seen.insert(item.key);
        return true;
    });
}

} // namespace

std::optional<QVariantMap> parse(const QString &raw)
{
    constexpr QStringView scheme = u"mailto:";
    static const QRegularExpression malformed(uR"([\x00-\x20"#<>\x7f]|%(?![0-9A-Fa-f]{2}))"_s);
    if (raw.size() > maximumBytes || !raw.isValidUtf16() || !raw.startsWith(scheme, Qt::CaseInsensitive)
        || raw.toUtf8().size() > maximumBytes || malformed.match(raw).hasMatch())
        return std::nullopt;

    const auto link = QStringView(raw).sliced(scheme.size());
    const auto question = link.indexOf(u'?');
    const auto path = question < 0 ? link : link.first(question);
    QMap<QString, QString> fields;
    if (!path.isEmpty()) {
        const auto to = decode(path);
        if (!to || path.contains(u'&'))
            return std::nullopt;
        fields.insert(u"to"_s, *to);
    }
    if (question >= 0) {
        const auto query = link.sliced(question + 1);
        if (query.count(u'&') > 3 || query.contains(u'?'))
            return std::nullopt;
        for (const auto pair : query.split(u'&')) {
            const auto equals = pair.indexOf(u'=');
            if (equals <= 0)
                return std::nullopt;
            const auto key = decode(pair.first(equals));
            if (!key)
                return std::nullopt;
            const auto name = key->toLower();
            if ((name != u"to" && name != u"cc" && name != u"subject" && name != u"body")
                || fields.contains(name))
                return std::nullopt;
            const auto value = decode(pair.sliced(equals + 1), name == u"body");
            if (!value)
                return std::nullopt;
            fields.insert(name, *value);
        }
    }

    QSet<QString> seen;
    const auto to = fields.value(u"to"_s);
    const auto cc = fields.value(u"cc"_s);
    const auto subject = fields.value(u"subject"_s);
    if (!validRecipients(to, seen) || !validRecipients(cc, seen) || subject.size() > 998)
        return std::nullopt;
    return QVariantMap{{u"to"_s, to}, {u"cc"_s, cc}, {u"subject"_s, subject},
                       {u"plainBody"_s, fields.value(u"body"_s)}};
}

} // namespace HyprShelld::MailtoLink
