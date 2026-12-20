#include "editor_tabs.h"
#include "code_highlighter.h"
#include "code_indent.h"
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
}

EditorTabs::EditorTabs(QObject *parent) : QAbstractListModel(parent)
{
    idle_.setInterval(500);
    deadline_.setInterval(3000);
    for (auto *timer : {&idle_, &deadline_}) {
        timer->setSingleShot(true);
        connect(timer, &QTimer::timeout, this, &EditorTabs::flushRecovery);
    }
    newTab();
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
    if (!started_ || !recoveryEnabled_ || !doc->modified())
        return;
    const bool first = pending_.isEmpty();
    pending_.insert(doc);
    idle_.start();
    if (!deadline_.isActive())
        deadline_.start();
    if (first)
        emit recoveryChanged();
}

bool EditorTabs::flushRecovery()
{
    const bool padSaved = !pad_ || !pad_->pending() || pad_->flush();
    idle_.stop();
    deadline_.stop();
    if (!started_)
        return padSaved;
    if (!openStore())
        return false;
    if (!recoveryEnabled_ || pending_.isEmpty())
        return reportRecovery() && padSaved;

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
    return reportRecovery() && padSaved;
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
            if (!doc->modified())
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

QStringList EditorTabs::codeLanguages() const
{
    return CodeHighlighter::languages();
}

QString EditorTabs::setSyntax(QObject *source, bool enabled, const QUrl &url, const QString &choice, bool dark)
{
    auto *doc = document(source);
    if (!doc)
        return {};
    auto *syntax = doc->findChild<CodeHighlighter *>(Qt::FindDirectChildrenOnly);
    if (!enabled) {
        delete syntax;
        return {};
    }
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
    return !pad_ && rowCount() == 1 && !modified() && current()->fileUrl().isEmpty();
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

void EditorTabs::append(TextDocument *note)
{
    connect(note, &TextDocument::modifiedChanged, this, &EditorTabs::modifiedChanged);
    connect(note, &TextDocument::textChanged, this, [this, note] { scheduleRecovery(note); });
    connect(note, &TextDocument::modifiedChanged, this, [this, note] {
        if (!note->modified())
            forgetDraft(note);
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

bool EditorTabs::exists(const QUrl &url) const
{
    return url.isLocalFile() && QFileInfo::exists(url.toLocalFile());
}

bool EditorTabs::saveAs(const QUrl &url, bool overwrite, const QString &padRevision)
{
    clearError();
    const int other = indexOf(url);
    if (other >= 0 && other != index_)
        return fail(tr("That file is open in another tab. Choose a different name."));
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

bool EditorTabs::closeTab(int index)
{
    if (index < 0 || index >= rowCount() || rowCount() == 1)
        return false;
    if (documents_.at(index)->pad() && !flushScratchPad())
        return false;
    if (!forgetDraft(documents_.at(index)))
        return false;
    beginRemoveRows({}, index, index);
    auto *doc = documents_.takeAt(index);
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
