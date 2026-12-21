#pragma once

#include "editor_tabs.h"
#include "note_image_import.h"
#include "note_preview.h"

#include <QPointer>
#include <QQuickItem>

#include <functional>

namespace HyprShelld {

class LocalNoteImages : public QQuickItem {
    Q_OBJECT
    Q_PROPERTY(EditorTabs *tabs READ tabs WRITE setTabs NOTIFY tabsChanged)
    Q_PROPERTY(NotePreview *preview READ preview CONSTANT)
    Q_PROPERTY(bool available READ available NOTIFY availableChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(bool exporting READ exporting NOTIFY busyChanged)
    Q_PROPERTY(QString exportedFolder READ exportedFolder NOTIFY exportedFolderChanged)
    Q_PROPERTY(bool dragging READ dragging NOTIFY draggingChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)

public:
    explicit LocalNoteImages(QQuickItem *parent = nullptr);
    EditorTabs *tabs() const { return tabs_; }
    void setTabs(EditorTabs *tabs);
    NotePreview *preview() { return &preview_; }
    bool available() const { return !currentId_.isEmpty(); }
    bool busy() const { return importing_ || exporting_; }
    bool exporting() const { return exporting_; }
    QString exportedFolder() const { return exportedFolder_; }
    bool dragging() const { return !dragId_.isEmpty(); }
    QString error() const { return error_; }

    Q_INVOKABLE bool addFiles(const QString &noteId, const QList<QUrl> &urls);
    Q_INVOKABLE bool paste(bool explicitRequest = false);
    Q_INVOKABLE bool removeImage(const QString &noteId, const QString &imageId);
    Q_INVOKABLE bool moveImage(const QString &noteId, const QString &imageId, int toIndex);
    Q_INVOKABLE bool setCaption(const QString &noteId, const QString &imageId, const QString &caption);
    Q_INVOKABLE bool exportAll(const QString &noteId, const QUrl &parent);
    Q_INVOKABLE void dismissExport();
    Q_INVOKABLE void clearError();

signals:
    void tabsChanged();
    void availableChanged();
    void busyChanged();
    void exportedFolderChanged();
    void draggingChanged();
    void errorChanged();

protected:
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragLeaveEvent(QDragLeaveEvent *event) override;
    void dragMoveEvent(QDragMoveEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    void select();
    void refresh();
    bool begin(const QString &noteId, NoteImageImport::Source source);
    using Edit = std::function<std::optional<NoteLibrary::Note>(NoteLibrary &, const QString &)>;
    bool commit(TextDocument *doc, const QString &id, const Edit &edit);
    bool fail(const QString &message);
    void endDrag();

    QPointer<EditorTabs> tabs_;
    QMetaObject::Connection sync_;
    NotePreview preview_;
    QString currentId_, dragId_, error_;
    int count_ = 0;
    bool importing_ = false;
    bool exporting_ = false;
    QString exportedFolder_;
};

} // namespace HyprShelld
