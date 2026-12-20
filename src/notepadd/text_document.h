#pragma once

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

public:
    explicit TextDocument(QObject *parent = nullptr) : QObject(parent) {}
    TextDocument(ScratchPad *pad, QObject *parent);

    QString text() const { return text_; }
    void setText(const QString &text);
    bool modified() const { return modified_; }
    bool recovered() const { return recovered_; }
    bool originalChanged() const { return originalChanged_; }
    QString title() const { return pad_ ? tr("Scratch Pad") : fileUrl_.isEmpty() ? tr("Untitled") : fileUrl_.fileName(); }
    QObject *pad() const;
    QUrl fileUrl() const { return fileUrl_; }
    QString error() const { return error_; }
    QString lineEnding() const { return crlf_ ? QStringLiteral("CRLF") : QStringLiteral("LF"); }

    static constexpr qsizetype maxDraftBytes = 4 * 1024 * 1024 + 8192;
    QByteArray draft() const;
    bool restoreDraft(const QByteArray &bytes);
    void requireSaveAs();

    Q_INVOKABLE bool open(const QUrl &url);
    Q_INVOKABLE bool save();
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
    void lineEndingChanged();

private:
    bool fail(const QString &reason);
    void accept(const QUrl &url, const QString &text, const QList<quint64> &version,
                bool bom, bool crlf, const TextDocument *original = nullptr);

    QString text_;
    ScratchPad *pad_ = nullptr;
    QString savedText_;
    QUrl fileUrl_;
    QString error_;
    QList<quint64> version_;
    bool modified_ = false;
    bool recovered_ = false;
    bool originalChanged_ = false;
    bool bom_ = false;
    bool crlf_ = false;
};

} // namespace HyprShelld
