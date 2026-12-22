#include "editor_spacing.h"

#include <QAbstractTextDocumentLayout>
#include <QScopedValueRollback>
#include <QSyntaxHighlighter>
#include <QTextBlock>

#include <algorithm>
#include <limits>
#include <limits>

namespace HyprShelld::EditorSpacing {
namespace {

// TextArea has no line-height property. Changing QTextBlockFormat would make
// spacing an undoable edit, so only change the geometry of the plain-text view.
class SpacedLayout final : public QAbstractTextDocumentLayout {
public:
    SpacedLayout(QTextDocument *doc, int percent) : QAbstractTextDocumentLayout(doc), spacing(percent / 100.0) {}

    qreal spacing;
    int pageCount() const override { return 1; }
    QSizeF documentSize() const override { return size_; }
    QRectF frameBoundingRect(QTextFrame *) const override { return {QPointF(), size_}; }
    QRectF blockBoundingRect(const QTextBlock &block) const override
    {
        const auto *layout = block.layout();
        return layout->boundingRect().translated(layout->position());
    }

    int hitTest(const QPointF &point, Qt::HitTestAccuracy accuracy) const override
    {
        // Find the logical block, then the wrapped line closest to the pointer.
        int first = 0, last = document()->blockCount();
        while (last - first > 1) {
            const int mid = (first + last) / 2;
            if (document()->findBlockByNumber(mid).layout()->position().y() <= point.y())
                first = mid;
            else
                last = mid;
        }
        const auto block = document()->findBlockByNumber(first);
        const auto *layout = block.layout();
        const auto local = point - layout->position();
        if (!layout->lineCount())
            return block.position();
        first = 0;
        last = layout->lineCount();
        while (last - first > 1) {
            const int mid = (first + last) / 2;
            if (layout->lineAt(mid).y() <= local.y())
                first = mid;
            else
                last = mid;
        }
        const auto line = layout->lineAt(first);
        if (accuracy == Qt::ExactHit && !line.naturalTextRect().contains(local))
            return -1;
        if (local.y() < 0)
            return 0;
        if (point.y() >= size_.height())
            return document()->characterCount() - 1;
        return block.position() + line.xToCursor(local.x());
    }

    void draw(QPainter *painter, const PaintContext &context) override
    {
        for (auto block = document()->begin(); block.isValid(); block = block.next()) {
            if (context.clip.isValid() && !context.clip.intersects(blockBoundingRect(block)))
                continue;
            QList<QTextLayout::FormatRange> selection;
            for (const auto &item : context.selections) {
                const int start = qMax(block.position(), item.cursor.selectionStart());
                const int end = qMin(block.position() + block.length(), item.cursor.selectionEnd());
                if (start < end)
                    selection.append({start - block.position(), end - start, item.format});
            }
            block.layout()->draw(painter, {}, selection, context.clip);
        }
    }

private:
    void documentChanged(int from, int, int added) override
    {
        if (sizing_)
            return;
        auto *doc = document();
        const int count = doc->blockCount();
        const auto first = doc->findBlock(qMin(from, doc->characterCount() - 1));
        const int index = first.blockNumber();
        const int change = count - widths_.size();
        if (change > 0)
            widths_.insert(index, change, 0);
        else if (change < 0)
            widths_.remove(index, -change);

        const qreal width = doc->textWidth();
        auto option = doc->defaultTextOption();
        const bool wrap = option.wrapMode() != QTextOption::NoWrap && width >= 0;
        if (!(option.alignment() & Qt::AlignHorizontal_Mask)) {
            const bool rtl = option.textDirection() == Qt::RightToLeft;
            option.setAlignment(Qt::AlignAbsolute | (rtl ? Qt::AlignRight : Qt::AlignLeft));
        }
        qreal y = index == 0 ? 0 : bottom(first.previous().layout());
        qreal widest = from == 0 && added >= doc->characterCount() - 1 ? 0 : size_.width();
        bool measure = false;
        auto block = first;
        for (; block.isValid() && block.position() <= from + added; block = block.next()) {
            auto *layout = block.layout();
            layout->setTextOption(option);
            layout->setPosition({0, y});
            layout->beginLayout();
            qreal height = 0, natural = 0;
            while (true) {
                auto line = layout->createLine();
                if (!line.isValid())
                    break;
                if (width >= 0)
                    line.setLineWidth(width);
                else
                    line.setNumColumns(std::numeric_limits<int>::max());
                line.setPosition({0, height});
                height += line.height() * spacing;
                natural = qMax(natural, line.naturalTextWidth());
            }
            layout->endLayout();
            block.setLineCount(layout->lineCount());
            auto &previous = widths_[block.blockNumber()];
            measure |= previous == widest && natural < widest;
            previous = natural;
            widest = qMax(widest, natural);
            y += height;
        }
        // Unchanged lines retain their shaping. Move them only if this edit
        // changed the height above them (such as inserting a newline).
        if (block.isValid()) {
            const qreal delta = y - block.layout()->position().y();
            if (delta) {
                for (; block.isValid(); block = block.next()) {
                    auto *layout = block.layout();
                    layout->setPosition(layout->position() + QPointF(0, delta));
                }
            }
            y = bottom(doc->lastBlock().layout());
        }
        if (measure || change < 0)
            widest = *std::max_element(widths_.cbegin(), widths_.cend());
        const QSizeF size(wrap ? qMax(widest, width) : widest, y);
        if (!wrap && width >= 0 && width != widest) {
            // TextArea uses textWidth as its implicit width with a custom
            // layout. Keep the horizontal scroll range in sync with long lines.
            // A right-aligned paragraph also needs its x position recomputed
            // against the final width. Left-aligned lines can keep their layout.
            QScopedValueRollback guard(sizing_, !(option.alignment() & Qt::AlignRight));
            doc->setTextWidth(widest);
        }
        if (size != size_) {
            size_ = size;
            emit documentSizeChanged(size);
        }
        emit update();
    }

    qreal bottom(const QTextLayout *layout) const
    {
        const auto line = layout->lineAt(layout->lineCount() - 1);
        return layout->position().y() + line.y() + line.height() * spacing;
    }

    QSizeF size_{0, 0};
    QList<qreal> widths_;
    bool sizing_ = false;
};
} // namespace

void apply(QTextDocument *document, int percent)
{
    if (!document || percent < 100 || percent > 200)
        return;
    auto *layout = dynamic_cast<SpacedLayout *>(document->documentLayout());
    if ((!layout && percent == 100) || (layout && layout->spacing == percent / 100.0))
        return;
    if (!layout || percent == 100) {
        document->setDocumentLayout(percent == 100 ? nullptr : new SpacedLayout(document, percent));
        // Replacing a layout also clears Qt's per-block display formats.
        for (auto *highlighter : document->findChildren<QSyntaxHighlighter *>(Qt::FindDirectChildrenOnly))
            highlighter->rehighlight();
    } else {
        layout->spacing = percent / 100.0;
    }
    // Ask TextArea to recompute its viewport, including the last visible line.
    QTextCursor cursor(document);
    cursor.beginEditBlock();
    document->markContentsDirty(0, document->characterCount());
    cursor.endEditBlock();
}
} // namespace HyprShelld::EditorSpacing
