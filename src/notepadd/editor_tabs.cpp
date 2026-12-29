#include "editor_tabs.h"
#include "code_highlighter.h"
#include "code_indent.h"
#include "editor_spacing.h"
#include "markdown.h"
#include "scratch_pad.h"

#include <QFileInfo>
#include <QQuickTextDocument>
#include <QTextDocument>
#include <QTextBlock>

namespace HyprShelld {
namespace {
QTextDocument *document(QObject *source)
{
    auto *quick = qobject_cast<QQuickTextDocument *>(source);
    return quick ? quick->textDocument() : nullptr;
}

QVariantMap displaySettings(const EditorAppearance &style)
{
    return {{"family", style.family}, {"size", style.size}, {"spacing", style.spacing}, {"wrap", style.wrap}};
}
}

EditorTabs::EditorTabs(QObject *parent) : QAbstractListModel(parent)
{
    connect(this, &EditorTabs::currentChanged, this, [this] { statistics_.setDocument(current()); });
    idle_.setInterval(500);
    deadline_.setInterval(3000);
    for (auto *timer : {&idle_, &deadline_}) {
        timer->setSingleShot(true);
        connect(timer, &QTimer::timeout, this, &EditorTabs::flushRecovery);
    }
    newTab();
}

QVariantMap EditorTabs::markdownPreview(bool dark) const
{
    QString error;
    const auto html = current() ? Markdown::render(current()->text(), dark, error) : QString();
    return {{"html", html}, {"error", error}};
}

QVariantList EditorTabs::readingPreview(bool dark) const
{
    if (!current())
        return {};
    QString error;
    QVariantList blocks;
    const auto html = Markdown::render(current()->text(), dark, error, &blocks);
    if (!error.isEmpty())
        return {QVariantMap{{"html", error.toHtmlEscaped()}}};
    if (blocks.isEmpty() && !html.isEmpty())
        blocks.append(QVariantMap{{"html", html}});
    return blocks;
}

bool EditorTabs::replaceNoteRange(QObject *source, int start, int end, const QString &text)
{
    auto *doc = document(source);
    if (!current() || current()->noteId().isEmpty() || !current()->collection().isEmpty() || current()->lockedNote()
        || !doc || start < 0 || end < start || end >= doc->characterCount()
        || doc->toRawText().replace(QChar::ParagraphSeparator, u'\n') != current()->text())
        return false;
    QTextCursor cursor(doc);
    cursor.setPosition(start);
    cursor.setPosition(end, QTextCursor::KeepAnchor);
    cursor.insertText(text);
    return true;
}

bool EditorTabs::reportRecovery(const QString &error)
{
    recoveryError_ = error.isEmpty() ? restoreWarning_ : error;
    emit recoveryChanged();
    return error.isEmpty();
}

void EditorTabs::startRecovery()
{
    if (started_)
        return;
    started_ = true;
    openStore();
}

bool EditorTabs::openStore()
{
    if (store_.isOpen())
        return true;
    DraftStore::Records records;
    qint64 selected = 0;
    if (!store_.open(records, recoveryEnabled_, selected))
        return reportRecovery(tr("Cannot open private draft storage. Check permissions or close another session, then retry."));
    spelling_.load(store_.spellingPreferences());
    indicators_ = store_.statisticsPreferences();
    emit statisticsPreferencesChanged();
    appearance_ = store_.appearancePreferences();
    emit appearanceChanged();
    code_ = store_.codePreferences();
    emit codePreferencesChanged();
    if (!recoveryEnabled_)
        pending_.clear();

    // Retry may run after the user started typing. Keep those tabs, too.
    auto *focus = current();
    const bool blank = blankTab();
    for (const auto &[id, bytes] : records.asKeyValueRange()) {
        nextId_ = id + 1;
        auto *doc = new TextDocument(this);
        if (fileCount() >= DraftStore::maxDrafts || !doc->restoreDraft(bytes)) {
            delete doc;
            ++retained_;
            restoreWarning_ = tr("Some drafts could not be restored. Their local copies were kept.");
            continue;
        }
        // An existing tab may have independent edits if storage became
        // available after startup. Show both versions, without two writers.
        if (indexOf(doc->fileUrl()) >= 0)
            doc->requireSaveAs();
        stored_.insert(doc, id);
        append(doc);
        if (blank && stored_.size() == 1) {
            closeTab(0);
            focus = doc;
        }
        if (blank && id == selected)
            focus = doc;
    }
    setCurrentIndex(documents_.indexOf(focus));
    return reportRecovery();
}

void EditorTabs::scheduleRecovery(TextDocument *doc)
{
    if (!doc->modified())
        return;
    if (!doc->noteId().isEmpty()) {
        dirtyNotes_.insert(doc);
    } else {
        if (!started_ || !recoveryEnabled_)
            return;
        const bool first = pending_.isEmpty();
        pending_.insert(doc);
        if (first)
            emit recoveryChanged();
    }
    idle_.start();
    if (!deadline_.isActive())
        deadline_.start();
}

bool EditorTabs::flushRecovery()
{
    const bool padSaved = !pad_ || !pad_->pending() || pad_->flush();
    const bool saved = flushNotes(-1, false) && padSaved;
    idle_.stop();
    deadline_.stop();
    if (!started_)
        return saved;
    if (!openStore())
        return false;
    if (!recoveryEnabled_ || pending_.isEmpty())
        return reportRecovery() && saved;

    DraftStore::Records changes;
    auto ids = stored_;
    bool full = false;
    for (auto *doc : documents_) {
        if (!pending_.contains(doc))
            continue;
        if (!doc->modified()) {
            if (ids.contains(doc))
                changes.insert(ids.take(doc), {});
            continue;
        }
        const auto bytes = doc->draft();
        if (bytes.isEmpty())
            continue;
        if (!ids.contains(doc)) {
            if (ids.size() + retained_ >= DraftStore::maxDrafts) {
                full = true;
                continue;
            }
            ids.insert(doc, nextId_++);
        }
        changes.insert(ids.value(doc), bytes);
    }
    if (!changes.isEmpty() && !store_.commit(changes, true, ids.value(current())))
        return reportRecovery(tr("Could not update local drafts. Check available space and retry."));
    stored_ = ids;
    // An oversized paste in one tab must not stop recovery in the others.
    for (auto *doc : documents_)
        if (!doc->modified() || changes.contains(stored_.value(doc)))
            pending_.remove(doc);
    if (full)
        return reportRecovery(tr("Recovery is full. Save a tab to a file and retry."));
    if (!pending_.isEmpty())
        return reportRecovery(tr("A draft exceeds 4 MiB or contains unsupported text. Its latest changes are not backed up."));
    return reportRecovery() && saved;
}

bool EditorTabs::forgetDraft(TextDocument *doc)
{
    if (stored_.contains(doc) && !store_.commit({{stored_.value(doc), {}}}, true, stored_.value(current()))) {
        if (!doc->modified())
            pending_.insert(doc);
        return reportRecovery(tr("Could not remove a local draft. Check storage and retry."));
    }
    stored_.remove(doc);
    pending_.remove(doc);
    if (pending_.isEmpty() && store_.isOpen())
        reportRecovery();
    return true;
}

bool EditorTabs::discardRecovery()
{
    if (!flushScratchPad())
        return false;
    DraftStore::Records removed;
    for (auto id : stored_)
        removed.insert(id, {});
    if (!removed.isEmpty() && !store_.commit(removed, true, 0))
        return reportRecovery(tr("Could not remove local drafts. Check storage and retry."));
    stored_.clear();
    pending_.clear();
    dirtyNotes_.clear();
    typing_.clear();
    return reportRecovery();
}

bool EditorTabs::setRecoveryEnabled(bool enabled)
{
    if (!openStore())
        return false;
    if (enabled == recoveryEnabled_)
        return true;
    // Make enabling and the first set of snapshots one atomic operation.
    DraftStore::Records changes;
    QHash<TextDocument *, qint64> ids;
    if (enabled) {
        for (auto *doc : documents_) {
            if (!doc->modified() || !doc->noteId().isEmpty())
                continue;
            const auto bytes = doc->draft();
            if (bytes.isEmpty())
                return reportRecovery(tr("Resolve drafts over 4 MiB or with unsupported text before turning recovery on."));
            ids.insert(doc, nextId_);
            changes.insert(nextId_++, bytes);
        }
    }
    if (!store_.commit(changes, enabled, ids.value(current())))
        return reportRecovery(tr("Could not change draft recovery. Check storage and retry."));
    recoveryEnabled_ = enabled;
    stored_ = std::move(ids);
    pending_.clear();
    restoreWarning_.clear();
    retained_ = 0;
    return reportRecovery();
}

int EditorTabs::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : documents_.size();
}

