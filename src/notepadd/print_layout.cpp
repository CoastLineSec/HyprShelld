#include "print_layout.h"

#include <QAbstractTextDocumentLayout>
#include <QBuffer>
#include <QCoreApplication>
#include <QFontMetricsF>
#include <QPainter>
#include <QPdfWriter>
#include <QQuickTextDocument>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextLayout>
#include <QTextList>

#include <limits>
#include <optional>

namespace HyprShelld::PrintLayout {
namespace {

constexpr int maxText = 2 * 1024 * 1024;
constexpr int chunkSize = 4096;
constexpr int dpi = 96; // Editor font sizes are logical pixels.
constexpr auto ink = QColor(26, 30, 36);
constexpr auto muted = QColor(80, 91, 104);

class Output final : public QBuffer {
public:
    bool full = false;

private:
    qint64 writeData(const char *data, qint64 size) override
    {
        if (full || size > maxBytes - pos()) {
            full = true;
            return -1;
        }
        return QBuffer::writeData(data, size);
    }
};

void applySyntax(QTextLayout &layout, const QList<InkRange> &colors, int &index, int start, int end)
{
    while (index < colors.size() && colors[index].end <= start)
        ++index;
    QList<QTextLayout::FormatRange> ranges;
    for (int i = index; i < colors.size() && colors[i].start < end; ++i) {
        const auto &range = colors[i];
        const int from = qMax(start, range.start);
        QTextCharFormat style;
        style.setForeground(QColor::fromRgb(range.color));
        ranges.append({from - start, qMin(end, range.end) - from, style});
    }
    if (!ranges.isEmpty())
        layout.setFormats(ranges);
}

// The Markdown builder supplies all content. Never resolve a resource from
// the filesystem or a global resource provider during print layout.
class PrintDocument final : public QTextDocument {
    QVariant loadResource(int, const QUrl &) override { return QByteArray(); }
};

class Pages {
    Q_DECLARE_TR_FUNCTIONS(PrintLayout)
public:
    Pages(const Request &request, QPdfWriter &pdf, const std::atomic_bool &cancel)
        : request_(request), pdf_(pdf), cancel_(cancel)
    {
        font_.setFamily(request.family.isEmpty() ? (request.code ? "monospace" : "sans-serif") : request.family);
        font_.setPixelSize(request.size);
        label_.setPixelSize(12);
        numbers_.setPixelSize(qMax(10, request.size * 4 / 5));
        const auto space = QFontMetricsF(font_, &pdf).horizontalAdvance(u' ');
        options_.setTabStopDistance(space * request.tabWidth);
        options_.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        if (request.markdownHtml.isEmpty() && request.code && request.lineNumbers) {
            const auto digits = QString::number(request.firstLine + request.text.count(u'\n')).size();
            gutter_ = QFontMetricsF(numbers_, &pdf).horizontalAdvance(QString(digits, u'0')) + request.size;
        }
        const auto band = QFontMetricsF(label_, &pdf).height() + 16;
        top_ = request.header.isEmpty() ? 0 : band;
        bottom_ = pdf.height() - (request.footer.isEmpty() && !request.pageNumbers ? 0 : band);
    }

