#pragma once

#include "text_document.h"
#include "draft_store.h"

#include <QAbstractListModel>
#include <QPoint>
#include <QSet>
#include <QTimer>

namespace HyprShelld {

class EditorTabs final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
    Q_PROPERTY(int currentIndex READ currentIndex WRITE setCurrentIndex NOTIFY currentChanged)
    Q_PROPERTY(QObject *current READ current NOTIFY currentChanged)
    Q_PROPERTY(bool modified READ modified NOTIFY modifiedChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(bool recoveryEnabled READ recoveryEnabled NOTIFY recoveryChanged)
    Q_PROPERTY(bool recoveryPending READ recoveryPending NOTIFY recoveryChanged)
    Q_PROPERTY(QString recoveryError READ recoveryError NOTIFY recoveryChanged)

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
    void startRecovery();
    bool recoveryEnabled() const { return recoveryEnabled_; }
    bool recoveryPending() const { return !pending_.isEmpty(); }
    QString recoveryError() const { return recoveryError_; }
    Q_INVOKABLE bool setRecoveryEnabled(bool enabled);
    Q_INVOKABLE bool flushRecovery();
    Q_INVOKABLE bool discardRecovery();

    Q_INVOKABLE void newTab();
    Q_INVOKABLE void openScratchPad();
    Q_INVOKABLE bool flushScratchPad();
    Q_INVOKABLE bool openFile(const QUrl &url);
    Q_INVOKABLE bool closeTab(int index);
    Q_INVOKABLE bool saveAs(const QUrl &url, bool overwrite, const QString &padRevision = {});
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
    void recoveryChanged();

private:
    bool hasRoom();
    bool blankTab() const;
    int fileCount() const;
    void releasePad();
    int indexOf(const QUrl &url) const;
    void append(TextDocument *note);
    bool fail(const QString &message);
    void scheduleRecovery(TextDocument *doc);
    bool forgetDraft(TextDocument *doc);
    bool reportRecovery(const QString &error = {});
    bool openStore();
    QList<TextDocument *> documents_;
    ScratchPad *pad_ = nullptr;
    int index_ = -1;
    QString error_;
    DraftStore store_;
    QTimer idle_, deadline_;
    bool started_ = false;
    bool recoveryEnabled_ = true;
    QString recoveryError_;
    QString restoreWarning_;
    int retained_ = 0;
    qint64 nextId_ = 1;
    QHash<TextDocument *, qint64> stored_;
    QSet<TextDocument *> pending_;
};

} // namespace HyprShelld