QHash<int, QByteArray> EditorTabs::roleNames() const
{
    return {{Qt::UserRole, "note"}};
}

QVariant EditorTabs::data(const QModelIndex &item, int role) const
{
    if (role != Qt::UserRole || !checkIndex(item, CheckIndexOption::IndexIsValid))
        return {};
    return QVariant::fromValue(static_cast<QObject *>(documents_.at(item.row())));
}

void EditorTabs::setCurrentIndex(int index)
{
    if (index < 0 || index >= documents_.size() || index == index_)
        return;
    index_ = index;
    emit currentChanged();
}

bool EditorTabs::modified() const
{
    return (pad_ && pad_->pending()) || nextModified(0) >= 0;
}

int EditorTabs::nextModified(int start) const
{
    for (int i = qMax(0, start); i < documents_.size(); ++i)
        if (documents_[i]->modified())
            return i;
    return -1;
}

void EditorTabs::updateText(int index, QObject *source)
{
    if (spelling_.formatting())
        return;
    auto *doc = document(source);
    auto *note = documents_.value(index);
    if (!note || !doc)
        return;
    // Qt's plain text conversion also replaces nonbreaking spaces. Only
    // convert the paragraph delimiters that the editor uses for newlines.
    auto text = doc->toRawText();
    note->setText(text.replace(QChar::ParagraphSeparator, u'\n'));
}

