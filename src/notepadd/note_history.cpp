#include "note_history.h"

#include "editor_tabs.h"
#include "note_diff.h"
#include "note_storage.h"

#include <QDateTime>

namespace HyprShelld {
using namespace NoteStorage;

namespace {
QString stale()
{
    return NoteHistory::tr("The note or its history changed. Reopen the note and review its history again.");
}

QVariantMap detail(const QString &kind, const QString &text)
{
    return {{"kind", kind}, {"text", text}, {"before", 0}, {"after", 0}};
}

QString picture(int index, const NoteLibrary::Image &image, const QList<NoteLibrary::Image> &other, bool earlier)
{
    const auto caption = image.caption.isEmpty() ? NoteHistory::tr("No caption") : image.caption;
    for (int i = 0; i < other.size(); ++i) {
        if (other.at(i).id != image.id)
            continue;
        if (i == index)
            return NoteHistory::tr("Picture %1 · %2").arg(index + 1).arg(caption);
        const auto format = earlier ? NoteHistory::tr("Picture %1 · Moved to %2 · %3")
                                    : NoteHistory::tr("Picture %1 · Moved from %2 · %3");
        return format.arg(index + 1).arg(i + 1).arg(caption);
    }
    const auto format = earlier ? NoteHistory::tr("Picture %1 · Removed · %2")
                                : NoteHistory::tr("Picture %1 · Added · %2");
    return format.arg(index + 1).arg(caption);
}

QVariantMap compare(const NoteVersions::Snapshot &previous, const NoteLibrary::Note &current,
                    const QList<NoteLibrary::Image> &images)
{
    auto result = NoteDiff::compare(previous.text, current.text);
    QVariantList changes;
    if (previous.title != current.title) {
        changes << detail("removed", NoteHistory::tr("Title · %1").arg(previous.title))
                << detail("added", NoteHistory::tr("Title · %1").arg(current.title));
    }
    const auto titleRows = changes.size();
    for (int i = 0; i < qMax(images.size(), previous.images.size()); ++i) {
        const auto old = previous.images.value(i);
        const auto now = images.value(i);
        if (old.id == now.id && old.caption == now.caption)
            continue;
        if (!old.id.isEmpty())
            changes << detail("removed", picture(i, old, images, true));
        if (!now.id.isEmpty())
            changes << detail("added", picture(i, now, previous.images, false));
    }
    result["picturesChanged"] = changes.size() > titleRows;
    changes.append(result.value("rows").toList());
    result["rows"] = changes;
    return result;
}
} // namespace

NoteHistory::NoteHistory(EditorTabs &tabs) : tabs_(tabs) {}

bool NoteHistory::fail(const QString &message)
{
    error_ = message;
    emit errorChanged();
    return false;
}

void NoteHistory::clear()
{
    noteId_.clear();
    revision_.clear();
    selection_.clear();
    comparison_.clear();
    entries_.clear();
    error_.clear();
    emit comparisonChanged();
    emit entriesChanged();
    emit errorChanged();
}

QVariantMap NoteHistory::settings() const
{
    const auto value = limits_.value_or(NoteVersions::Limits{});
    return {{"enabled", value.enabled}, {"days", value.days}, {"mib", value.mib}, {"count", value.count},
            {"bytes", usage_}, {"available", limits_.has_value()}};
}

bool NoteHistory::loadSettings()
{
    clear();
    limits_.reset();
    auto *library = tabs_.library();
    if (library->available() || library->open()) {
        usage_ = NoteVersions::usage(library->db_);
        if (usage_ >= 0)
            limits_ = NoteVersions::limits(library->db_);
    }
    emit settingsChanged();
    return limits_.has_value() || fail(unavailable());
}

bool NoteHistory::configure(bool enabled, int days, int mib, int count)
{
    if (!limits_)
        return fail(unavailable());
    const NoteVersions::Limits requested{enabled, days, mib, count};
    const auto change = [this, &requested] {
        auto *db = tabs_.library()->db_;
        Transaction transaction(db);
        if (!transaction)
            return unavailable();
        if (NoteVersions::limits(db) != limits_)
            return tr("Preferences changed in another window. Reopen them and try again.");
        if (!NoteVersions::configure(db, requested) || !transaction.commit())
            return tr("Could not save version history preferences. Check the limits and available storage.");
        return QString{};
    };
    const auto error = change();
    if (!error.isEmpty())
        return fail(error);
    return loadSettings();
}

bool NoteHistory::open()
{
    if (!loadSettings())
        return false;
    auto *doc = tabs_.current();
    if (!doc || doc->noteId().isEmpty() || !doc->collection().isEmpty() || doc->lockedNote())
        return fail(tr("Open a saved note under On This Computer."));
    if (!tabs_.flushNotes(tabs_.currentIndex(), false) || doc->modified())
        return fail(tr("Save your current edits before opening version history."));
    const auto note = tabs_.library()->read(doc->noteId());
    if (!note || note->revision != doc->noteRevision() || !note->collection.isEmpty())
        return fail(stale());
    const auto entries = NoteVersions::list(tabs_.library()->db_, note->id);
    if (!entries)
        return fail(unavailable());
    entries_ = *entries;
    noteId_ = note->id;
    revision_ = note->revision;
    emit entriesChanged();
    return entries_.isEmpty() || select(0);
}

bool NoteHistory::current() const
{
    const auto *doc = tabs_.current();
    return doc && !noteId_.isEmpty() && doc->noteId() == noteId_ && doc->noteRevision() == revision_
        && !doc->modified() && !doc->lockedNote() && doc->collection().isEmpty();
}

bool NoteHistory::select(int index)
{
    selection_.clear();
    comparison_.clear();
    emit comparisonChanged();
    if (!current() || index < 0 || index >= entries_.size())
        return fail(stale());
    const auto version = entries_.at(index).toMap().value("revision").toString();
    auto *library = tabs_.library();
    const auto previous = NoteVersions::read(library->db_, noteId_, version);
    if (!previous)
        return fail(tr("This version expired or is unavailable. Reopen history to refresh the list."));
    const auto images = library->localImages(noteId_, revision_);
    if (!images || !current())
        return fail(stale());
    selection_ = version;
    comparison_ = compare(*previous, tabs_.current()->savedNote(), *images);
    error_.clear();
    emit errorChanged();
    emit comparisonChanged();
    return true;
}

QString NoteHistory::replace(NoteLibrary::Note &note)
{
    auto *library = tabs_.library();
    auto *db = library->db_;
    Transaction transaction(db);
    if (!transaction)
        return unavailable();
    // Read before checkpointing. The new checkpoint can evict the selected
    // version, even at a limit of one, without losing either side of the swap.
    const auto target = NoteVersions::read(db, noteId_, selection_);
    const auto settings = NoteVersions::limits(db);
    if (!target || !settings || !settings->enabled)
        return stale();
    Statement currentRow(db, "SELECT 1 FROM notes WHERE id=? AND revision=? AND collection=''"
                             " AND deleted_at=0 AND readonly=0 AND remote='' AND state=''");
    if (!currentRow.bind(1, noteId_) || !currentRow.bind(2, revision_)
        || sqlite3_step(currentRow.sql) != SQLITE_ROW)
        return stale();
    sqlite3_reset(currentRow.sql);
    if (!NoteVersions::capture(db, noteId_, revision_))
        return unavailable();
    note.title = target->title;
    note.text = target->text;
    note.revision = newId();
    Statement save(db, "UPDATE notes SET title=?,preview=?,body=?,revision=?,updated=? WHERE id=? AND revision=?");
    if (!save.bind(1, note.title) || !save.bind(2, previewOf(note.text)) || !save.bind(3, note.text)
        || !save.bind(4, note.revision) || sqlite3_bind_int64(save.sql, 5, QDateTime::currentMSecsSinceEpoch()) != SQLITE_OK
        || !save.bind(6, note.id) || !save.bind(7, revision_) || sqlite3_step(save.sql) != SQLITE_DONE
        || sqlite3_changes(db) != 1)
        return unavailable();

    if (comparison_.value("picturesChanged").toBool()) {
        Statement erase(db, "DELETE FROM note_images WHERE note=?");
        if (!erase.run({noteId_}) || sqlite3_changes(db) != note.localImageCount)
            return unavailable();
        note.localImageCount = 0;
        const auto error = library->insertImages(note, target->images);
        if (!error.isEmpty())
            return error;
    }
    if (!transaction.commit())
        return unavailable();
    return {};
}

bool NoteHistory::restore()
{
    if (!current() || selection_.isEmpty() || comparison_.value("rows").toList().isEmpty())
        return fail(stale());
    auto *doc = tabs_.current();
    auto restored = doc->savedNote();
    const auto error = replace(restored);
    if (!error.isEmpty())
        return fail(error);
    const bool sameCount = comparison_.value("picturesChanged").toBool()
        && restored.localImageCount == doc->localImageCount();
    doc->acceptNote(restored);
    if (sameCount)
        emit picturesReplaced();
    auto *library = tabs_.library();
    if (library->collection().isEmpty())
        library->updateRow(noteId_);
    clear();
    return true;
}
} // namespace HyprShelld
