#pragma once

#include <QByteArrayView>
#include <QString>
#include <QStringView>

namespace HyprShelld::EmailAttachment {

inline constexpr int maxFiles = 10;
inline constexpr int maxFileBytes = 10 * 1024 * 1024;
inline constexpr int maxTotalBytes = 25 * 1024 * 1024;

[[nodiscard]] inline bool contactPart(QStringView mimeType)
{
    const auto separator = mimeType.indexOf(u';');
    const auto type = (separator < 0 ? mimeType : mimeType.left(separator)).trimmed();
    return type.compare(u"text/vcard", Qt::CaseInsensitive) == 0
        || type.compare(u"text/x-vcard", Qt::CaseInsensitive) == 0
        || type.compare(u"application/vcard", Qt::CaseInsensitive) == 0
        || type.compare(u"application/x-vcard", Qt::CaseInsensitive) == 0;
}

// This only identifies a possible card. Contactsd owns parsing and review.
[[nodiscard]] inline bool contactEnvelope(QByteArrayView data)
{
    if (data.size() > 8 * 1024 * 1024)
        return false;
    if (data.startsWith("\xef\xbb\xbf"))
        data.slice(3);
    data = data.trimmed();
    return data.size() >= 22 && data.first(11).compare("BEGIN:VCARD", Qt::CaseInsensitive) == 0
        && (data.at(11) == '\r' || data.at(11) == '\n')
        && data.last(9).compare("END:VCARD", Qt::CaseInsensitive) == 0
        && !data.contains('\0') && data.isValidUtf8();
}

[[nodiscard]] inline bool validName(QStringView name)
{
    if (name.size() > 255 || name.trimmed().isEmpty() || name == u"." || name == u".."
        || !name.isValidUtf16() || name.toUtf8().size() > 255)
        return false;
    for (const QChar ch : name) {
        if (ch == u'/' || ch == u'\\' || ch.category() == QChar::Other_Control
            || ch == QChar::LineSeparator || ch == QChar::ParagraphSeparator
            || (ch.unicode() >= 0x202a && ch.unicode() <= 0x202e)
            || (ch.unicode() >= 0x2066 && ch.unicode() <= 0x2069))
            return false;
    }
    return true;
}

} // namespace HyprShelld::EmailAttachment
