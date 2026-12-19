#pragma once

#include <QJsonArray>
#include <QJsonDocument>
#include <QString>
#include <QStringView>

namespace HyprShelld::EmailFormatting {

// Positions refer to the exact UTF-16 text in the editor. A nonempty selection
// map must have a single encoding so rebuilding a queued message is stable.
[[nodiscard]] inline QString render(QStringView plainBody, QStringView formatting)
{
    using namespace Qt::StringLiterals;
    constexpr qsizetype maxHtmlBytes = 512 * 1024;
    if (formatting.isEmpty() || formatting.size() > 8192 || plainBody.isEmpty()
        || plainBody.size() > maxHtmlBytes || !plainBody.isValidUtf16())
        return {};
    const auto bytes = formatting.toUtf8();
    const auto doc = QJsonDocument::fromJson(bytes);
    const auto spans = doc.array();
    if (spans.isEmpty() || spans.size() > 256 || doc.toJson(QJsonDocument::Compact) != bytes)
        return {};
    for (const auto ch : plainBody) {
        if (ch.category() == QChar::Other_Control && ch != u'\t' && ch != u'\r' && ch != u'\n')
            return {};
    }

    const auto splitsCharacter = [&](qsizetype position) {
        return position > 0 && position < plainBody.size()
            && (plainBody[position].isLowSurrogate()
                || (plainBody[position - 1] == u'\r' && plainBody[position] == u'\n'));
    };
    QString html;
    const auto appendText = [&](QStringView text) {
        auto escaped = text.toString().toHtmlEscaped();
        escaped.replace(u"\r\n"_s, u"\n"_s).replace(u'\r', u'\n').replace(u"\n"_s, u"<br>"_s);
        html += escaped;
    };

    qsizetype cursor = 0;
    int previousMask = 0;
    for (const auto &span : spans) {
        const auto values = span.toArray();
        if (values.size() != 3)
            return {};
        const qsizetype start = values.at(0).toInt(-1);
        const qsizetype length = values.at(1).toInt(-1);
        const int mask = values.at(2).toInt(-1);
        if (start < cursor || length <= 0 || length > plainBody.size() - start
            || mask < 1 || mask > 7 || (start == cursor && mask == previousMask)
            || splitsCharacter(start) || splitsCharacter(start + length))
            return {};

        appendText(plainBody.sliced(cursor, start - cursor));
        if (mask & 1)
            html += u"<b>"_s;
        if (mask & 2)
            html += u"<i>"_s;
        if (mask & 4)
            html += u"<u>"_s;
        appendText(plainBody.sliced(start, length));
        if (mask & 4)
            html += u"</u>"_s;
        if (mask & 2)
            html += u"</i>"_s;
        if (mask & 1)
            html += u"</b>"_s;
        cursor = start + length;
        previousMask = mask;
    }
    appendText(plainBody.sliced(cursor));
    if (html.size() > maxHtmlBytes || html.toUtf8().size() > maxHtmlBytes)
        return {};
    return html;
}

[[nodiscard]] inline bool valid(QStringView plainBody, QStringView formatting)
{
    return formatting.isEmpty() || !render(plainBody, formatting).isEmpty();
}

} // namespace HyprShelld::EmailFormatting
