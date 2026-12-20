#pragma once

#include <QList>
#include <QObject>
#include <QUrl>

namespace HyprShelld {

class TextDocument final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString text READ text WRITE setText NOTIFY textChanged)
    Q_PROPERTY(bool modified READ modified NOTIFY modifiedChanged)
    Q_PROPERTY(QString title READ title NOTIFY titleChanged)
    Q_PROPERTY(QUrl fileUrl READ fileUrl NOTIFY fileUrlChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(QString lineEnding READ lineEnding NOTIFY lineEndingChanged)

public:
    explicit TextDocument(QObject *parent = nullptr) : QObject(parent) {}

    QString text() const { return text_; }
    void setText(const QString &text);
    bool modified() const { return modified_; }
    QString title() const { return fileUrl_.isEmpty() ? tr("Untitled") : fileUrl_.fileName(); }
    QUrl fileUrl() const { return fileUrl_; }
    QString error() const { return error_; }
    QString lineEnding() const { return crlf_ ? QStringLiteral("CRLF") : QStringLiteral("LF"); }

    Q_INVOKABLE bool open(const QUrl &url);
    Q_INVOKABLE bool save();
    Q_INVOKABLE bool saveAs(const QUrl &url, bool overwrite = false);
    Q_INVOKABLE void newDocument();
    Q_INVOKABLE void clearError();

signals:
    void textChanged();
    void modifiedChanged();
    void titleChanged();
    void fileUrlChanged();
    void errorChanged();
    void lineEndingChanged();

private:
    bool fail(const QString &reason);
    void accept(const QUrl &url, const QString &text, const QList<quint64> &version, bool bom, bool crlf);

    QString text_;
    QString savedText_;
    QUrl fileUrl_;
    QString error_;
    QList<quint64> version_;
    bool modified_ = false;
    bool bom_ = false;
    bool crlf_ = false;
};

} // namespace HyprShelld
