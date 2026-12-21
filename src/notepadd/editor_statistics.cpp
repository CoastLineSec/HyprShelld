#include "editor_statistics.h"
#include "text_document.h"

#include <QFutureWatcher>
#include <QtConcurrentRun>

namespace HyprShelld {
namespace {
QVariantMap counts(const TextStatistics &value)
{
    return {{"words", value.words}, {"characters", value.characters},
            {"lines", value.lines}, {"paragraphs", value.paragraphs}};
}

struct Result {
    TextStatistics total, selection;
};
} // namespace

EditorStatistics::EditorStatistics()
{
    timer_.setSingleShot(true);
    connect(&timer_, &QTimer::timeout, this, &EditorStatistics::refresh);
}

QVariantMap EditorStatistics::document() const
{
    return current_ ? counts(total_) : QVariantMap{};
}

QVariantMap EditorStatistics::selection() const
{
    return selected() && selectionCurrent_ ? counts(selection_) : QVariantMap{};
}

void EditorStatistics::setDocument(TextDocument *note)
{
    disconnect(edited_);
    note_ = note;
    start_ = end_ = 0;
    if (note)
        edited_ = connect(note, &TextDocument::textChanged, this, &EditorStatistics::invalidate);
    invalidate();
}

void EditorStatistics::invalidate()
{
    ++revision_;
    current_ = selectionCurrent_ = false;
    const int size = note_ ? note_->text().size() : 0;
    start_ = qMin(start_, size);
    end_ = qMin(end_, size);
    schedule();
}

void EditorStatistics::select(int start, int end)
{
    if (!note_ || start < 0 || end < start || end > note_->text().size())
        return;
    if (start == end)
        start = end = 0;
    if (start_ == start && end_ == end)
        return;
    start_ = start;
    end_ = end;
    selectionCurrent_ = false;
    schedule();
}

void EditorStatistics::schedule()
{
    if (!running_ && busy() && !timer_.isActive())
        timer_.start(0);
    emit changed();
}

void EditorStatistics::refresh()
{
    if (!busy())
        return;
    const auto text = note_ ? note_->text() : QString{};
    const auto measure = [text, start = start_, end = end_, cached = total_, recount = !current_] {
        Result result;
        result.total = recount ? TextStatistics::count(text) : cached;
        if (start < end)
            result.selection = end - start == text.size() ? result.total
                : TextStatistics::count(QStringView(text).sliced(start, end - start));
        return result;
    };
    // Keep at most one snapshot in flight. Moving the selection does not
    // invalidate a whole-document count that is still being calculated.
    const auto publish = [this, revision = revision_, start = start_, end = end_](const Result &result) {
        running_ = false;
        if (revision_ == revision) {
            total_ = result.total;
            current_ = true;
            if (start_ == start && end_ == end) {
                selection_ = result.selection;
                selectionCurrent_ = true;
            }
        }
        schedule();
    };
    if ((current_ ? end_ - start_ : text.size()) <= 4096) {
        publish(measure());
        return;
    }
    running_ = true;
    auto *watcher = new QFutureWatcher<Result>(this);
    connect(watcher, &QFutureWatcher<Result>::finished, this, [watcher, publish] {
        watcher->deleteLater();
        publish(watcher->result());
    });
    watcher->setFuture(QtConcurrent::run(measure));
}
} // namespace HyprShelld
