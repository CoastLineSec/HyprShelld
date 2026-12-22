#include "spelling_dictionary.h"

#include <QHash>
#include <QRegularExpression>

#include <enchant.h>

namespace HyprShelld {
namespace {

using namespace Qt::StringLiterals;

constexpr int maxFieldLength = 65536;
constexpr int maxIssues = 128;
constexpr int maxDocumentLength = 2 * 1024 * 1024;
constexpr int maxDocumentIssues = 5000;
constexpr int maxWordLength = 64;
constexpr int maxSuggestions = 5;

const QRegularExpression wordPattern(uR"(\p{L}[\p{L}\p{M}]*+(?:['’]\p{L}[\p{L}\p{M}]*+)*+)"_s);

bool validWord(const QString &word)
{
    return !word.isEmpty() && word.size() <= maxWordLength
        && wordPattern.match(word).capturedLength() == word.size();
}

QByteArray dictionaryWord(const QString &word)
{
    return word.normalized(QString::NormalizationForm_C).replace(u'’', u'\'').toUtf8();
}

QStringView boundedField(QStringView field, qsizetype limit, bool &truncated)
{
    truncated = field.size() > limit;
    if (!truncated)
        return field;
    // Stop at a token boundary so a partial address or word cannot be flagged.
    while (limit > 0 && !field[limit].isSpace() && !field[limit - 1].isSpace())
        --limit;
    return field.left(limit);
}

void collectLanguage(const char *tag, const char *, const char *, const char *, void *data)
{
    static const QRegularExpression language(uR"(\A[A-Za-z][A-Za-z0-9_-]{0,63}\z)"_s);
    const auto value = QString::fromUtf8(tag);
    if (language.match(value).hasMatch())
        static_cast<QStringList *>(data)->append(value);
}

} // namespace

SpellingDictionary::SpellingDictionary() : broker_(enchant_broker_init())
{
    if (broker_) {
        enchant_broker_list_dicts(broker_, collectLanguage, &languages_);
        languages_.removeDuplicates();
        languages_.sort();
    }
}

SpellingDictionary::~SpellingDictionary()
{
    if (dictionary_)
        enchant_broker_free_dict(broker_, dictionary_);
    if (broker_)
        enchant_broker_free(broker_);
}

bool SpellingDictionary::select(const QString &tag)
{
    if (tag == selected_)
        return true;
    if (dictionary_) {
        enchant_broker_free_dict(broker_, dictionary_);
        dictionary_ = nullptr;
        selected_.clear();
    }
    if (tag.isEmpty())
        return true;
    if (!languages_.contains(tag))
        return false;
    dictionary_ = enchant_broker_request_dict(broker_, tag.toUtf8().constData());
    if (!dictionary_)
        return false;
    selected_ = tag;
    return true;
}

QVariantList SpellingDictionary::check(const QString &text, bool &truncated, bool &failed) const
{
    truncated = false;
    failed = !dictionary_;
    if (failed)
        return {};

    const auto field = boundedField(text, maxFieldLength, truncated);
    if (!field.isValidUtf16()) {
        failed = true;
        return {};
    }

    // Skip reply lines and keep links, addresses and identifiers out of the dictionary.
    static const QRegularExpression chunks(uR"((*ANY)(?m)^\h*>\N*|(\S+))"_s,
        QRegularExpression::UseUnicodePropertiesOption);
    static const QRegularExpression identifier(uR"([@_\p{N}]|://|\p{L}\.\p{L})"_s);
    QVariantList issues;
    auto parts = chunks.globalMatchView(field);
    while (parts.hasNext()) {
        const auto part = parts.next();
        const auto chunk = part.capturedView(1);
        if (chunk.isEmpty() || identifier.matchView(chunk).hasMatch())
            continue;

        auto words = wordPattern.globalMatchView(chunk);
        while (words.hasNext()) {
            const auto match = words.next();
            if (match.capturedLength() > maxWordLength)
                continue;
            const auto word = match.captured();
            const auto bytes = dictionaryWord(word);
            const int result = enchant_dict_check(dictionary_, bytes.constData(), bytes.size());
            if (result < 0) {
                failed = true;
                return {};
            }
            if (result == 0)
                continue;
            if (issues.size() == maxIssues) {
                truncated = true;
                return issues;
            }
            // QML edits the original UTF-16 string, not the normalized UTF-8 lookup.
            issues.append(QVariantMap{{u"start"_s, int(part.capturedStart(1) + match.capturedStart())},
                                       {u"length"_s, int(word.size())}, {u"word"_s, word}});
        }
    }
    return issues;
}

QList<QPoint> SpellingDictionary::checkDocument(const QString &text, const QSet<QString> &ignored,
                                                const std::atomic_bool &cancel, bool &truncated, bool &failed) const
{
    truncated = failed = false;
    if (cancel.load(std::memory_order_relaxed))
        return {};
    const auto field = boundedField(text, maxDocumentLength, truncated);
    if (!dictionary_ || !field.isValidUtf16()) {
        failed = true;
        return {};
    }

    // Keep only views into this snapshot. Neither note text nor a previous
    // personal dictionary decision should survive a scan.
    QHash<QStringView, bool> incorrect;
    for (const auto &word : ignored)
        incorrect.insert(word, false);
    QList<QPoint> issues;
    static const QRegularExpression identifier(uR"([@_\p{N}]|://|[\p{L}\p{M}]\.\p{L}|(?i:mailto|data):)"_s);
    for (qsizetype offset = 0; offset < field.size();) {
        if (cancel.load(std::memory_order_relaxed))
            return {};
        if (field[offset].isSpace()) {
            ++offset;
            continue;
        }
        const auto start = offset;
        while (offset < field.size() && !field[offset].isSpace())
            ++offset;
        // Reject an entire link or address before splitting it into words.
        // A Markdown link label still contains ordinary, editable prose.
        auto chunk = field.sliced(start, offset - start);
        if (const auto hit = incorrect.constFind(chunk); hit != incorrect.cend() && !hit.value())
            continue;
        if (const auto link = chunk.indexOf(u"]("); link >= 0)
            chunk = chunk.left(link);
        if (identifier.matchView(chunk).hasMatch())
            continue;
        auto words = wordPattern.globalMatchView(chunk);
        while (words.hasNext()) {
            if (cancel.load(std::memory_order_relaxed))
                return {};
            const auto match = words.next();
            const auto word = match.capturedView();
            if (word.size() > maxWordLength)
                continue;
            const auto known = incorrect.constFind(word);
            if (known == incorrect.cend()) {
                const auto bytes = dictionaryWord(word.toString());
                const int result = enchant_dict_check(dictionary_, bytes.constData(), bytes.size());
                if (result < 0) {
                    failed = true;
                    return {};
                }
                if (incorrect.size() < 16384)
                    incorrect.insert(word, result != 0);
                if (!result)
                    continue;
            } else if (!known.value()) {
                continue;
            }
            if (issues.size() == maxDocumentIssues) {
                truncated = true;
                return issues;
            }
            issues.append(QPoint(start + match.capturedStart(), start + match.capturedEnd()));
        }
    }
    return issues;
}

QStringList SpellingDictionary::suggestions(const QString &word) const
{
    if (!dictionary_ || !validWord(word))
        return {};
    const auto bytes = dictionaryWord(word);
    size_t count = 0;
    auto list = enchant_dict_suggest(dictionary_, bytes.constData(), bytes.size(), &count);
    if (!list)
        return {};

    static const QRegularExpression allowed(uR"(\A\p{L}[\p{L}\p{M}]*(?:[ '’-]\p{L}[\p{L}\p{M}]*)*\z)"_s);
    QStringList result;
    for (size_t i = 0; i < count && result.size() < maxSuggestions; ++i) {
        const auto candidate = QString::fromUtf8(list[i]);
        if (candidate.size() <= maxWordLength && candidate != word
            && allowed.match(candidate).hasMatch() && !result.contains(candidate))
            result.append(candidate);
    }
    enchant_dict_free_string_list(dictionary_, list);
    return result;
}

bool SpellingDictionary::add(const QString &word)
{
    if (!dictionary_ || !validWord(word))
        return false;
    const auto bytes = dictionaryWord(word);
    enchant_dict_add(dictionary_, bytes.constData(), bytes.size());

    // Enchant can accept a word for this session even when writing the personal
    // word list failed. Reopen it to confirm that the addition persisted.
    enchant_broker_free_dict(broker_, dictionary_);
    dictionary_ = enchant_broker_request_dict(broker_, selected_.toUtf8().constData());
    if (!dictionary_) {
        selected_.clear();
        return false;
    }
    return enchant_dict_is_added(dictionary_, bytes.constData(), bytes.size()) == 1;
}

} // namespace HyprShelld
