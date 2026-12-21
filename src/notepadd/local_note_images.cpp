#include "local_note_images.h"
#include "note_image_export.h"

#include <QClipboard>
#include <QDragEnterEvent>
#include <QFutureWatcher>
#include <QGuiApplication>
#include <QMimeData>
#include <QtConcurrentRun>

namespace HyprShelld {
namespace {
bool local(const TextDocument *doc)
{
    return doc && !doc->noteId().isEmpty() && doc->collection().isEmpty() && !doc->lockedNote();
}
} // namespace

LocalNoteImages::LocalNoteImages(QQuickItem *parent) : QQuickItem(parent)
{
    setFlag(ItemAcceptsDrops);
}

void LocalNoteImages::setTabs(EditorTabs *tabs)
{
    if (tabs_ == tabs)
        return;
    if (tabs_) {
        disconnect(tabs_, nullptr, this, nullptr);
        disconnect(tabs_->history(), nullptr, this, nullptr);
    }
    tabs_ = tabs;
    if (tabs_) {
        connect(tabs_, &EditorTabs::currentChanged, this, &LocalNoteImages::select);
        connect(tabs_->history(), &NoteHistory::picturesReplaced, this, [this] {
            // A restore can replace pictures without changing their count.
            currentId_.clear();
            refresh();
        });
    }
    select();
    emit tabsChanged();
}

void LocalNoteImages::select()
{
    disconnect(sync_);
    if (tabs_ && tabs_->current())
        sync_ = connect(tabs_->current(), &TextDocument::syncChanged, this, &LocalNoteImages::refresh);
    refresh();
}

void LocalNoteImages::refresh()
{
    const auto *doc = tabs_ ? tabs_->current() : nullptr;
    const auto id = local(doc) ? doc->noteId() : QString{};
    const int count = id.isEmpty() ? 0 : doc->localImageCount();
    // Text autosaves should not restart thumbnail decoding or close the viewer.
    if (currentId_ == id && count_ == count)
        return;
    endDrag();
    clearError();
    dismissExport();
    currentId_ = id;
    count_ = count;
    emit availableChanged();
    if (!count)
        return preview_.clear();
    const auto images = tabs_->library()->localImages(id, doc->noteRevision());
    if (!images) {
        preview_.clear();
        fail(tabs_->library()->error());
        tabs_->library()->clearError();
        return;
    }
    preview_.loadLocal(*images);
}

void LocalNoteImages::clearError()
{
    if (!error_.isEmpty()) {
        error_.clear();
        emit errorChanged();
    }
}

bool LocalNoteImages::fail(const QString &message)
{
    error_ = message;
    emit errorChanged();
    return false;
}

bool LocalNoteImages::addFiles(const QString &noteId, const QList<QUrl> &urls)
{
    NoteImageImport::Source source;
    source.urls = urls;
    return begin(noteId, std::move(source));
}

bool LocalNoteImages::paste(bool explicitRequest)
{
    if (!available())
        return false;
    const auto id = currentId_;
    const auto *clipboard = QGuiApplication::clipboard();
    const auto *data = clipboard ? clipboard->mimeData() : nullptr;
    auto source = data ? NoteImageImport::fromMime(*data) : std::nullopt;
    if (!source) {
        if (explicitRequest)
            fail(tr("Copy an image or a local picture file first."));
        return false;
    }
    // Consume an image paste even if import fails. Never fall through to
    // inserting a clipboard filename over the selected text.
    begin(id, std::move(*source));
    return true;
}

bool LocalNoteImages::begin(const QString &noteId, NoteImageImport::Source source)
{
    if (!available() || currentId_ != noteId)
        return fail(tr("Reopen the local note before adding images."));
    if (busy())
        return fail(tr("Wait for the current images to finish saving."));
    if (source.urls.isEmpty() && source.bytes.isEmpty() && source.pixels.isNull())
        return fail(tr("Choose an image to add."));
    if (count_ + qMax<qsizetype>(1, source.urls.size()) > NoteLibrary::maxImages)
        return fail(tr("A local note can hold up to %1 images.").arg(NoteLibrary::maxImages));

    clearError();
    const QPointer<TextDocument> target(tabs_->current());
    importing_ = true;
    emit busyChanged();
    auto *watcher = new QFutureWatcher<NoteImageImport::Result>(this);
    connect(watcher, &QFutureWatcher<NoteImageImport::Result>::finished, this, [this, watcher, target, noteId] {
        watcher->deleteLater();
        const auto result = watcher->result();
        if (!result.error.isEmpty())
            fail(result.error);
        else
            commit(target, noteId, [&](NoteLibrary &library, const QString &revision) {
                return library.addImages(noteId, revision, result.images);
            });
        importing_ = false;
        emit busyChanged();
    });
    watcher->setFuture(QtConcurrent::run(&NoteImageImport::read, std::move(source)));
    return true;
}

bool LocalNoteImages::removeImage(const QString &noteId, const QString &imageId)
{
    if (!available() || currentId_ != noteId || imageId.isEmpty() || busy())
        return fail(tr("Review the current note before removing an image."));
    return commit(tabs_->current(), noteId, [&](NoteLibrary &library, const QString &revision) {
        return library.removeImage(noteId, revision, imageId);
    });
}

bool LocalNoteImages::moveImage(const QString &noteId, const QString &imageId, int toIndex)
{
    const int from = preview_.localIndex(imageId);
    if (busy() || !available() || currentId_ != noteId || from < 0 || toIndex < 0 || toIndex >= count_)
        return fail(tr("Review the current note before moving an image."));
    if (!commit(tabs_->current(), noteId, [&](NoteLibrary &library, const QString &revision) {
            return library.moveImage(noteId, revision, imageId, toIndex);
        }))
        return false;
    // Saving can synchronously switch which note the gallery is displaying.
    if (preview_.localIndex(imageId) == from)
        preview_.moveLocalImage(from, toIndex);
    return true;
}

bool LocalNoteImages::setCaption(const QString &noteId, const QString &imageId, const QString &caption)
{
    const int index = preview_.localIndex(imageId);
    if (busy() || !available() || currentId_ != noteId || index < 0)
        return fail(tr("Review the current note before changing a caption."));
    if (!commit(tabs_->current(), noteId, [&](NoteLibrary &library, const QString &revision) {
            return library.setImageCaption(noteId, revision, imageId, caption);
        }))
        return false;
    if (preview_.localIndex(imageId) == index)
        preview_.setLocalCaption(index, caption.trimmed());
    return true;
}

bool LocalNoteImages::commit(TextDocument *doc, const QString &id, const Edit &edit)
{
    // A file read may finish after a tab switch. Only the original open
    // document can receive the result, even if a tab index has been reused.
    if (!tabs_ || !local(doc) || tabs_->noteTab(id) != doc)
        return fail(tr("The destination note closed or changed. No images were added."));
    clearError();
    dismissExport();
    const auto revision = tabs_->prepareNote(id, doc->noteRevision());
    if (revision.isEmpty())
        return fail(tr("Save the note text before changing its images."));
    auto *library = tabs_->library();
    const auto updated = edit(*library, revision);
    if (!updated) {
        const auto message = library->error();
        library->clearError();
        return fail(message);
    }
    doc->acceptNote(*updated);
    return true;
}

void LocalNoteImages::dismissExport()
{
    if (!exportedFolder_.isEmpty()) {
        exportedFolder_.clear();
        emit exportedFolderChanged();
    }
}

bool LocalNoteImages::exportAll(const QString &noteId, const QUrl &parent)
{
    dismissExport();
    if (!tabs_ || !count_ || busy() || noteId != currentId_ || !local(tabs_->current()))
        return fail(tr("Reopen the local note before exporting its pictures."));
    clearError();
    // Capture a single revision. The worker never touches the tab, preview or database.
    auto *library = tabs_->library();
    auto images = library->localImages(noteId, tabs_->current()->noteRevision());
    if (!images) {
        const auto message = library->error();
        library->clearError();
        return fail(message);
    }
    exporting_ = true;
    emit busyChanged();
    auto *watcher = new QFutureWatcher<NoteImageExport::Result>(this);
    connect(watcher, &QFutureWatcher<NoteImageExport::Result>::finished, this, [this, watcher] {
        watcher->deleteLater();
        const auto result = watcher->result();
        exporting_ = false;
        if (!result.error.isEmpty())
            fail(result.error);
        else {
            exportedFolder_ = result.folderName;
            emit exportedFolderChanged();
        }
        emit busyChanged();
    });
    watcher->setFuture(QtConcurrent::run(&NoteImageExport::saveAll, parent, std::move(*images)));
    return true;
}

void LocalNoteImages::dragEnterEvent(QDragEnterEvent *event)
{
    const auto *data = event->mimeData();
    if (!available() || busy() || !(event->possibleActions() & Qt::CopyAction)
        || (!data->hasImage() && !data->hasUrls() && !data->hasFormat("image/png")
            && !data->hasFormat("image/jpeg") && !data->hasFormat("image/webp"))) {
        event->ignore();
        return;
    }
    dragId_ = currentId_;
    emit draggingChanged();
    event->setDropAction(Qt::CopyAction);
    event->accept();
}

void LocalNoteImages::dragMoveEvent(QDragMoveEvent *event)
{
    if (!dragging() || !(event->possibleActions() & Qt::CopyAction))
        return event->ignore();
    event->setDropAction(Qt::CopyAction);
    event->accept();
}

void LocalNoteImages::endDrag()
{
    if (dragging()) {
        dragId_.clear();
        emit draggingChanged();
    }
}

void LocalNoteImages::dragLeaveEvent(QDragLeaveEvent *)
{
    endDrag();
}

void LocalNoteImages::dropEvent(QDropEvent *event)
{
    const auto id = dragId_;
    endDrag();
    event->ignore();
    if (id.isEmpty() || !(event->possibleActions() & Qt::CopyAction))
        return;
    auto source = NoteImageImport::fromMime(*event->mimeData());
    if (!source)
        fail(tr("Drop a PNG, JPEG or supported WebP image from this computer."));
    else if (begin(id, std::move(*source))) {
        event->setDropAction(Qt::CopyAction);
        event->accept();
    }
}

} // namespace HyprShelld
