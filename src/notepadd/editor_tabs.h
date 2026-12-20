#pragma once

#include "text_document.h"

#include <QAbstractListModel>
#include <QPoint>

namespace HyprShelld {

class EditorTabs final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
    Q_PROPERTY(int currentIndex READ currentIndex WRITE setCurrentIndex NOTIFY currentChanged)
    Q_PROPERTY(QObject *current READ current NOTIFY currentChanged)
    Q_PROPERTY(bool modified READ modified NOTIFY modifiedChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)

public:
    explicit EditorTabs(QObject *parent = nullptr);
    int rowCount(const QModelIndex &parent = {}) const override;
    QHash<int, QByteArray> roleNames() const override;
    QVariant data(const QModelIndex &index, int role) const override;
    int currentIndex() const { return index_; }
    void setCurrentIndex(int index);
    TextDocument *current() const { return documents_.value(index_); }
    bool modified() const;
    QString error() const { return error_; }

    Q_INVOKABLE void newTab();
    Q_INVOKABLE bool openFile(const QUrl &url);
    Q_INVOKABLE void closeTab(int index);
    Q_INVOKABLE bool saveAs(const QUrl &url, bool overwrite);
    Q_INVOKABLE bool exists(const QUrl &url) const;
    Q_INVOKABLE void clearError();
    Q_INVOKABLE void updateText(int index, QObject *source);
    Q_INVOKABLE QPoint cursorLocation(QObject *source, int position) const;
    Q_INVOKABLE int nextModified(int start) const;

signals:
    void countChanged();
    void currentChanged();
    void modifiedChanged();
    void errorChanged();

private:
    bool hasRoom();
    int indexOf(const QUrl &url) const;
    void append(TextDocument *note);
    bool fail(const QString &message);
    QList<TextDocument *> documents_;
    int index_ = -1;
    QString error_;
};

} // namespace HyprShelld
