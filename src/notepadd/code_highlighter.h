#pragma once

#include <KSyntaxHighlighting/SyntaxHighlighter>
#include <QTextCursor>
#include <QUrl>

namespace HyprShelld {

class CodeHighlighter final : public KSyntaxHighlighting::SyntaxHighlighter {
    Q_OBJECT

public:
    explicit CodeHighlighter(QTextDocument *document);
    static QStringList languages();
    QString configure(const QUrl &file, const QString &choice, bool dark);
    void setCursorPosition(int position);

protected:
    void highlightBlock(const QString &text) override;
    void applyFormat(int offset, int length, const KSyntaxHighlighting::Format &style) override;

private:
    QTextCursor match_;
};

} // namespace HyprShelld
