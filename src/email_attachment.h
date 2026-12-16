#pragma once

#include <QString>
#include <QStringView>

namespace HyprShelld::EmailAttachment {

inline constexpr int maxFiles = 10;
inline constexpr int maxFileBytes = 10 * 1024 * 1024;
inline constexpr int maxTotalBytes = 25 * 1024 * 1024;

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
