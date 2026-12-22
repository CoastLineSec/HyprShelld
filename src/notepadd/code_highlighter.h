#pragma once

#include <KSyntaxHighlighting/SyntaxHighlighter>
#include <QColor>
#include <QPoint>
#include <QTextCursor>
#include <QUrl>

namespace HyprShelld {

class CodeHighlighter final : public KSyntaxHighlighting::SyntaxHighlighter {
    Q_OBJECT

public:
    explicit CodeHighlighter(QTextDocument *document);
    static constexpr int maxHighlights = 5000;
    static void showMatches(QTextDocument *document, const QList<QPoint> &matches, const QColor &background);
    static void showSpelling(QTextDocument *document, const QList<QPoint> &ranges, const QColor &color);
    static void disableSyntax(QTextDocument *document);
    static QStringList languages();
    QString configure(const QUrl &file, const QString &choice, bool dark);
    void setCursorPosition(int position);

protected:
    void highlightBlock(const QString &text) override;
    void applyFormat(int offset, int length, const KSyntaxHighlighting::Format &style) override;

private:
    struct Overlay {
        QList<QPoint> ranges;
        QColor color;
    };
    enum class Layer { Find, Spelling };
    static void updateOverlay(QTextDocument *document, Layer layer, const QList<QPoint> &ranges, const QColor &color);
    void paintOverlay(Layer layer, int length);

    QTextCursor match_;
    Overlay find_, spelling_;
    int paintRevision_ = -1;
    bool code_ = true;
};

} // namespace HyprShelld
