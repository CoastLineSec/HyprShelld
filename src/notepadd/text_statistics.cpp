#include "text_statistics.h"

#include <QTextBoundaryFinder>

namespace HyprShelld {
namespace {
// Qt splits Han and Hiragana at word boundaries without marking them as
// word items. Inspect the segment itself to include those scripts.
bool hasLetterOrNumber(QStringView segment)
{
    for (qsizetype i = 0; i < segment.size(); ++i) {
        char32_t ch = segment[i].unicode();
        if (QChar::isHighSurrogate(ch) && i + 1 < segment.size() && segment[i + 1].isLowSurrogate())
            ch = QChar::surrogateToUcs4(segment[i], segment[i + 1]);
        if (QChar::isLetterOrNumber(ch))
            return true;
    }
    return false;
}
} // namespace

TextStatistics TextStatistics::count(QStringView text)
{
    TextStatistics result;
    if (text.isEmpty())
        return result;

    for (QTextBoundaryFinder clusters(QTextBoundaryFinder::Grapheme, text); clusters.toNextBoundary() >= 0;)
        ++result.characters;

    QTextBoundaryFinder words(QTextBoundaryFinder::Word, text);
    qsizetype start = 0;
    while (words.toNextBoundary() >= 0) {
        const auto end = words.position();
        if (hasLetterOrNumber(text.sliced(start, end - start)))
            ++result.words;
        start = end;
    }

    bool inParagraph = false;
    result.lines = 0;
    for (const auto line : text.tokenize(u'\n')) {
        ++result.lines;
        const bool content = !line.trimmed().isEmpty();
        if (content && !inParagraph)
            ++result.paragraphs;
        inParagraph = content;
    }
    return result;
}

} // namespace HyprShelld
