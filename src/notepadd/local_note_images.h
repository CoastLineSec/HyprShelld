#pragma once

#include "editor_tabs.h"
#include "note_image_import.h"
#include "note_preview.h"

#include <QPointer>
#include <QQuickItem>

namespace HyprShelld {

class LocalNoteImages : public QQuickItem {
    Q_OBJECT
    Q_PROPERTY(EditorTabs *tabs READ tabs WRITE setTabs NOTIFY tabsChanged)
    Q_PROPERTY(NotePreview *preview READ preview CONSTANT)
    Q_PROPERTY(bool available READ available NOTIFY availableChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(bool dragging READ dragging NOTIFY draggingChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)

public:
    explicit LocalNoteImages(QQuickItem *parent = nullptr);
    EditorTabs *tabs() const { return tabs_; }
    void setTabs(EditorTabs *tabs);
    NotePreview *preview() { return &preview_; }
    bool available() const { return !currentId_.isEmpty(); }
    bool busy() const { return busy_; }
    bool dragging() const { return !dragId_.isEmpty(); }
    QString error() const { return error_; }

    Q_INVOKABLE bool addFiles(const QString &noteId, const QList<QUrl> &urls);
    Q_INVOKABLE bool paste(bool explicitRequest = false);
    Q_INVOKABLE bool removeImage(const QString &noteId, const QString &imageId);
    Q_INVOKABLE void clearError();

signals:
    void tabsChanged();
    void availableChanged();
    void busyChanged();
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
    bool commit(TextDocument *doc, const QString &id, const QList<NoteLibrary::Image> &images,
                const QString &removeId);
    bool fail(const QString &message);
    void endDrag();

    QPointer<EditorTabs> tabs_;
    QMetaObject::Connection sync_;
    NotePreview preview_;
    QString currentId_, dragId_, error_;
    int count_ = 0;
    bool busy_ = false;
};

} // namespace HyprShelld
