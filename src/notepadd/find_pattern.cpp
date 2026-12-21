#include "find_pattern.h"

#include <QCoreApplication>
#include <QDeadlineTimer>

#include <memory>

#define PCRE2_CODE_UNIT_WIDTH 16
#include <pcre2.h>

namespace HyprShelld::FindPattern {
namespace {
constexpr int maxBytes = 2 * 1024 * 1024;
constexpr int maxPattern = 8192;
constexpr int maxMatches = maxBytes + 1; // An empty match can also occur at the end.

QString tr(const char *text)
{
    return QCoreApplication::translate("FindPattern", text);
}

QString tooLarge()
{
    return tr("The replacement would exceed the 2 MiB document limit.");
}

QString invalidReplacement()
{
    return tr("Check the replacement escapes and capture numbers.");
}

struct Budget {
    const std::atomic_bool &cancel;
    QDeadlineTimer deadline{2000};
    unsigned steps = 0;

    bool stopped()
    {
        return cancel.load(std::memory_order_relaxed) || (++steps % 1024 == 0 && deadline.hasExpired());
    }

    static int check(pcre2_callout_block *, void *data)
    {
        return static_cast<Budget *>(data)->stopped() ? PCRE2_ERROR_CALLOUT : 0;
    }
};

bool wordAt(QStringView text, int offset)
{
    if (offset < 0 || offset >= text.size())
        return false;
    char32_t ch = text[offset].unicode();
    if (QChar::isHighSurrogate(ch))
        ch = QChar::surrogateToUcs4(text[offset], text[offset + 1]);
    else if (QChar::isLowSurrogate(ch))
        ch = QChar::surrogateToUcs4(text[offset - 1], text[offset]);
    return QChar::isLetterOrNumber(ch) || QChar::isMark(ch) || QChar::category(ch) == QChar::Punctuation_Connector;
}

template<class Visit>
QString scan(const Query &query, const std::atomic_bool &cancel, Visit visit)
{
    if (query.pattern.isEmpty())
        return tr("Enter a search term.");
    if (query.pattern.size() > maxPattern)
        return tr("Use a shorter search term.");
    if (query.text.size() > 2 * maxBytes)
        return tr("This document is too large to search.");
    const auto end = query.end == -1 ? int(query.text.size()) : query.end;
    if (query.start < 0 || end < query.start || end > query.text.size() || !query.text.isValidUtf16()
        || (query.start < query.text.size() && query.text.at(query.start).isLowSurrogate())
        || (end < query.text.size() && query.text.at(end).isLowSurrogate()))
        return tr("Choose a valid text range.");

    Budget budget{cancel};
    const auto limit = tr("This search is too complex. Simplify the pattern or narrow the selection.");
    const auto unavailable = tr("Could not prepare this search.");
    using Compile = std::unique_ptr<pcre2_compile_context, decltype(&pcre2_compile_context_free)>;
    using Code = std::unique_ptr<pcre2_code, decltype(&pcre2_code_free)>;
    using Context = std::unique_ptr<pcre2_match_context, decltype(&pcre2_match_context_free)>;
    using Data = std::unique_ptr<pcre2_match_data, decltype(&pcre2_match_data_free)>;
    Compile compile(pcre2_compile_context_create(nullptr), pcre2_compile_context_free);
    if (!compile || pcre2_set_parens_nest_limit(compile.get(), 128)
        || pcre2_set_max_pattern_compiled_length(compile.get(), 512 * 1024))
        return unavailable;

    uint32_t flags = PCRE2_UTF | PCRE2_AUTO_CALLOUT | (query.caseSensitive ? 0 : PCRE2_CASELESS);
    flags |= query.regex ? PCRE2_UCP | PCRE2_MULTILINE | PCRE2_NEVER_BACKSLASH_C : PCRE2_LITERAL;
    int error;
    PCRE2_SIZE offset;
    Code code(pcre2_compile(query.pattern.utf16(), query.pattern.size(), flags, &error, &offset, compile.get()),
              pcre2_code_free);
    if (!code) {
        if (!query.regex)
            return tr("Check the search term.");
        return tr("Invalid regular expression at position %1.").arg(offset + 1);
    }
    if (query.regex && query.wholeWord) {
        // Let the engine backtrack to a longer alternative (car|cart) before
        // rejecting a partial word. Patterns with start-only directives still
        // use the document boundary check below.
        const auto words = QStringLiteral(R"((?<![\p{L}\p{N}\p{M}\p{Pc}])(?:%1)(?![\p{L}\p{N}\p{M}\p{Pc}]))")
            .arg(query.pattern);
        if (auto *guarded = pcre2_compile(words.utf16(), words.size(), flags, &error, &offset, compile.get()))
            code.reset(guarded);
    }
    Context context(pcre2_match_context_create(nullptr), pcre2_match_context_free);
    Data data(pcre2_match_data_create_from_pattern(code.get(), nullptr), pcre2_match_data_free);
    if (!context || !data || pcre2_set_match_limit(context.get(), 1'000'000)
        || pcre2_set_heap_limit(context.get(), 16 * 1024) || pcre2_set_depth_limit(context.get(), 2048)
        || pcre2_set_callout(context.get(), Budget::check, &budget))
        return unavailable;

    // The full text and both selection edges were validated above. Rechecking
    // the remaining subject for every match would make dense results quadratic.
    const auto *subject = query.text.utf16() + query.start;
    const PCRE2_SIZE length = end - query.start;
    const auto groups = pcre2_get_ovector_count(data.get());
    PCRE2_SIZE cursor = 0;
    uint32_t options = 0;
    int count = 0;
    for (;;) {
        if (budget.stopped())
            return limit;
        const int status = pcre2_match(code.get(), subject, length, cursor, options | PCRE2_NO_UTF_CHECK,
                                       data.get(), context.get());
        if (status == PCRE2_ERROR_NOMATCH)
            break;
        if (status <= 0)
            return limit;
        const auto *ranges = pcre2_get_ovector_pointer(data.get());
        if (ranges[0] < cursor || ranges[0] > ranges[1] || ranges[1] > length)
            return tr("The pattern returned an invalid range.");
        const QPoint match(query.start + int(ranges[0]), query.start + int(ranges[1]));
        // Regex anchors refer to the selection, but word edges still refer to
        // the surrounding document. Never turn half a selected word into a hit.
        if (!query.wholeWord || (!wordAt(query.text, match.x() - 1) && !wordAt(query.text, match.y()))) {
            if (++count > maxMatches)
                return tr("Too many matches. Narrow the selection.");
            if (!visit(match, ranges, groups))
                break;
        } else if (ranges[0] != ranges[1]) {
            // A rejected phrase can overlap a valid one. Resume one Unicode
            // character past its start instead of skipping its full length.
            cursor = ranges[0] + 1;
            if (cursor < length && QChar::isLowSurrogate(subject[cursor]))
                ++cursor;
            options = 0;
            continue;
        }
        if (!pcre2_next_match(data.get(), &cursor, &options))
            break;
    }
    return {};
}

struct Part {
    QString text;
    int group = -1;
};

// Parse once. Captured text is appended verbatim, so a dollar sign or
// backslash in the document never introduces another substitution.
bool parse(const QString &replacement, QList<Part> &parts)
{
    QString literal;
    for (int i = 0; i < replacement.size(); ++i) {
        const auto ch = replacement.at(i);
        if (ch != u'$' && ch != u'\\') {
            literal += ch;
            continue;
        }
        if (++i == replacement.size())
            return false;
        const auto next = replacement.at(i);
        if (ch == u'\\') {
            if (next == u'n')
                literal += u'\n';
            else if (next == u't')
                literal += u'\t';
            else if (next == u'\\' || next == u'$')
                literal += next;
            else
                return false;
        } else if (next == u'$') {
            literal += u'$';
        } else {
            if (next < u'0' || next > u'9')
                return false;
            int group = next.digitValue();
            if (i + 1 < replacement.size() && replacement[i + 1] >= u'0' && replacement[i + 1] <= u'9')
                group = 10 * group + replacement.at(++i).digitValue();
            parts.append({std::move(literal), group});
            literal.clear();
        }
    }
    if (!literal.isEmpty())
        parts.append({std::move(literal)});
    return true;
}
} // namespace

Result search(const Query &query, const std::atomic_bool &cancel)
{
    Result result;
    result.error = scan(query, cancel, [&](QPoint match, const PCRE2_SIZE *, uint32_t) {
        result.matches.append(match);
        return true;
    });
    if (!result.error.isEmpty())
        result.matches.clear();
    return result;
}

Replacement replace(const Query &query, const QString &replacement, int index, const std::atomic_bool &cancel)
{
    if (index < -1)
        return {{}, tr("Choose a match.")};
    if (replacement.size() > maxBytes || (query.regex && replacement.size() > maxPattern))
        return {{}, tr("Use a shorter replacement.")};
    if (!replacement.isValidUtf16())
        return {{}, invalidReplacement()};
    for (const auto ch : replacement) {
        if (ch == QChar::ParagraphSeparator || (ch.category() == QChar::Other_Control && ch != u'\t' && ch != u'\n'))
            return {{}, invalidReplacement()};
    }
    QList<Part> parts;
    if (query.regex) {
        if (!parse(replacement, parts))
            return {{}, invalidReplacement()};
    } else {
        parts.append({replacement});
    }

    Replacement result;
    const QStringView text(query.text);
    int ordinal = 0, copied = 0;
    auto append = [&](QStringView piece) {
        if (piece.size() > maxBytes - result.text.size()) {
            result.error = tooLarge();
            return false;
        }
        result.text.append(piece);
        return true;
    };
    const auto error = scan(query, cancel, [&](QPoint match, const PCRE2_SIZE *ranges, uint32_t groups) {
        if (index >= 0 && ordinal++ != index)
            return true;
        if (!append(text.sliced(copied, match.x() - copied)))
            return false;
        for (const auto &part : std::as_const(parts)) {
            if (!append(part.text))
                return false;
            if (part.group < 0)
                continue;
            if (uint32_t(part.group) >= groups) {
                result.error = invalidReplacement();
                return false;
            }
            const auto start = ranges[2 * part.group];
            const auto end = ranges[2 * part.group + 1];
            if (start != PCRE2_UNSET && !append(text.sliced(query.start + start, end - start)))
                return false;
        }
        copied = match.y();
        result.next = result.text.size();
        ++result.count;
        return index == -1;
    });
    if (!error.isEmpty())
        return {{}, error};
    if (!result.error.isEmpty() || !append(text.sliced(copied)))
        return {{}, result.error};
    if (!result.count)
        return {{}, tr("No matching text to replace.")};
    if (result.text.toUtf8().size() > maxBytes)
        return {{}, tooLarge()};
    return result;
}
} // namespace HyprShelld::FindPattern