QPoint EditorTabs::cursorLocation(QObject *source, int position) const
{
    auto *doc = document(source);
    if (!doc || position < 0 || position >= doc->characterCount())
        return {1, 1};
    const auto line = doc->findBlock(position);
    return {position - line.position() + 1, line.blockNumber() + 1};
}

void EditorTabs::setLineSpacing(QObject *source, int percent)
{
    EditorSpacing::apply(document(source), percent);
}

int EditorTabs::lineCount(QObject *source) const
{
    auto *doc = document(source);
    return doc ? doc->blockCount() : 1;
}

int EditorTabs::lineStart(QObject *source, int number) const
{
    auto *doc = document(source);
    if (!doc || number < 1 || number > doc->blockCount())
        return -1;
    return doc->findBlockByNumber(number - 1).position();
}

QVariantMap EditorTabs::regularAppearance() const
{
    return displaySettings(appearance_.regular);
}

QVariantMap EditorTabs::codeAppearance() const
{
    return displaySettings(appearance_.code);
}

bool EditorTabs::setAppearancePreferences(const QVariantMap &regular, const QVariantMap &code)
{
    auto read = [](const QVariantMap &values, EditorAppearance &style) {
        if (values.value("family").typeId() != QMetaType::QString || values.value("wrap").typeId() != QMetaType::Bool)
            return false;
        style = {values.value("family").toString(), values.value("size").toInt(),
                 values.value("spacing").toInt(), values.value("wrap").toBool()};
        return true;
    };
    AppearancePreferences prefs;
    if (!read(regular, prefs.regular) || !read(code, prefs.code))
        return false;
    if (prefs == appearance_)
        return true;
    if (!openStore() || !store_.setAppearancePreferences(prefs))
        return false;
    appearance_ = prefs;
    emit appearanceChanged();
    return true;
}

bool EditorTabs::setCodePreferences(int width, bool spaces, bool automatic)
{
    const CodePreferences prefs{width, spaces, automatic};
    if (code_ == prefs)
        return true;
    if (!openStore() || !store_.setCodePreferences(prefs))
        return false;
    code_ = prefs;
    emit codePreferencesChanged();
    return true;
}

QVariantMap EditorTabs::statisticsPreferences() const
{
    return {{"words", indicators_.words}, {"characters", indicators_.characters},
            {"lines", indicators_.lines}, {"paragraphs", indicators_.paragraphs},
            {"readingTime", indicators_.readingTime}, {"wordsPerMinute", indicators_.wordsPerMinute}};
}

bool EditorTabs::setStatisticsPreferences(bool words, bool characters, bool lines,
                                         bool paragraphs, bool readingTime, int wordsPerMinute)
{
    const StatisticsPreferences prefs{words, characters, lines, paragraphs, readingTime, wordsPerMinute};
    if (indicators_ == prefs)
        return true;
    if (!openStore() || !store_.setStatisticsPreferences(prefs))
        return false;
    indicators_ = prefs;
    emit statisticsPreferencesChanged();
    return true;
}

QStringList EditorTabs::codeLanguages() const
{
    return CodeHighlighter::languages();
}

