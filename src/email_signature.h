#pragma once

#include <QVariantMap>

namespace HyprShelld::EmailSignature {

inline constexpr int maxLength = 4096;
inline constexpr QStringView separator = u"\n\n-- \n";

inline bool validText(QStringView text)
{
    if (text.size() > maxLength || !text.isValidUtf16()
        || (!text.isEmpty() && text.trimmed().isEmpty()))
        return false;
    for (const auto ch : text) {
        if ((ch.category() == QChar::Other_Control && ch != u'\n' && ch != u'\t')
            || ch == QChar::LineSeparator || ch == QChar::ParagraphSeparator)
            return false;
    }
    return true;
}

inline bool valid(const QVariantMap &signature)
{
    using namespace Qt::StringLiterals;
    const auto text = signature.value(u"text"_s);
    const auto placement = signature.value(u"placement"_s);
    return signature.size() == 4 && text.typeId() == QMetaType::QString && validText(text.toString())
        && signature.value(u"newMessages"_s).typeId() == QMetaType::Bool
        && signature.value(u"replies"_s).typeId() == QMetaType::Bool
        && placement.typeId() == QMetaType::QString
        && (placement == u"beforeQuote"_s || placement == u"afterQuote"_s);
}

// Only the range of an intact, editor-inserted block is tracked. Its text is
// part of the plain body, and the quoted history starts in the unsigned body.
inline bool validRange(const QVariantMap &range, const QString &body)
{
    using namespace Qt::StringLiterals;
    const auto start = range.value(u"start"_s);
    const auto length = range.value(u"length"_s);
    const auto quote = range.value(u"quote"_s);
    if (range.size() != 3 || start.typeId() != QMetaType::Int
        || length.typeId() != QMetaType::Int || quote.typeId() != QMetaType::Int)
        return false;
    const auto first = start.toInt();
    const auto size = length.toInt();
    const auto anchor = quote.toInt();
    if (first < 0 || size <= separator.size() || size > maxLength + separator.size()
        || first > body.size() - size || anchor < -1 || anchor > body.size() - size)
        return false;
    const auto at = anchor > first ? anchor + size : anchor;
    if (at >= 0 && at < body.size() && body.at(at).isLowSurrogate())
        return false;
    const auto block = QStringView(body).sliced(first, size);
    return block.startsWith(separator) && validText(block.sliced(separator.size()));
}

} // namespace HyprShelld::EmailSignature
