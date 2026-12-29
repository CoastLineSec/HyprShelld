#pragma once

#include "text_document.h"
#include "draft_store.h"
#include "note_sync.h"
#include "note_backup.h"
#include "note_history.h"
#include "editor_find.h"
#include "editor_print.h"
#include "editor_spelling.h"
#include "editor_statistics.h"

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
    Q_PROPERTY(NoteLibrary *library READ library CONSTANT)
    Q_PROPERTY(NoteSync *noteSync READ noteSync CONSTANT)
    Q_PROPERTY(NoteBackup *backup READ backup CONSTANT)
    Q_PROPERTY(NoteHistory *history READ history CONSTANT)
    Q_PROPERTY(EditorFind *finder READ finder CONSTANT)
    Q_PROPERTY(EditorPrint *printing READ printing CONSTANT)
    Q_PROPERTY(EditorSpelling *spelling READ spelling CONSTANT)
    Q_PROPERTY(EditorStatistics *statistics READ statistics CONSTANT)
    Q_PROPERTY(QVariantMap statisticsPreferences READ statisticsPreferences NOTIFY statisticsPreferencesChanged)
    Q_PROPERTY(bool modified READ modified NOTIFY modifiedChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(bool recoveryEnabled READ recoveryEnabled NOTIFY recoveryChanged)
    Q_PROPERTY(bool recoveryPending READ recoveryPending NOTIFY recoveryChanged)
    Q_PROPERTY(QString recoveryError READ recoveryError NOTIFY recoveryChanged)
    Q_PROPERTY(QVariantMap regularAppearance READ regularAppearance NOTIFY appearanceChanged)
    Q_PROPERTY(QVariantMap codeAppearance READ codeAppearance NOTIFY appearanceChanged)
    Q_PROPERTY(int tabWidth READ tabWidth NOTIFY codePreferencesChanged)
    Q_PROPERTY(bool indentSpaces READ indentSpaces NOTIFY codePreferencesChanged)
    Q_PROPERTY(bool autoIndent READ autoIndent NOTIFY codePreferencesChanged)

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

    QVariantMap regularAppearance() const;
    QVariantMap codeAppearance() const;
    Q_INVOKABLE bool setAppearancePreferences(const QVariantMap &regular, const QVariantMap &code);

    int tabWidth() const { return code_.width; }
    bool indentSpaces() const { return code_.spaces; }
    bool autoIndent() const { return code_.autoIndent; }
    Q_INVOKABLE bool setCodePreferences(int width, bool spaces, bool automatic);
    Q_INVOKABLE QStringList codeLanguages() const;
    Q_INVOKABLE QString setSyntax(QObject *source, bool enabled, const QUrl &url, const QString &choice, bool dark);
    Q_INVOKABLE void matchBrackets(QObject *source, int position);
    Q_INVOKABLE QVariantMap markdownPreview(bool dark) const;
    Q_INVOKABLE QVariantList readingPreview(bool dark) const;
    Q_INVOKABLE bool replaceNoteRange(QObject *source, int start, int end, const QString &text);
    Q_INVOKABLE int lineCount(QObject *source) const;
    Q_INVOKABLE void setLineSpacing(QObject *source, int percent);
    Q_INVOKABLE int lineStart(QObject *source, int number) const;
    Q_INVOKABLE QPoint indent(QObject *source, int anchor, int position, int key, bool python);

    Q_INVOKABLE void newTab();
    Q_INVOKABLE void openScratchPad();
    Q_INVOKABLE bool flushScratchPad();
    NoteLibrary *library() { return &library_; }
    NoteBackup *backup() { return &backup_; }
    NoteHistory *history() { return &history_; }
    EditorFind *finder() { return &finder_; }
    EditorPrint *printing() { return &printing_; }
    EditorSpelling *spelling() { return &spelling_; }
    EditorStatistics *statistics() { return &statistics_; }
    QVariantMap statisticsPreferences() const;
    Q_INVOKABLE bool setStatisticsPreferences(bool words, bool characters, bool lines,
                                              bool paragraphs, bool readingTime, int wordsPerMinute);
    NoteSync *noteSync() { return &sync_; }
    Q_INVOKABLE bool createNote(const QString &title, const QString &collection = {});
    Q_INVOKABLE bool saveToNotes(const QString &title, const QString &padRevision = {}, const QString &collection = {});
    Q_INVOKABLE bool openNote(const QString &id);
    Q_INVOKABLE bool flushNotes(int index = -1, bool retry = true);
    Q_INVOKABLE QString prepareNote(const QString &id, const QString &revision);
    Q_INVOKABLE bool renameNote(const QString &id, const QString &revision, const QString &title);
    Q_INVOKABLE bool pinNote(const QString &id, const QString &revision, bool pinned);
    Q_INVOKABLE bool deleteNote(const QString &id, const QString &revision);
    Q_INVOKABLE bool openFile(const QUrl &url);
    Q_INVOKABLE bool closeTab(int index, bool discard = false);
    Q_INVOKABLE bool saveAs(const QUrl &url, bool overwrite, const QString &padRevision = {});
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
    void appearanceChanged();
    void codePreferencesChanged();
    void statisticsPreferencesChanged();

private:
    friend class NoteSync;
    friend class EditorSpelling;
    friend class EditorPrint;
    friend class NoteBackup;
    friend class NoteHistory;
    friend class LocalNoteImages;
    bool hasRoom();
    bool blankTab() const;
    int fileCount() const;
    void releasePad();
    TextDocument *noteTab(const QString &id) const;
    void showNote(const NoteLibrary::Note &note);
    bool updateNote(const QString &id, const QString &revision, const QString &title, std::optional<bool> pinned);
    bool writeNote(TextDocument *doc, const NoteLibrary::Note &note);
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
    NoteLibrary library_;
    NoteSync sync_{*this};
    NoteBackup backup_{*this};
    NoteHistory history_{*this};
    EditorFind finder_{*this};
    EditorPrint printing_{*this};
    EditorSpelling spelling_{*this};
    EditorStatistics statistics_;
    StatisticsPreferences indicators_;
    QSet<TextDocument *> dirtyNotes_;
    QHash<TextDocument *, NoteLibrary::Typing> typing_;
    AppearancePreferences appearance_;
    CodePreferences code_;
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