    // Use identical shaping and wrapping in the page count and paint passes.
    int paginate(QPainter *painter, int total, QString &error)
    {
        const auto width = pdf_.width() - gutter_;
        const auto tooSmall = tr("There is too little space for the text. Reduce the margins or font size.");
        if (width < request_.size * 2 || bottom_ - top_ < QFontMetricsF(font_, &pdf_).height()) {
            error = tooSmall;
            return 0;
        }
        if (!request_.markdownHtml.isEmpty())
            return painter ? drawMarkdown(*painter, total) : layoutMarkdown(error);
        int color = 0;
        bool continuation = false;
        int number = 1;
        int source = request_.firstLine;
        qreal y = top_;
        if (painter)
            decorate(*painter, number, total);
        auto remaining = QStringView(request_.text);
        while (!remaining.isEmpty()) {
            if (cancel_.load())
                return 0;
            // Shape a bounded slice at a time. Asking Qt to wrap megabytes
            // of unbroken text at once can take quadratic time.
            const int start = request_.text.size() - remaining.size();
            int length = qMin<qsizetype>(remaining.size(), chunkSize);
            const int newline = remaining.left(length).indexOf(u'\n');
            if (newline >= 0)
                length = newline;
            const bool more = length < remaining.size() && remaining[length] != u'\n';
            if (more && remaining[length].isLowSurrogate())
                --length;
            QTextLayout layout(remaining.left(length).toString(), font_, &pdf_);
            layout.setTextOption(options_);
            layout.setCacheEnabled(true);
            applySyntax(layout, request_.syntax, color, start, start + length);
            layout.beginLayout();
            while (!cancel_.load()) {
                auto line = layout.createLine();
                if (!line.isValid())
                    break;
                line.setLineWidth(width);
            }
            layout.endLayout();
            // Resume with the last visual line so a chunk boundary cannot
            // insert a break inside a word or create an extra source number.
            int lines = layout.lineCount();
            if (more && lines > 1)
                length = layout.lineAt(--lines).textStart();
            for (int i = 0; i < lines; ++i) {
                if (cancel_.load())
                    return 0;
                const auto line = layout.lineAt(i);
                if (line.height() > bottom_ - top_) {
                    error = tooSmall;
                    return 0;
                }
                if (y + line.height() > bottom_) {
                    if (++number > maxPages) {
                        error = tr("This document exceeds %1 pages. Try a smaller selection.").arg(maxPages);
                        return 0;
                    }
                    if (painter) {
                        if (!pdf_.newPage())
                            return 0;
                        decorate(*painter, number, total);
                    }
                    y = top_;
                }
                if (painter) {
                    if (gutter_ && !i && !continuation) {
                        painter->setFont(numbers_);
                        painter->setPen(muted);
                        const auto label = QString::number(source);
                        const auto x = gutter_ - request_.size - QFontMetricsF(numbers_, &pdf_).horizontalAdvance(label);
                        painter->drawText(QPointF(x, y + line.ascent()), label);
                    }
                    painter->setPen(ink);
                    line.draw(painter, {gutter_, y});
                }
                y += line.height() * request_.spacing / 100;
            }
            remaining = remaining.sliced(length);
            continuation = more;
            if (!remaining.isEmpty() && !continuation) {
                ++source;
                remaining = remaining.sliced(1);
            }
        }
        return number;
    }

private:
    int layoutMarkdown(QString &error)
    {
        auto &doc = markdown_.emplace();
        doc.setLayoutEnabled(false);
        doc.setUndoRedoEnabled(false);
        doc.documentLayout()->setPaintDevice(&pdf_);
        doc.setDocumentMargin(0);
        doc.setDefaultFont(font_);
        doc.setDefaultTextOption(options_);
        doc.setHtml(request_.markdownHtml);
        doc.setPageSize({qreal(pdf_.width()), bottom_ - top_});

        // Qt imports preformatted blocks as unbreakable. Preserve their
        // whitespace and colors, but let long lines wrap within the page.
        QTextBlockFormat format;
        format.setNonBreakableLines(false);
        format.setLineHeight(request_.spacing, QTextBlockFormat::ProportionalHeight);
        for (auto block = doc.begin(); block.isValid(); block = block.next()) {
            if (cancel_.load())
                return 0;
            if (block.blockFormat().nonBreakableLines() || request_.spacing != 100)
                QTextCursor(block).mergeBlockFormat(format);
        }
        doc.setLayoutEnabled(true);
        if (!splitPages(doc, error))
            return 0;
        if (doc.size().width() > pdf_.width() + 1) {
            error = tr("Some content is too wide for this page. Try landscape or smaller margins.");
            return 0;
        }
        // Hide blocks on adjacent sheets while painting. Clipping alone can
        // still emit text outside the print area in a PDF.
        const int count = doc.pageCount();
        sheets_.resize(count);
        for (auto block = doc.begin(); block.isValid(); block = block.next()) {
            auto *layout = block.layout();
            if (!layout->lineCount())
                continue;
            const auto y = doc.documentLayout()->blockBoundingRect(block).top()
                + layout->lineAt(0).rect().center().y();
            sheets_[qBound(0, int(y / doc.pageSize().height()), count - 1)].append(block);
            block.setVisible(false);
        }
        // A trailing paragraph margin can alone push Qt's document
        // height onto one more sheet.
        while (sheets_.size() > 1 && sheets_.last().isEmpty())
            sheets_.removeLast();
        return sheets_.size();
    }

