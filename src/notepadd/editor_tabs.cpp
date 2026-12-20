#include "editor_tabs.h"

#include <QFileInfo>
#include <QQuickTextDocument>
#include <QTextDocument>
#include <QTextBlock>

namespace HyprShelld {

EditorTabs::EditorTabs(QObject *parent) : QAbstractListModel(parent)
{
    newTab();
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
    return nextModified(0) >= 0;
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
    auto *quick = qobject_cast<QQuickTextDocument *>(source);
    auto *note = documents_.value(index);
    if (!note || !quick || !quick->textDocument())
        return;
    // Qt's plain text conversion also replaces nonbreaking spaces. Only
    // convert the paragraph delimiters that the editor uses for newlines.
    auto text = quick->textDocument()->toRawText();
    note->setText(text.replace(QChar::ParagraphSeparator, u'\n'));
}

QPoint EditorTabs::cursorLocation(QObject *source, int position) const
{
    auto *quick = qobject_cast<QQuickTextDocument *>(source);
    if (!quick || !quick->textDocument())
        return {1, 1};
    const auto line = quick->textDocument()->findBlock(position);
    return {position - line.position() + 1, line.blockNumber() + 1};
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
    return documents_.size() < 24 || fail(tr("Close a tab before opening another document."));
}

void EditorTabs::append(TextDocument *note)
{
    connect(note, &TextDocument::modifiedChanged, this, &EditorTabs::modifiedChanged);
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
    const bool replaceBlank = rowCount() == 1 && !modified() && current()->fileUrl().isEmpty();
    append(note);
    if (replaceBlank)
        closeTab(0);
    return true;
}

bool EditorTabs::exists(const QUrl &url) const
{
    return url.isLocalFile() && QFileInfo::exists(url.toLocalFile());
}

bool EditorTabs::saveAs(const QUrl &url, bool overwrite)
{
    clearError();
    const int other = indexOf(url);
    if (other >= 0 && other != index_)
        return fail(tr("That file is open in another tab. Choose a different name."));
    return current()->saveAs(url, overwrite);
}

void EditorTabs::closeTab(int index)
{
    if (index < 0 || index >= rowCount() || rowCount() == 1)
        return;
    beginRemoveRows({}, index, index);
    auto *doc = documents_.takeAt(index);
    if (index < index_ || index_ == rowCount())
        --index_;
    endRemoveRows();
    doc->deleteLater();
    emit countChanged();
    emit currentChanged();
    emit modifiedChanged();
}

} // namespace HyprShelld
