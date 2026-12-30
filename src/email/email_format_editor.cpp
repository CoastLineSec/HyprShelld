#include "email_format_editor.h"

#include "email_formatting.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QTextBlock>
#include <QTextDocument>

#include <utility>

namespace HyprShelld {

EmailFormatEditor::EmailFormatEditor(QTextDocument *doc, const QString &formatting, QObject *parent)
    : QSyntaxHighlighter(parent), formatting_(formatting)
{
    if (!formatting.isEmpty()) {
        const auto rows = QJsonDocument::fromJson(formatting.toUtf8()).array();
        for (const auto &row : rows) {
            const auto fields = row.toArray();
            const int start = fields.at(0).toInt();
            spans_.append({start, start + fields.at(1).toInt(), fields.at(2).toInt()});
        }
    }
    // Adjust the ranges before QSyntaxHighlighter processes the same edit.
    connect(doc, &QTextDocument::contentsChange, this, &EmailFormatEditor::edited);
    connect(doc, &QTextDocument::undoCommandAdded, this, [this] { newCommand_ = true; });
    setDocument(doc);
    // Complete the initial layout before the composer starts tracking edits.
    // A deferred highlight can otherwise dirty an untouched recovered draft.
    rehighlight();
    checkpoint();
}

EmailFormatEditor::~EmailFormatEditor()
{
    // Removing the highlight in the base destructor can emit contentsChange
    // after the editor's ranges and undo history have been destroyed.
    if (auto *doc = document())
        disconnect(doc, nullptr, this, nullptr);
}

void EmailFormatEditor::append(QList<Span> &spans, int start, int end, int mask)
{
    if (!mask || start >= end)
        return;
    if (!spans.isEmpty() && spans.last().end == start && spans.last().mask == mask)
        spans.last().end = end;
    else
        spans.append({start, end, mask});
}

void EmailFormatEditor::update(QList<Span> spans)
{
    QJsonArray rows;
    for (const auto &span : std::as_const(spans))
        rows.append(QJsonArray{span.start, span.end - span.start, span.mask});
    const auto next = rows.isEmpty() ? QString{} :
        QString::fromLatin1(QJsonDocument(rows).toJson(QJsonDocument::Compact));
    const bool tooLong = !next.isEmpty() && !EmailFormatting::valid(document()->toPlainText(), next);
    if (formatting_ == next && overLimit_ == tooLong)
        return;
    formatting_ = next;
    overLimit_ = tooLong;
    spans_ = std::move(spans);
    emit changed();
}

int EmailFormatEditor::styles(int start, int end) const
{
    int mask = 7;
    if (start < 0 || end <= start)
        return 0;
    for (const auto &span : spans_) {
        if (span.end <= start)
            continue;
        if (span.start > start)
            return 0;
        mask &= span.mask;
        if (!mask || span.end >= end)
            return mask;
        start = span.end;
    }
    return 0;
}

bool EmailFormatEditor::toggle(int start, int end, int bit)
{
    if (!document() || start < 0 || start >= end || end >= document()->characterCount()
        || document()->characterAt(start).isLowSurrogate() || document()->characterAt(end).isLowSurrogate()
        || (bit != 0 && bit != 1 && bit != 2 && bit != 4))
        return false;
    const bool remove = styles(start, end) & bit;
    const auto apply = [remove, bit](int mask) { return !bit ? 0 : remove ? mask & ~bit : mask | bit; };
    QList<Span> next;
    int cursor = start;
    for (const auto &span : std::as_const(spans_)) {
        append(next, span.start, qMin(span.end, start), span.mask);
        append(next, cursor, qMin(span.start, end), apply(0));
        append(next, qMax(span.start, start), qMin(span.end, end), apply(span.mask));
        append(next, qMax(span.start, end), span.end, span.mask);
        cursor = qMax(cursor, span.end);
    }
    append(next, cursor, end, apply(0));
    if (next.size() > 256)
        return false;
    update(std::move(next));
    undo_.clear();
    checkpoint();
    rehighlight();
    return true;
}

void EmailFormatEditor::clear()
{
    update({});
    undo_.clear();
    rehighlight();
}

// Qt owns text undo. Keep only the corresponding range layouts, bounded
// independently of the message length. Consecutive typing can share a step.
void EmailFormatEditor::checkpoint()
{
    if (!document() || (spans_.isEmpty() && undo_.isEmpty()))
        return;
    const int steps = document()->availableUndoSteps();
    while (!undo_.isEmpty() && undo_.last().steps >= steps)
        undo_.removeLast();
    if (undo_.size() == 64)
        undo_.removeFirst();
    undo_.append({steps, document()->characterCount(), spans_});
}

void EmailFormatEditor::edited(int position, int removed, int added)
{
    if (!document() || (!removed && !added))
        return;
    const bool command = std::exchange(newCommand_, false);
    const int steps = document()->availableUndoSteps();
    if (!command && document()->isUndoRedoEnabled()) {
        for (const auto &entry : std::as_const(undo_)) {
            if (entry.steps == steps && entry.length == document()->characterCount()) {
                update(entry.spans);
                return;
            }
        }
    }
    if (spans_.isEmpty()) {
        checkpoint();
        return;
    }

    // A spelling correction inherits the styles shared by the replaced
    // selection. Typing at an outer boundary starts plain.
    const int limit = document()->characterCount() - 1;
    const int tail = position + removed;
    const int shift = added - removed;
    const int mask = removed ? styles(position, tail)
        : position > 0 ? styles(position - 1, position + 1) : 0;
    QList<Span> next;
    for (const auto &span : std::as_const(spans_))
        append(next, span.start, qMin(position, span.end), span.mask);
    append(next, position, qMin(position + added, limit), mask);
    for (const auto &span : std::as_const(spans_))
        append(next, qMax(tail, span.start) + shift, qMin(span.end + shift, limit), span.mask);
    update(std::move(next));
    checkpoint();
}

void EmailFormatEditor::highlightBlock(const QString &text)
{
    const int first = currentBlock().position();
    const int last = first + int(text.size());
    for (const auto &span : std::as_const(spans_)) {
        if (span.start >= last)
            break;
        if (span.end <= first)
            continue;
        QTextCharFormat style;
        if (span.mask & 1)
            style.setFontWeight(QFont::Bold);
        if (span.mask & 2)
            style.setFontItalic(true);
        if (span.mask & 4)
            style.setFontUnderline(true);
        const auto start = qMax(first, span.start);
        setFormat(start - first, qMin(last, span.end) - start, style);
    }
}

} // namespace HyprShelld