QString EditorTabs::setSyntax(QObject *source, bool enabled, const QUrl &url, const QString &choice, bool dark)
{
    auto *doc = document(source);
    if (!doc)
        return {};
    if (!enabled) {
        CodeHighlighter::disableSyntax(doc);
        return {};
    }
    auto *syntax = doc->findChild<CodeHighlighter *>(Qt::FindDirectChildrenOnly);
    if (!syntax)
        syntax = new CodeHighlighter(doc);
    return syntax->configure(url, choice, dark);
}

void EditorTabs::matchBrackets(QObject *source, int position)
{
    if (auto *doc = document(source))
        if (auto *syntax = doc->findChild<CodeHighlighter *>(Qt::FindDirectChildrenOnly))
            syntax->setCursorPosition(position);
}

QPoint EditorTabs::indent(QObject *source, int anchor, int position, int key, bool python)
{
    auto *doc = document(source);
    if (!doc || qMin(anchor, position) < 0 || qMax(anchor, position) >= doc->characterCount())
        return {anchor, position};
    QTextCursor cursor(doc);
    cursor.setPosition(anchor);
    cursor.setPosition(position, QTextCursor::KeepAnchor);
    using CodeIndent::Action;
    const auto action = key == Qt::Key_Tab ? Action::Indent
        : key == Qt::Key_Backtab ? Action::Unindent : Action::Newline;
    cursor = CodeIndent::apply(cursor, action, code_.width, code_.spaces, python);
    return {cursor.anchor(), cursor.position()};
}

bool EditorTabs::fail(const QString &message)
{
    error_ = message;
    emit errorChanged();
    return false;
}

void EditorTabs::clearError()
{
    if (!error_.isEmpty()) {
        error_.clear();
        emit errorChanged();
    }
    if (current())
        current()->clearError();
}

bool EditorTabs::hasRoom()
{
    return fileCount() < DraftStore::maxDrafts || fail(tr("Close a file tab before opening another document."));
}

int EditorTabs::fileCount() const
{
    return rowCount() - (pad_ ? 1 : 0);
}

bool EditorTabs::blankTab() const
{
    return !pad_ && rowCount() == 1 && !modified() && current()->fileUrl().isEmpty() && current()->noteId().isEmpty();
}

void EditorTabs::openScratchPad()
{
    clearError();
    if (pad_) {
        pad_->refresh();
        for (int i = 0; i < rowCount(); ++i) {
            if (documents_.at(i)->pad() == pad_) {
                setCurrentIndex(i);
                break;
            }
        }
        return;
    }
    const bool replaceBlank = blankTab();
    pad_ = new ScratchPad(this);
    connect(pad_, &ScratchPad::pendingChanged, this, &EditorTabs::modifiedChanged);
    append(new TextDocument(pad_, this));
    if (replaceBlank)
        closeTab(0);
}

bool EditorTabs::flushScratchPad()
{
    if (!pad_ || !pad_->pending() || pad_->flush())
        return true;
    openScratchPad();
    return false;
}

void EditorTabs::releasePad()
{
    pad_->disconnect(this);
    pad_->deleteLater();
    pad_ = nullptr;
    emit modifiedChanged();
}

TextDocument *EditorTabs::noteTab(const QString &id) const
{
    for (auto *doc : documents_)
        if (!id.isEmpty() && doc->noteId() == id)
            return doc;
    return nullptr;
}

void EditorTabs::showNote(const NoteLibrary::Note &note)
{
    const bool replaceBlank = blankTab();
    auto *doc = new TextDocument(this);
    doc->acceptNote(note);
    append(doc);
    if (replaceBlank)
        closeTab(0);
}

bool EditorTabs::openNote(const QString &id)
{
    clearError();
    if (auto *doc = noteTab(id)) {
        setCurrentIndex(documents_.indexOf(doc));
        const auto stored = library_.read(id);
        if (!stored || doc->savedNote().revision != stored->revision)
            fail(tr("This open tab no longer matches the stored note. Save any edits separately before reopening it."));
        return true;
    }
    if (!hasRoom() || (!library_.available() && !library_.open()))
        return false;
    const auto note = library_.read(id);
    if (!note || note->state == "deleting")
        return false;
    showNote(*note);
    return true;
}

bool EditorTabs::createNote(const QString &title, const QString &collection)
{
    clearError();
    if (!hasRoom() || (!library_.available() && !library_.open()))
        return false;
    const auto note = library_.create(title, {}, collection);
    if (!note)
        return false;
    showNote(*note);
    return true;
}

