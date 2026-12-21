#include "editor_find.h"

#include "code_highlighter.h"
#include "editor_tabs.h"
#include "scratch_pad.h"

#include <QFutureWatcher>
#include <QQuickTextDocument>
#include <QScopedValueRollback>
#include <QTextDocument>
#include <QtConcurrentRun>

#include <algorithm>

namespace HyprShelld {
EditorFind::EditorFind(EditorTabs &tabs) : tabs_(tabs)
{
    timer_.setSingleShot(true);
    connect(&timer_, &QTimer::timeout, this, &EditorFind::search);
    connect(&tabs_, &EditorTabs::currentChanged, this, &EditorFind::close);
}

EditorFind::~EditorFind()
{
    cancel();
}

int EditorFind::highlightLimit() const
{
    return CodeHighlighter::maxHighlights;
}

bool EditorFind::active() const
{
    return document_ && note_ && note_ == tabs_.current();
}

bool EditorFind::sameText() const
{
    if (!active() || note_->text() != query_.text)
        return false;
    auto raw = document_->toRawText();
    return raw.replace(QChar::ParagraphSeparator, u'\n') == query_.text;
}

void EditorFind::cancel()
{
    timer_.stop();
    if (job_)
        job_->store(true);
    job_.reset();
    replacing_ = false;
}

void EditorFind::fail(const QString &reason)
{
    error_ = reason;
    replaced_ = 0;
    emit changed();
}

bool EditorFind::open(QObject *source, int left, int right, const QColor &background)
{
    close();
    auto *quick = qobject_cast<QQuickTextDocument *>(source);
    auto *doc = quick ? quick->textDocument() : qobject_cast<QTextDocument *>(source);
    if (!doc || !tabs_.current() || left < 0 || left > right || right >= doc->characterCount())
        return false;
    document_ = doc;
    note_ = tabs_.current();
    color_ = background;
    anchor_ = left;
    if (left != right) {
        // Independent cursors follow edits and undo. Selecting a search hit
        // in the view must never shrink or expand the original scope.
        start_ = QTextCursor(doc);
        start_.setPosition(left);
        start_.setKeepPositionOnInsert(true);
        end_ = QTextCursor(doc);
        end_.setPosition(right);
    }
    edited_ = connect(note_, &TextDocument::textChanged, this, [this] {
        if (!applying_ && active())
            schedule(Jump::None);
    });
    emit changed();
    return true;
}

void EditorFind::setColor(const QColor &background)
{
    color_ = background;
    if (active() && !matches_.isEmpty())
        CodeHighlighter::showMatches(document_, matches_, color_);
}

void EditorFind::close()
{
    disconnect(edited_);
    cancel();
    CodeHighlighter::showMatches(document_, {}, {});
    document_.clear();
    note_.clear();
    start_ = end_ = {};
    query_ = {};
    matches_.clear();
    error_.clear();
    current_ = -1;
    replaced_ = 0;
    scoped_ = false;
    emit changed();
}

void EditorFind::query(const QString &pattern, bool sensitive, bool words, bool regex, bool scoped)
{
    if (!active())
        return;
    query_.pattern = pattern;
    query_.caseSensitive = sensitive;
    query_.wholeWord = words;
    query_.regex = regex;
    scoped_ = scoped;
    schedule(Jump::Forward);
}

void EditorFind::schedule(Jump jump)
{
    cancel();
    matches_.clear();
    current_ = -1;
    replaced_ = 0;
    error_.clear();
    jump_ = jump;
    // Defer formatting until the editor has finished processing its change.
    timer_.start(query_.pattern.isEmpty() ? 0 : 65);
    emit changed();
}

void EditorFind::search()
{
    if (!active())
        return;
    query_.text = note_->text();
    query_.start = scoped_ ? start_.position() : 0;
    query_.end = scoped_ ? end_.position() : query_.text.size();
    if (query_.pattern.isEmpty() || (scoped_ && (!hasScope() || query_.start >= query_.end))) {
        CodeHighlighter::showMatches(document_, {}, {});
        if (scoped_ && !hasScope())
            return fail(tr("Select text before opening Find."));
        emit changed();
        return;
    }

    auto *watcher = new QFutureWatcher<FindPattern::Result>(this);
    const auto token = job_ = std::make_shared<std::atomic_bool>(false);
    connect(watcher, &QFutureWatcher<FindPattern::Result>::finished, this, [this, watcher, token] {
        watcher->deleteLater();
        if (token != job_)
            return;
        job_.reset();
        if (!sameText()) {
            CodeHighlighter::showMatches(document_, {}, {});
            return fail(tr("The document changed. Search again."));
        }
        const auto result = watcher->result();
        matches_ = result.matches;
        error_ = result.error;
        CodeHighlighter::showMatches(document_, matches_, color_);
        if (!matches_.isEmpty() && jump_ != Jump::None)
            jumpFrom(anchor_, jump_);
        else
            emit changed();
    });
    watcher->setFuture(QtConcurrent::run([input = query_, token] {
        return FindPattern::search(input, *token);
    }));
}

void EditorFind::choose(int index)
{
    current_ = index;
    replaced_ = 0;
    error_.clear();
    const auto range = matches_.at(index);
    anchor_ = range.x();
    QScopedValueRollback guard(selecting_, true);
    emit selectRange(range.x(), range.y());
    emit changed();
}

void EditorFind::jumpFrom(int offset, Jump jump)
{
    const auto from = std::lower_bound(matches_.cbegin(), matches_.cend(), offset,
        [](QPoint range, int position) { return range.x() < position; });
    const int index = from - matches_.cbegin();
    choose(jump == Jump::Backward ? (index ? index - 1 : count() - 1) : index % count());
}

void EditorFind::selectionChanged(int left, int right)
{
    if (applying_ || selecting_ || !active())
        return;
    if (current_ >= 0 && matches_.at(current_) != QPoint(left, right)) {
        current_ = -1;
        emit changed();
    }
}

void EditorFind::navigate(bool backwards, int left, int right)
{
    if (!active() || replacing_)
        return;
    const auto jump = backwards ? Jump::Backward : Jump::Forward;
    if (busy()) {
        jump_ = jump;
        anchor_ = backwards ? left : right;
    } else if (current_ >= 0 && matches_.at(current_) == QPoint(left, right)) {
        choose((current_ + (backwards ? count() - 1 : 1)) % count());
    } else if (!matches_.isEmpty()) {
        jumpFrom(backwards ? left : right, jump);
    }
}

void EditorFind::replace(const QString &replacement, bool all, int left, int right)
{
    if (!active() || busy() || matches_.isEmpty())
        return;
    if (note_->lockedNote())
        return fail(tr("This note is read-only."));
    if (!all && (current_ < 0 || matches_.at(current_) != QPoint(left, right))) {
        navigate(false, left, right);
        return;
    }
    const int index = all ? -1 : current_;
    auto *watcher = new QFutureWatcher<FindPattern::Replacement>(this);
    const auto token = job_ = std::make_shared<std::atomic_bool>(false);
    replacing_ = true;
    emit changed();
    connect(watcher, &QFutureWatcher<FindPattern::Replacement>::finished, this, [this, watcher, token, index] {
        watcher->deleteLater();
        if (token != job_)
            return;
        job_.reset();
        replacing_ = false;
        apply(watcher->result(), index);
    });
    watcher->setFuture(QtConcurrent::run([input = query_, replacement, index, token] {
        return FindPattern::replace(input, replacement, index, *token);
    }));
}

void EditorFind::apply(const FindPattern::Replacement &result, int index)
{
    if (!result.error.isEmpty())
        return fail(result.error);
    if (!sameText() || (index >= 0 && current_ != index))
        return fail(tr("The document or selection changed. Search again."));
    if (const auto error = note_->replacementError(result.text); !error.isEmpty())
        return fail(error);
    if (const auto *pad = qobject_cast<ScratchPad *>(note_->pad()); pad && pad->conflict())
        return fail(tr("Resolve the Scratch Pad conflict before replacing text."));
    if (!note_->collection().isEmpty() && result.text.contains(QChar::ByteOrderMark)) {
        const auto accounts = tabs_.noteSync()->collections();
        for (const auto &account : accounts) {
            const auto row = account.toMap();
            if (row["id"] == note_->collection() && row["provider"] == "nextcloud")
                return fail(tr("Nextcloud notes cannot contain a byte order mark."));
        }
    }

    const bool all = index < 0;
    const int first = all ? 0 : index;
    const int last = all ? count() - 1 : index;
    const int from = matches_.at(first).x(), to = matches_.at(last).y();
    const int delta = result.text.size() - query_.text.size();
    if (all && result.text == query_.text)
        return fail(tr("The replacement is identical. No changes made."));
    if (result.text != query_.text) {
        // A whole-document edit can erase an inactive selection's boundaries.
        // Never offer a wider range as the user's original selection.
        if (!scoped_ && hasScope() && from < end_.position() && to > start_.position())
            start_ = end_ = {};
        // Replace the matched span in one edit, even for thousands of matches.
        // The normal editor bridge owns autosave, sync and draft recovery.
        QScopedValueRollback guard(applying_, true);
        QTextCursor cursor(document_);
        cursor.setPosition(from);
        cursor.setPosition(to, QTextCursor::KeepAnchor);
        cursor.beginEditBlock();
        if (to - from + delta)
            cursor.insertText(result.text.mid(from, to - from + delta));
        else
            cursor.removeSelectedText();
        cursor.endEditBlock();
    }
    anchor_ = result.next + (!all && from == to ? 1 : 0);
    emit selectRange(result.next, result.next);
    schedule(all ? Jump::None : Jump::Forward);
    if (all) {
        replaced_ = result.count;
        emit replacedAll();
        emit changed();
    }
}
} // namespace HyprShelld
