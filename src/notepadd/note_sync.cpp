#include "note_sync.h"

#include "editor_tabs.h"
#include "note_storage.h"

#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>

#include <utility>

namespace HyprShelld {
using namespace NoteStorage;
namespace {
bool uuid(const QString &value)
{
    const QUuid id(value);
    return !id.isNull() && id.toString(QUuid::WithoutBraces) == value;
}

bool validRemote(const QString &id, const QString &etag)
{
    return id.toLongLong() > 0 && QString::number(id.toLongLong()) == id && !etag.isEmpty() && etag.size() <= 512;
}

bool validFastmail(const QString &id, const QString &etag)
{
    const auto parts = etag.split(':');
    if (parts.size() != 2 || id.size() > 58)
        return false;
    for (const auto &part : parts) {
        if (!part.toUInt() || QString::number(part.toUInt()) != part)
            return false;
    }
    // Two messages can carry the same Apple UUID after a conflicting edit.
    // The second record is distinguished by its mailbox epoch and UID.
    return uuid(id) || (uuid(id.left(36)) && id.mid(36) == ":" + etag);
}

QString problem(const QString &code)
{
    if (code == "denied")
        return NoteSync::tr("Check access in Online Accounts.");
    if (code == "unsupported")
        return NoteSync::tr("Check that Notes API 1.2 or later is available.");
    if (code == "readonly")
        return NoteSync::tr("The server no longer allows this change.");
    if (code == "invalid")
        return NoteSync::tr("A note is unsupported. Check its size and content.");
    if (code == "uncertain")
        return NoteSync::tr("Delivery unconfirmed. Check the account before making another copy.");
    if (code == "conflict")
        return NoteSync::tr("Server changed. Sync again to review both versions.");
    return NoteSync::tr("Offline. Changes stay on this computer.");
}
}

NoteSync::NoteSync(EditorTabs &tabs) : tabs_(tabs), library_(*tabs.library())
{
    idle_.setSingleShot(true);
    idle_.setInterval(1600);
    poll_.setInterval(180000);
    connect(&library_, &NoteLibrary::availableChanged, this, &NoteSync::loadCollections);
    connect(&library_, &NoteLibrary::collectionChanged, this, &NoteSync::statusChanged);
    connect(&library_, &NoteLibrary::pendingChange, this, &NoteSync::schedule);
    connect(&idle_, &QTimer::timeout, this, &NoteSync::sync);
    connect(&poll_, &QTimer::timeout, this, &NoteSync::sync);
    loadCollections();
}

void NoteSync::start()
{
    if (!started_) {
        started_ = true;
        poll_.start();
        sync();
    }
}

void NoteSync::invalidate()
{
    ++token_;
    busy_ = repeat_ = false;
    accounts_.clear();
    publishId_.clear();
    messages_.clear();
    cached_.clear();
    tasks_.clear();
    remaining_.clear();
    sent_ = {};
    emit statusChanged();
    if (started_)
        idle_.start(250);
}

void NoteSync::schedule()
{
    emit statusChanged();
    if (started_)
        idle_.start(1600);
}

void NoteSync::warn(const QString &text)
{
    notice_ = text;
    emit noticeChanged();
}

void NoteSync::dismiss()
{
    warn({});
}

QString NoteSync::status() const
{
    const auto key = library_.collection();
    if (key.isEmpty())
        return {};
    if (busy_ && (collection_.isEmpty() || collection_ == key))
        return tr("Syncing…");
    if (messages_.contains(key))
        return messages_.value(key);
    if (!accounts_.contains(key))
        return problem("offline");
    Statement count(library_.db_, "SELECT count(*) FROM notes WHERE collection=? AND state!=''");
    if (count.bind(1, key) && sqlite3_step(count.sql) == SQLITE_ROW) {
        const auto n = sqlite3_column_int(count.sql, 0);
        if (n && fastmail_.contains(key))
            return n == 1 ? tr("1 local draft") : tr("%1 local drafts").arg(n);
        return n ? tr("%1 pending").arg(n) : tr("Up to date");
    }
    return unavailable();
}

bool NoteSync::loadCollections()
{
    QVariantList result{QVariantMap{{"id", QString{}}, {"label", tr("On This Computer")}, {"disconnected", false}}};
    if (library_.available()) {
        Statement rows(library_.db_, "SELECT id,label,disconnected,provider FROM collections ORDER BY disconnected,label,id");
        if (!rows.sql)
            return false;
        int rc;
        while ((rc = sqlite3_step(rows.sql)) == SQLITE_ROW) {
            const bool off = sqlite3_column_int(rows.sql, 2);
            const auto label = off ? tr("Disconnected · %1").arg(rows.text(1)) : rows.text(1);
            result.append(QVariantMap{{"id", rows.text(0)}, {"label", label}, {"disconnected", off},
                                      {"provider", rows.text(3)}});
        }
        if (rc != SQLITE_DONE)
            return false;
    }
    if (collections_ != result) {
        collections_ = result;
        emit collectionsChanged();
    }
    return true;
}

bool NoteSync::select(const QString &key)
{
    for (const auto &row : collections_)
        if (row.toMap().value("id").toString() == key)
            return library_.select(key);
    return false;
}

bool NoteSync::reconcile(const QJsonArray &accounts)
{
    if (accounts.size() > 64)
        return false;
    if (!library_.available()) {
        if (accounts.isEmpty() && !QFileInfo::exists(NoteLibrary::directoryPath() + "/notes.sqlite3"))
            return true;
        if (!library_.open())
            return false;
    }
    auto *db = library_.db_;
    Transaction transaction(db);
    if (!transaction || !Statement(db, "UPDATE collections SET disconnected=1").run())
        return false;
    QMap<QString, QString> next;
    QSet<QString> fastmail;
    for (const auto &value : accounts) {
        const auto row = value.toObject();
        const auto key = row["generation"].toString();
        const auto account = row["id"].toString();
        const auto label = row["label"].toString();
        const auto provider = row.contains("provider") ? row["provider"].toString() : QStringLiteral("nextcloud");
        if (provider == "fastmail")
            fastmail.insert(key);
        else if (provider != "nextcloud")
            return false;
        if (!uuid(key) || !uuid(account) || label.trimmed().isEmpty() || label.size() > 1024
            || next.contains(key) || next.values().contains(account))
            return false;
        Statement add(db, "INSERT INTO collections(id,account,label,provider) VALUES(?,?,?,?) ON CONFLICT(id) DO UPDATE"
                          " SET label=excluded.label,disconnected=0 WHERE account=excluded.account AND provider=excluded.provider");
        if (!add.run({key, account, label, provider}) || sqlite3_changes(db) != 1)
            return false;
        next.insert(key, account);
    }
    if (!transaction.commit())
        return false;
    accounts_ = next;
    fastmail_ = fastmail;
    return loadCollections();
}

void NoteSync::sync()
{
    if (!started_)
        return;
    if (busy_) {
        repeat_ = true;
        return;
    }
    idle_.stop();
    collection_.clear();
    busy_ = true;
    emit statusChanged();
    dispatch({});
}

void NoteSync::dispatch(const QJsonObject &request)
{
    op_ = request["op"].toString();
    const QByteArray body = op_.isEmpty() ? QByteArray{} : QJsonDocument(request).toJson(QJsonDocument::Compact);
    emit requested(++token_, accounts_.value(collection_), collection_, body);
}

void NoteSync::nextAccount()
{
    cached_.clear();
    tasks_.clear();
    sent_ = {};
    if (remaining_.isEmpty()) {
        publishId_.clear();
        busy_ = false;
        if (repeat_)
            schedule();
        repeat_ = false;
        emit statusChanged();
        return;
    }
    collection_ = remaining_.takeFirst();
    emit statusChanged();
    if (!snapshot())
        return finish(unavailable());
    dispatch({{"op", "list"}});
}

void NoteSync::finish(const QString &error)
{
    if (!error.isEmpty())
        messages_.insert(collection_, error);
    nextAccount();
}

bool NoteSync::snapshot()
{
    // Pair each listing with the revisions present when we requested it.
    // In particular, a late Fastmail listing cannot declare a newer copy missing.
    Statement rows(library_.db_, "SELECT id,remote,etag,state,revision FROM notes WHERE collection=?");
    if (!rows.bind(1, collection_))
        return false;
    int status;
    while ((status = sqlite3_step(rows.sql)) == SQLITE_ROW)
        cached_.append({rows.text(0), rows.text(1), rows.text(2), rows.text(3), rows.text(4)});
    return status == SQLITE_DONE;
}

bool NoteSync::plan(const QJsonArray &rows)
{
    if (rows.size() > 10000)
        return false;
    QMap<QString, QString> remote;
    for (const auto &value : rows) {
        const auto row = value.toObject();
        const auto id = row["id"].toString();
        const auto tag = row["etag"].toString();
        if (!(fastmail() ? validFastmail(id, tag) : validRemote(id, tag)) || remote.contains(id))
            return false;
        remote.insert(id, tag);
    }
    if (fastmail()) {
        // A surviving duplicate can become the first UID for its UUID. Match
        // its exact mailbox revision before assigning a new primary record.
        for (const auto &note : std::as_const(cached_)) {
            const auto primary = note.remote.left(36);
            if (note.remote.size() > 36 && validFastmail(note.remote, note.etag) && remote.value(primary) == note.etag)
                remote.insert(note.remote, remote.take(primary));
        }
    }
    for (const auto &note : std::as_const(cached_)) {
        if (note.state == "uncertain" && !(fastmail() && remote.contains(note.remote))) {
            messages_[collection_] = problem("uncertain");
            continue;
        }
        const auto current = remote.take(note.remote);
        if (!note.state.isEmpty() || current != note.etag)
            tasks_.append({note.id, note.remote, current, note.revision});
    }
    cached_.clear();
    for (const auto &[id, tag] : remote.asKeyValueRange())
        tasks_.append({{}, id, tag, {}});
    return true;
}

void NoteSync::revisit(const Note &note)
{
    repeat_ = true;
    if (auto *doc = tabs_.noteTab(note.id); doc && !doc->modified() && note.state != "deleting")
        doc->acceptNote(note);
}

bool NoteSync::superseded(const Note &note)
{
    // A user edit on the same base still needs conflict or upload handling.
    // A different base, or a revision already accepted by another session,
    // makes this reply obsolete.
    if (note.etag == sent_.etag && (note.revision == sent_.revision
        || (op_ != "delete" && !note.state.isEmpty())))
        return false;
    revisit(note);
    return true;
}

void NoteSync::advance()
{
    while (!tasks_.isEmpty()) {
        task_ = tasks_.takeFirst();
        sent_ = {};
        if (!task_.id.isEmpty()) {
            const auto current = library_.read(task_.id);
            if (!current || current->collection != collection_ || current->remote != task_.remote
                || (current->state == "uncertain" && !fastmail()))
                continue;
            if (current->revision != task_.revision) {
                revisit(*current);
                continue;
            }
            sent_ = *current;
        }
        if (fastmail()) {
            if (advanceFastmail())
                return;
            continue;
        }
        // An omitted ID alone is never sufficient evidence of a deletion.
        if (task_.id.isEmpty() || (!task_.remote.isEmpty() && task_.etag != sent_.etag)) {
            dispatch({{"op", "get"}, {"id", task_.remote}});
            return;
        }
        if (sent_.state == "deleting") {
            dispatch({{"op", "delete"}, {"id", sent_.remote}, {"etag", sent_.etag}});
            return;
        }
        if (sent_.state != "queued")
            continue;
        QJsonObject payload{{"title", sent_.title}, {"content", sent_.text}, {"favorite", sent_.pinned}};
        if (sent_.remote.isEmpty()) {
            // POST has no idempotency key. A crash or lost response must
            // leave a reviewable copy, never an automatic second POST.
            sent_.state = "uncertain";
            if (!store(sent_)) {
                messages_[collection_] = unavailable();
                continue;
            }
            payload.insert("op", "create");
        } else {
            payload.insert("op", "update");
            payload.insert("id", sent_.remote);
            payload.insert("etag", sent_.etag);
        }
        dispatch(payload);
        return;
    }
    finish();
}

bool NoteSync::publish(const QString &id, const QString &revision)
{
    if (!started_ || busy_ || id.isEmpty())
        return false;
    const auto version = tabs_.prepareNote(id, revision);
    const auto note = library_.read(id);
    if (!note || version.isEmpty() || note->revision != version || note->state != "queued"
        || !accounts_.contains(note->collection) || !fastmail_.contains(note->collection)) {
        warn(tr("Review this Fastmail draft and its connection before publishing."));
        return false;
    }
    // Permission to publish is for this exact draft and this sync only.
    // The fresh inventory must still agree with the source revision.
    publishId_ = id;
    publishRevision_ = version;
    sync();
    return true;
}

bool NoteSync::advanceFastmail()
{
    if (!task_.remote.isEmpty() && task_.etag.isEmpty()) {
        // A missing UUID can indicate a move or a changed duplicate set.
        // Keep the text and original source rather than treating it as deletion.
        if (sent_.state == "uncertain")
            return false;
        if (!keep(sent_, sent_.state == "queued"))
            messages_[collection_] = unavailable();
        else if (notice_.isEmpty())
            warn(tr("A note missing from Fastmail was kept in On This Computer."));
        return false;
    }
    if (task_.id.isEmpty() || task_.etag != sent_.etag) {
        dispatch({{"op", "get"}, {"id", task_.remote}, {"etag", task_.etag}});
        return true;
    }
    if (sent_.id != publishId_ || sent_.state != "queued")
        return false;
    publishId_.clear();
    const auto *doc = tabs_.noteTab(sent_.id);
    if (sent_.revision != publishRevision_ || (doc && doc->modified())) {
        warn(tr("The draft changed. Review it before publishing."));
        return false;
    }
    // Persist the UUID before APPEND. On a lost acknowledgement or restart
    // the next inventory can confirm this copy without a second submission.
    if (!library_.beginPublication(sent_)) {
        messages_[collection_] = unavailable();
        return false;
    }
    changed(sent_);
    dispatch({{"op", "create"}, {"uuid", sent_.remote}, {"title", sent_.title}, {"content", sent_.text}});
    return true;
}

void NoteSync::published(const QJsonObject &response)
{
    const auto error = response["error"].toString();
    if (response["created"] == true && error.isEmpty()) {
        repeat_ = true;
        warn(tr("Fastmail accepted the new note. Keep this draft until sync confirms it."));
        return advance();
    }
    // Only explicit pre-submit failures can restore a retryable draft.
    if (error == "busy" || error == "invalid" || error == "unavailable"
        || error == "unsupported" || error == "denied" || error == "readonly") {
        auto local = library_.read(sent_.id);
        if (local && local->state == "uncertain" && local->remote == sent_.remote) {
            local->remote.clear();
            local->etag.clear();
            local->state = "queued";
            if (!store(*local))
                return finish(unavailable());
        }
        return finish(error == "unsupported" ? tr("Check your Fastmail Notes mailbox.") : problem(error));
    }
    finish(problem("uncertain"));
}

void NoteSync::changed(const Note &note)
{
    if (auto *doc = tabs_.noteTab(note.id))
        doc->acceptNote(note);
}

bool NoteSync::store(Note &note, bool create, const QByteArray &original)
{
    if (const auto *doc = tabs_.noteTab(note.id); doc && doc->modified())
        return false;
    const auto result = library_.write(note, create, true, original);
    if (!result)
        return false;
    note = *result;
    changed(note);
    return true;
}

bool NoteSync::keep(Note &note, bool conflict)
{
    note.collection.clear();
    note.remote.clear();
    note.etag.clear();
    note.state.clear();
    note.readOnly = false;
    if (conflict) {
        const auto suffix = tr(" (conflict)");
        note.title.truncate(qMax<qsizetype>(0, 120 - suffix.size()));
        if (!note.title.isEmpty() && note.title.back().isHighSurrogate())
            note.title.chop(1);
        note.title.append(suffix);
    }
    if (!store(note))
        return false;
    if (conflict)
        warn(tr("Both versions were kept. Your edits are in On This Computer with “(conflict)” in the title."));
    return true;
}

bool NoteSync::erase(const Note &note)
{
    auto *doc = tabs_.noteTab(note.id);
    if (doc && doc->modified())
        return false;
    Statement remove(library_.db_, "DELETE FROM notes WHERE id=? AND revision=?");
    if (!remove.run({note.id, note.revision}) || sqlite3_changes(library_.db_) != 1)
        return false;
    library_.removeRowForNote(note.id);
    if (doc) {
        if (tabs_.rowCount() == 1)
            tabs_.newTab();
        tabs_.closeTab(tabs_.documents_.indexOf(doc));
    }
    return true;
}

bool NoteSync::remoteMissing()
{
    if (task_.id.isEmpty())
        return true;
    auto local = library_.read(task_.id);
    if (!local || local->collection != collection_ || local->remote != task_.remote)
        return false;
    if (superseded(*local))
        return true;
    if (local->state == "queued") {
        if (!keep(*local, false))
            return false;
        warn(tr("Nextcloud deleted a note you edited. Your version is in On This Computer."));
        return true;
    }
    return erase(*local);
}

bool NoteSync::acceptRemote(Note remote, const QByteArray &original)
{
    remote.collection = collection_;
    remote.id = newId();
    if (task_.id.isEmpty())
        return store(remote, true, original);

    auto local = library_.read(task_.id);
    if (!local || local->collection != collection_ || local->remote != task_.remote)
        return false;
    if (superseded(*local))
        return true;
    if (op_ == "create" || op_ == "update") {
        if (local->revision != sent_.revision) {
            // A newer edit (or deletion) arrived during the upload. Attach
            // the returned remote version without replacing the new text.
            local->remote = remote.remote;
            local->etag = remote.etag;
            if (local->state != "deleting")
                local->state = "queued";
            repeat_ = true;
            return store(*local);
        }
    } else if ((fastmail() && local->state == "queued")
               || ((local->state == "queued" || local->state == "uncertain")
                   && (local->text != remote.text || local->title != remote.title || local->pinned != remote.pinned))) {
        // Commit the local copy first. If import fails, the next listing
        // will still discover the account version by its remote ID.
        if (!keep(*local, true))
            return false;
        return store(remote, true, original);
    }
    remote.id = local->id;
    remote.revision = local->revision;
    if (!store(remote, false, original))
        return false;
    if (local->state == "deleting") {
        // Pending deletions are absent from the active folder and tag catalog.
        if (library_.collection() == collection_ && !library_.refresh())
            return false;
        warn(tr("Nextcloud changed a note pending deletion. The server version was kept."));
    }
    if (fastmail() && local->state == "uncertain")
        warn(tr("New text note saved to Fastmail."));
    return true;
}

void NoteSync::complete(quint64 token, const QByteArray &reply)
{
    if (token != token_ || !busy_)
        return;
    const auto limit = (fastmail() && op_ == "get" ? 16 : 5) * 1024 * 1024;
    const auto data = reply.size() <= limit ? QJsonDocument::fromJson(reply) : QJsonDocument{};
    if (op_.isEmpty()) {
        accounts_.clear();
        messages_.clear();
        if (data.isArray() && reconcile(data.array()))
            remaining_ = accounts_.keys();
        nextAccount();
        return;
    }
    const auto response = data.object();
    const auto error = response["error"].toString();
    if (fastmail() && error == "unsupported")
        return finish(tr("Check the Fastmail Notes mailbox and its size."));
    if (op_ == "list") {
        if (!response["notes"].isArray() || !plan(response["notes"].toArray()))
            return finish(problem(error));
        advance();
        return;
    }

    if (auto *doc = tabs_.noteTab(task_.id); doc && doc->modified())
        tabs_.flushNotes(tabs_.documents_.indexOf(doc), false);
    if (fastmail() && op_ == "create")
        return published(response);
    bool ok = false;
    if (!fastmail() && error == "missing" && op_ == "get" && task_.etag.isEmpty()) {
        ok = remoteMissing();
    } else if (error == "readonly" && (op_ == "delete" || op_ == "update")) {
        // A permission change may leave the ETag intact. Restore a refused
        // deletion immediately so that it cannot be retried after a regrant.
        if (op_ == "delete") {
            auto local = library_.read(task_.id);
            if (!local || local->revision != sent_.revision)
                return finish(problem(error));
            local->state.clear();
            if (!store(*local) || (library_.collection() == collection_ && !library_.refresh()))
                return finish(unavailable());
            sent_ = *local;
            warn(tr("Nextcloud refused deletion. The note was restored."));
        }
        dispatch({{"op", "get"}, {"id", task_.remote}});
        return;
    } else if (error == "conflict" || error == "missing") {
        messages_[collection_] = problem("conflict");
    } else if (!error.isEmpty() || !data.isObject()) {
        if (op_ == "create" && (error == "busy" || error == "unavailable" || error == "invalid"
                                || error == "unsupported" || error == "denied")) {
            auto local = library_.read(task_.id);
            if (local && local->state == "uncertain" && local->collection == collection_) {
                local->state = "queued";
                store(*local);
            }
        }
        messages_[collection_] = problem(error);
        if (error != "invalid")
            return finish(problem(error));
    } else if (op_ == "delete") {
        ok = response["deleted"].toBool() && remoteMissing();
    } else {
        const auto row = response["note"].toObject();
        Note note;
        note.title = row["title"].toString();
        note.text = row["content"].toString();
        note.remote = row["id"].toString();
        note.etag = row["etag"].toString();
        note.readOnly = row["readonly"].toBool();
        note.pinned = row["favorite"].toBool();
        QByteArray original;
        if (fastmail()) {
            if (op_ != "get" || note.remote != task_.remote || note.etag != task_.etag
                || !validFastmail(note.remote, note.etag) || note.readOnly || note.pinned)
                return finish(problem("invalid"));
            original = QByteArray::fromBase64(row["original"].toString().toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
            note.imageCount = row["images"].toInt(-1);
            if (original.isEmpty() || original.size() > maxOriginalBytes || note.imageCount < 0)
                return finish(problem("invalid"));
        }
        if ((fastmail() || validRemote(note.remote, note.etag)) && (op_ == "create" || note.remote == task_.remote)
            && row["readonly"].isBool() && row["favorite"].isBool() && row["content"].isString()
            && validTitle(note.title) && validText(note.text) && note.text.toUtf8().size() <= maxBytes)
            ok = acceptRemote(note, original);
    }
    if (!ok && !messages_.contains(collection_))
        messages_[collection_] = problem("invalid");
    advance();
}

bool NoteSync::keepUncertain(const QString &id, const QString &revision)
{
    if (busy_ && task_.id == id)
        return false;
    auto local = library_.read(id);
    return local && local->state == "uncertain" && local->revision == revision && keep(*local, false);
}

bool NoteSync::detach(const QString &key, bool remove)
{
    if (key.isEmpty() || accounts_.contains(key))
        return false;
    for (auto *doc : tabs_.documents_) {
        if (doc->collection() == key && doc->modified()) {
            warn(tr("Save your open edits before changing this collection."));
            return false;
        }
    }
    auto *db = library_.db_;
    Transaction transaction(db);
    if (!transaction || !Statement(db, "DELETE FROM collections WHERE id=? AND disconnected=1").run({key})
        || sqlite3_changes(db) != 1)
        return false;
    // Rotate revisions so a stale tab in another session cannot resurrect
    // a disconnected mapping. No operation here contacts the server.
    Statement change(db, remove ? "DELETE FROM notes WHERE collection=?"
        : "UPDATE notes SET collection='',remote='',etag='',state='',readonly=0,revision=?2 WHERE collection=?1");
    if (!change.run(remove ? QStringList{key} : QStringList{key, newId()}) || !transaction.commit())
        return library_.fail(unavailable());

    library_.setQuery({});
    library_.select({});
    for (int i = tabs_.rowCount() - 1; i >= 0; --i) {
        auto *doc = tabs_.documents_.at(i);
        if (doc->collection() != key)
            continue;
        if (!remove) {
            if (const auto local = library_.read(doc->noteId()))
                doc->acceptNote(*local);
        } else {
            if (tabs_.rowCount() == 1)
                tabs_.newTab();
            tabs_.closeTab(i);
        }
    }
    return loadCollections();
}

} // namespace HyprShelld
