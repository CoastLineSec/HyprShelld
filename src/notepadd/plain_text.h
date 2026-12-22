#pragma once

#include <QString>

namespace HyprShelld {

// QTextDocument uses these noncharacters as frame boundaries. Loading them
// as editor text silently changes them to paragraph breaks.
inline bool frameMarker(QChar ch)
{
    return ch == QChar(0xfdd0) || ch == QChar(0xfdd1);
}

inline bool plainText(const QString &text)
{
    if (!text.isValidUtf16())
        return false;
    for (const auto ch : text) {
        if (frameMarker(ch) || ch == QChar::ParagraphSeparator
            || (ch.category() == QChar::Other_Control && ch != u'\n' && ch != u'\t'))
            return false;
    }
    return true;
}

} // namespace HyprShelld
