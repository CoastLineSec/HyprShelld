#pragma once

#include <QSyntaxHighlighter>

namespace HyprShelld {

// Keep the editor plain. Layout formats never become pasted markup or part of
// an attachment, and Qt retains its normal selection and text undo stack.
class EmailFormatEditor final : public QSyntaxHighlighter {
    Q_OBJECT
    Q_PROPERTY(QString formatting READ formatting NOTIFY changed)
    Q_PROPERTY(bool overLimit READ overLimit NOTIFY changed)
public:
    EmailFormatEditor(QTextDocument *document, const QString &formatting, QObject *parent);
    ~EmailFormatEditor() override;
    [[nodiscard]] QString formatting() const { return formatting_; }
    [[nodiscard]] bool overLimit() const { return overLimit_; }
    Q_INVOKABLE int styles(int start, int end) const;
    Q_INVOKABLE bool toggle(int start, int end, int bit);
    Q_INVOKABLE void clear();

signals:
    void changed();

private:
    struct Span { int start, end, mask; };
    static void append(QList<Span> &spans, int start, int end, int mask);
    void update(QList<Span> spans);
    void edited(int position, int removed, int added);
    void highlightBlock(const QString &text) override;

    struct Layout { int steps, length; QList<Span> spans; };
    void checkpoint();
    QList<Layout> undo_;
    bool newCommand_ = false;
    QList<Span> spans_;
    QString formatting_;
    bool overLimit_ = false;
};

} // namespace HyprShelld