    bool splitPages(QTextDocument &doc, QString &error) const
    {
        // Qt draws adjacent lines outside the paper clip when one block spans
        // sheets. Some PDF readers copy that hidden text. Split only the
        // print document, at the visual line breaks Qt has already chosen.
        for (int pass = 0; ; ++pass) {
            if (doc.pageCount() > maxPages) {
                error = tr("This document exceeds %1 pages. Try a smaller selection.").arg(maxPages);
                return false;
            }
            QList<int> breaks;
            for (auto block = doc.begin(); block.isValid(); block = block.next()) {
                if (cancel_.load())
                    return false;
                const auto *layout = block.layout();
                if (layout->lineCount() < 2)
                    continue;
                const auto top = doc.documentLayout()->blockBoundingRect(block).top();
                const auto sheet = [&](int i) {
                    return int((top + layout->lineAt(i).y()) / doc.pageSize().height());
                };
                for (int i = 1; i < layout->lineCount(); ++i)
                    if (sheet(i) > sheet(i - 1) && layout->lineAt(i).textStart() > 0)
                        breaks.append(block.position() + layout->lineAt(i).textStart());
            }
            if (breaks.isEmpty())
                return true;
            // Table and list layout can move following blocks. Bound reflow.
            if (pass == 4) {
                error = tr("Could not fit the formatted text. Try changing the paper size or print the source.");
                return false;
            }
            doc.setLayoutEnabled(false);
            QTextCursor cursor(&doc);
            cursor.beginEditBlock();
            for (auto it = breaks.crbegin(); it != breaks.crend(); ++it) {
                cursor.setPosition(*it);
                auto before = cursor.blockFormat();
                auto after = before;
                before.setBottomMargin(0);
                after.setTopMargin(0);
                if (auto *list = cursor.currentList()) {
                    after.setObjectIndex(-1);
                    after.setIndent(list->format().indent());
                }
                cursor.setBlockFormat(before);
                cursor.insertBlock(after);
            }
            cursor.endEditBlock();
            doc.setLayoutEnabled(true);
        }
    }

    int drawMarkdown(QPainter &painter, int count)
    {
        QAbstractTextDocumentLayout::PaintContext context;
        context.palette.setColor(QPalette::Text, ink);
        const auto size = markdown_->pageSize();
        for (int i = 0; i < count; ++i) {
            if (cancel_.load() || (i && !pdf_.newPage()))
                return 0;
            decorate(painter, i + 1, count);
            context.clip = QRectF(QPointF(0, i * size.height()), size);
            painter.save();
            painter.translate(0, top_ - context.clip.top());
            painter.setClipRect(context.clip);
            for (auto &block : sheets_[i])
                block.setVisible(true);
            markdown_->documentLayout()->draw(&painter, context);
            for (auto &block : sheets_[i])
                block.setVisible(false);
            painter.restore();
        }
        return count;
    }

    void decorate(QPainter &painter, int number, int total) const
    {
        const QFontMetricsF metrics(label_, &pdf_);
        const auto width = pdf_.width();
        const auto baseline = pdf_.height() - metrics.descent();
        const QPen rule(QColor(192, 199, 207), 0.8);
        painter.setFont(label_);
        if (!request_.header.isEmpty()) {
            painter.setPen(muted);
            painter.drawText(QPointF(0, metrics.ascent()), metrics.elidedText(request_.header, Qt::ElideRight, width));
            painter.setPen(rule);
            painter.drawLine(QLineF(0, top_ - 9, width, top_ - 9));
        }
        if (request_.pageNumbers || !request_.footer.isEmpty()) {
            painter.setPen(rule);
            painter.drawLine(QLineF(0, bottom_ + 9, width, bottom_ + 9));
            painter.setPen(muted);
            qreal available = width;
            if (request_.pageNumbers) {
                const auto count = QStringLiteral("%1 / %2").arg(number).arg(total);
                available -= metrics.horizontalAdvance(count);
                painter.drawText(QPointF(available, baseline), count);
                available -= 16;
            }
            if (available > 0 && !request_.footer.isEmpty())
                painter.drawText(QPointF(0, baseline), metrics.elidedText(request_.footer, Qt::ElideRight, available));
        }
    }

