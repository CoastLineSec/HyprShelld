#pragma once

#include "note_library.h"

#include <QByteArray>
#include <QList>
#include <QObject>
#include <QUrl>

namespace HyprShelld {

class ScratchPad;

class TextDocument final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString text READ text WRITE setText NOTIFY textChanged)
    Q_PROPERTY(bool modified READ modified NOTIFY modifiedChanged)
    Q_PROPERTY(bool recovered READ recovered NOTIFY recoveryChanged)
    Q_PROPERTY(bool originalChanged READ originalChanged NOTIFY recoveryChanged)
    Q_PROPERTY(QString title READ title NOTIFY titleChanged)
    Q_PROPERTY(QUrl fileUrl READ fileUrl NOTIFY fileUrlChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(QString lineEnding READ lineEnding NOTIFY lineEndingChanged)
    Q_PROPERTY(QObject *pad READ pad NOTIFY titleChanged)
    Q_PROPERTY(QString noteId READ noteId NOTIFY titleChanged)
    Q_PROPERTY(QString noteError READ noteError NOTIFY noteErrorChanged)
    Q_PROPERTY(QString collection READ collection NOTIFY syncChanged)
    Q_PROPERTY(QString noteRevision READ noteRevision NOTIFY syncChanged)
    Q_PROPERTY(QString syncState READ syncState NOTIFY syncChanged)
    Q_PROPERTY(bool lockedNote READ lockedNote NOTIFY syncChanged)
    Q_PROPERTY(int originalImages READ originalImages NOTIFY syncChanged)
    Q_PROPERTY(int localImageCount READ localImageCount NOTIFY syncChanged)
    Q_PROPERTY(QString originalVersion READ originalVersion NOTIFY syncChanged)

public:
    explicit TextDocument(QObject *parent = nullptr) : QObject(parent) {}
    TextDocument(ScratchPad *pad, QObject *parent);

    QString text() const { return text_; }
    QString replacementError(const QString &text) const;
    void setText(const QString &text);
    bool modified() const { return modified_; }
    bool recovered() const { return recovered_; }
    bool originalChanged() const { return originalChanged_; }
    QString title() const;
    QString noteId() const { return note_.id; }
    QString collection() const { return note_.collection; }
    QString noteRevision() const { return note_.revision; }
    QString syncState() const { return note_.state; }
    bool lockedNote() const { return note_.readOnly; }
    int originalImages() const { return note_.imageCount; }
    int localImageCount() const { return note_.localImageCount; }
    // Saving a text draft advances its revision without changing the original.
    QString originalVersion() const { return note_.imageCount < 0 ? QString{} : note_.id + '/' + note_.etag; }
    const NoteLibrary::Note &savedNote() const { return note_; }
    void acceptNote(const NoteLibrary::Note &note);
    QString noteError() const { return noteError_; }
    void setNoteError(const QString &message);
    QObject *pad() const;
    QUrl fileUrl() const { return fileUrl_; }
    QString error() const { return error_; }
    QString lineEnding() const { return crlf_ ? QStringLiteral("CRLF") : QStringLiteral("LF"); }

    static QString saveOriginalMessage(const QUrl &file, QByteArrayView bytes);
    static QString saveOriginalImage(const QUrl &file, QByteArrayView bytes, QByteArrayView mimeType);
    static constexpr qsizetype maxDraftBytes = 4 * 1024 * 1024 + 8192;
    QByteArray draft() const;
    bool restoreDraft(const QByteArray &bytes);
    void requireSaveAs();

    Q_INVOKABLE bool open(const QUrl &url);
    Q_INVOKABLE bool save();
    Q_INVOKABLE bool prepareReplacement(const QUrl &url);
    Q_INVOKABLE void cancelReplacement();
    Q_INVOKABLE bool saveAs(const QUrl &url, bool overwrite = false);
    Q_INVOKABLE void newDocument();
    Q_INVOKABLE void clearError();

signals:
    void textChanged();
    void modifiedChanged();
    void recoveryChanged();
    void titleChanged();
    void fileUrlChanged();
    void errorChanged();
    void noteErrorChanged();
    void syncChanged();
    void lineEndingChanged();

private:
    bool fail(const QString &reason);
    void accept(const QUrl &url, const QString &text, const QList<quint64> &version,
                bool bom, bool crlf, const TextDocument *original = nullptr,
                const NoteLibrary::Note &note = {});

    QString text_;
    ScratchPad *pad_ = nullptr;
    NoteLibrary::Note note_;
    QString noteError_;
    QString savedText_;
    QUrl fileUrl_;
    QString error_;
    QList<quint64> version_;
    QUrl replacementUrl_;
    QList<quint64> replacementVersion_;
    bool modified_ = false;
    bool recovered_ = false;
    bool originalChanged_ = false;
    bool bom_ = false;
    bool crlf_ = false;
};

} // namespace HyprShelld