bool EditorTabs::saveToNotes(const QString &title, const QString &padRevision, const QString &collection)
{
    clearError();
    auto *doc = current();
    const bool copy = !doc->fileUrl().isEmpty() || (!doc->noteId().isEmpty() && doc->noteError().isEmpty());
    if (doc->pad() && !collection.isEmpty())
        return fail(tr("Scratch Pad can only be saved on this computer."));
    if (!doc->noteId().isEmpty() && !doc->noteError().isEmpty() && !collection.isEmpty())
        return fail(tr("Keep the unsaved version on this computer first."));
    if ((copy || doc->pad()) && !hasRoom())
        return false;
    if (doc->pad()) {
        pad_->refresh();
        if (padRevision.isEmpty() || pad_->pending() || !pad_->hasText() || pad_->revision() != padRevision)
            return fail(tr("Scratch Pad changed. Review it and choose Save to Notes again."));
    }
    if (!library_.available() && !library_.open())
        return false;
    const auto note = library_.create(title, doc->text(), collection);
    if (!note)
        return false;

    // Only retire a draft or clear a shared pad after the new copy is durable.
    // Named files retain their own tab, unsaved edits and recovery record.
    if (copy) {
        showNote(*note);
    } else {
        const bool fromPad = doc->pad();
        if (doc->modified() && doc->noteId().isEmpty() && !forgetDraft(doc)) {
            fail(tr("Note saved. The original draft is still open because its recovery copy could not be removed."));
            return true;
        }
        doc->acceptNote(*note);
        if (fromPad) {
            if (!pad_->clear(padRevision))
                fail(tr("Note saved. Scratch Pad could not be cleared. Reopen it to review the latest text."));
            releasePad();
        }
    }
    return true;
}

bool EditorTabs::writeNote(TextDocument *doc, const NoteLibrary::Note &note)
{
    const auto saved = library_.update(note);
    if (!saved)
        return false;
    if (doc)
        doc->acceptNote(*saved);
    return true;
}

bool EditorTabs::flushNotes(int index, bool retry)
{
    bool saved = true;
    for (auto *doc : documents_) {
        if (index >= 0 && doc != documents_.value(index))
            continue;
        if (!dirtyNotes_.contains(doc)) {
            if (retry) typing_.remove(doc); // Save marks even an already autosaved revision.
            continue;
        }
        // A timer or focus change must not commit an edit while the user
        // is deciding whether to discard it after a failed save.
        if (!retry && !doc->noteError().isEmpty()) {
            saved = false;
            continue;
        }
        auto note = doc->savedNote();
        note.text = doc->text();
        auto typing = typing_.value(doc);
        const auto updated = note.collection.isEmpty()
            ? library_.write(note, false, false, {}, &typing) : library_.update(note);
        if (updated) {
            if (retry || !note.collection.isEmpty())
                typing_.remove(doc);
            else
                typing_.insert(doc, typing);
            doc->acceptNote(*updated);
        } else {
            doc->setNoteError(library_.error());
            library_.clearError();
            saved = false;
        }
    }
    return saved;
}

// A modal confirmation must apply to the exact revision the user saw.
// Flush any pending typing before capturing that revision.
QString EditorTabs::prepareNote(const QString &id, const QString &revision)
{
    clearError();
    auto *doc = noteTab(id);
    if (!doc)
        return revision;
    if (doc->savedNote().revision != revision) {
        fail(tr("This tab has an older version. Close it and reopen the note first."));
        return {};
    }
    return flushNotes(documents_.indexOf(doc)) ? doc->savedNote().revision : QString{};
}

bool EditorTabs::updateNote(const QString &id, const QString &revision, const QString &title, std::optional<bool> pinned)
{
    clearError();
    auto *doc = noteTab(id);
    auto note = doc ? std::optional(doc->savedNote()) : library_.read(id);
    if (!note)
        return false;
    if (note->revision != revision)
        return fail(tr("The note changed. Review it and try again."));
    if (doc)
        note->text = doc->text();
    if (pinned)
        note->pinned = *pinned;
    else
        note->title = title;
    return writeNote(doc, *note);
}

bool EditorTabs::renameNote(const QString &id, const QString &revision, const QString &title)
{
    return updateNote(id, revision, title, {});
}