    const Request &request_;
    QPdfWriter &pdf_;
    const std::atomic_bool &cancel_;
    QFont font_, label_{"sans-serif"}, numbers_{"monospace"};
    QTextOption options_;
    std::optional<PrintDocument> markdown_;
    QList<QList<QTextBlock>> sheets_;
    qreal top_, bottom_, gutter_ = 0;
};

} // namespace

void captureSyntax(Request &request, QObject *source, int offset)
{
    request.syntax.clear();
    auto *quick = qobject_cast<QQuickTextDocument *>(source);
    auto *doc = quick ? quick->textDocument() : qobject_cast<QTextDocument *>(source);
    if (!request.code || !doc || offset < 0 || request.text.size() > doc->characterCount() - 1 - offset)
        return;

    // Snapshot only foreground colors on the GUI thread. Ignore search,
    // bracket, spelling and selection overlays. Darken pale ink for paper.
    const int end = offset + request.text.size();
    for (auto block = doc->findBlock(offset); block.isValid() && block.position() < end; block = block.next()) {
        const auto ranges = block.layout()->formats();
        for (const auto &range : ranges) {
            const int start = block.position() + range.start;
            const int from = qMax(offset, start);
            const int to = qMin(end, start + range.length);
            const auto brush = range.format.foreground();
            if (from >= to || brush.style() != Qt::SolidPattern)
                continue;
            auto color = brush.color();
            const int brightness = qGray(color.rgb());
            if (brightness > 105)
                color = color.darker(100 * brightness / 105);
            if (request.syntax.size() == 131072) {
                request.syntax.clear();
                return;
            }
            request.syntax.append({from - offset, to - offset, color.rgb()});
        }
    }
}

QByteArray render(const Request &request, const std::atomic_bool &cancel, QString &error)
{
    error.clear();
    if (cancel.load())
        return {};
    if (!request.page.isValid() || request.size < 10 || request.size > 40 || request.spacing < 100
        || request.spacing > 200 || request.tabWidth < 1 || request.tabWidth > 8 || request.firstLine < 1
        || request.firstLine > std::numeric_limits<int>::max() - maxText || request.text.size() > maxText
        || !request.text.isValidUtf16() || request.text.isEmpty() || request.markdownHtml.size() > maxText
        || !request.markdownHtml.isValidUtf16()) {
        error = QCoreApplication::translate("PrintLayout", "Choose valid page settings and some text to print.");
        return {};
    }

    Output output;
    output.open(QIODevice::WriteOnly);
    QPdfWriter pdf(&output);
    pdf.setResolution(dpi);
    pdf.setCreator(QStringLiteral("Notepadd"));
    auto page = request.page;
    page.setMode(QPageLayout::StandardMode);
    if (!pdf.setPageLayout(page)) {
        error = QCoreApplication::translate("PrintLayout", "Choose a supported paper size and margins.");
        return {};
    }
    Pages pages(request, pdf, cancel);
    const int count = pages.paginate(nullptr, 0, error);
    if (!count || cancel.load())
        return {};
    QPainter painter;
    bool ok = painter.begin(&pdf);
    if (ok) {
        const auto printed = pages.paginate(&painter, count, error);
        ok = painter.end() && count == printed;
    }
    if (cancel.load())
        return {};
    if (output.full)
        error = QCoreApplication::translate("PrintLayout", "The PDF exceeds 64 MiB. Try a smaller selection.");
    else if (!ok || output.data().isEmpty())
        error = QCoreApplication::translate("PrintLayout", "Could not render this document.");
    else
        return output.data();
    return {};
}

} // namespace HyprShelld::PrintLayout