bool EditorTabs::pinNote(const QString &id, const QString &revision, bool pinned)
{
    return updateNote(id, revision, {}, pinned);
}

bool EditorTabs::deleteNote(const QString &id, const QString &revision)
{
    clearError();
    auto *doc = noteTab(id);
    if (doc && (doc->modified() || doc->savedNote().revision != revision))
        return fail(tr("The note changed. Review it before deleting."));
    if (!library_.remove(id, revision))
        return false;
    if (doc) {
        if (rowCount() == 1)
            newTab();
        closeTab(documents_.indexOf(doc));
    }
    return true;
}

void EditorTabs::append(TextDocument *note)
{
    connect(note, &TextDocument::modifiedChanged, this, &EditorTabs::modifiedChanged);
    connect(note, &TextDocument::textChanged, this, [this, note] { scheduleRecovery(note); });
    connect(note, &TextDocument::modifiedChanged, this, [this, note] {
        if (!note->modified()) {
            dirtyNotes_.remove(note);
            if (note->noteId().isEmpty())
                forgetDraft(note);
        }
    });
    const int index = rowCount();
    beginInsertRows({}, index, index);
    documents_.append(note);
    endInsertRows();
    emit countChanged();
    setCurrentIndex(index);
}

void EditorTabs::newTab()
{
    clearError();
    if (hasRoom())
        append(new TextDocument(this));
}

int EditorTabs::indexOf(const QUrl &url) const
{
    if (!url.isLocalFile() || url.toLocalFile().isEmpty())
        return -1;
    const QFileInfo file(url.toLocalFile());
    for (int i = 0; i < documents_.size(); ++i) {
        const auto other = documents_[i]->fileUrl();
        if (!other.isEmpty() && (url == other || file == QFileInfo(other.toLocalFile())))
            return i;
    }
    return -1;
}

bool EditorTabs::openFile(const QUrl &url)
{
    clearError();
    const int existing = indexOf(url);
    if (existing >= 0) {
        setCurrentIndex(existing);
        return true;
    }
    if (!hasRoom())
        return false;
    auto *note = new TextDocument(this);
    if (!note->open(url)) {
        const auto message = note->error();
        delete note;
        return fail(message);
    }
    const bool replaceBlank = blankTab();
    append(note);
    if (replaceBlank)
        closeTab(0);
    return true;
}

bool EditorTabs::saveAs(const QUrl &url, bool overwrite, const QString &padRevision)
{
    clearError();
    const int other = indexOf(url);
    if (other >= 0 && other != index_)
        return fail(tr("That file is open in another tab. Choose a different name."));
    if (!current()->noteId().isEmpty())
        flushNotes(index_); // Save As can still rescue a conflicting note to a separate file.
    if (!current()->pad())
        return current()->saveAs(url, overwrite);
    if (fileCount() >= DraftStore::maxDrafts)
        return fail(tr("Close a file tab before saving Scratch Pad as a document."));

    // The widget on another monitor can change the note while a file dialog
    // or replacement confirmation is open. Never save a different version.
    if (!padRevision.isEmpty()) {
        pad_->refresh();
        if (pad_->pending() || pad_->revision() != padRevision)
            return fail(tr("Scratch Pad changed. Review the latest note and choose Save As again."));
    }
    if (!current()->saveAs(url, overwrite))
        return false;

    // Saving an uncommitted edit during a conflict rescues the local text
    // to a file without touching the shared copy.
    if (padRevision.isEmpty()) {
        pad_->reload();
    } else if (!pad_->clear(padRevision)) {
        fail(tr("The file was saved. Scratch Pad could not be cleared. Reopen it to review the note."));
    }
    releasePad();
    return true;
}

bool EditorTabs::closeTab(int index, bool discard)
{
    if (index < 0 || index >= rowCount() || rowCount() == 1)
        return false;
    if (!discard && !flushNotes(index))
        return false;
    if (documents_.at(index)->pad() && !flushScratchPad())
        return false;
    if (!forgetDraft(documents_.at(index)))
        return false;
    beginRemoveRows({}, index, index);
    auto *doc = documents_.takeAt(index);
    dirtyNotes_.remove(doc);
    typing_.remove(doc);
    if (index < index_ || index_ == rowCount())
        --index_;
    endRemoveRows();
    doc->disconnect(this);
    doc->deleteLater();
    if (doc->pad())
        releasePad();
    emit countChanged();
    emit currentChanged();
    emit modifiedChanged();
    return true;
}

} // namespace HyprShelld
