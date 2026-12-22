#include "editor_print.h"

#include "editor_tabs.h"
#include "markdown.h"
#include "print_queue.h"

#include <QFutureWatcher>
#include <QtConcurrentRun>

#include <poppler-document.h>
#include <poppler-page-renderer.h>
#include <poppler-page.h>

#include <algorithm>
#include <mutex>

namespace HyprShelld {
namespace {
template<typename Work, typename Done>
void run(QObject *owner, Work work, Done done)
{
    using Result = std::invoke_result_t<Work>;
    auto *watcher = new QFutureWatcher<Result>(owner);
    QObject::connect(watcher, &QFutureWatcher<Result>::finished, owner, [watcher, done] {
        watcher->deleteLater();
        done(watcher->result());
    });
    watcher->setFuture(QtConcurrent::run(std::move(work)));
}

struct Preview {
    QByteArray pdf;
    QImage image;
    int count = 0;
    QString error;
};

// Only our own in-memory PDF enters the renderer. The same bytes go to disk
// or the selected queue, including when a different preview page is visible.
void rasterize(Preview &result, int page)
{
    static std::once_flag diagnostics;
    std::call_once(diagnostics, [] {
        poppler::set_debug_error_function([](const std::string &, void *) {}, nullptr);
    });
    std::unique_ptr<poppler::document> doc(
        poppler::document::load_from_raw_data(result.pdf.constData(), int(result.pdf.size())));
    if (!doc || doc->is_locked() || doc->pages() > PrintLayout::maxPages || page < 1 || page > doc->pages())
        return;
    std::unique_ptr<poppler::page> sheet(doc->create_page(page - 1));
    if (!sheet)
        return;
    const auto box = sheet->page_rect();
    if (!(box.width() > 0 && box.height() > 0 && box.width() < 1500 && box.height() < 1500))
        return;
    const double dpi = 72 * 1800 / std::max(box.width(), box.height());
    poppler::page_renderer renderer;
    renderer.set_image_format(poppler::image::format_rgb24);
    renderer.set_render_hints(poppler::page_renderer::antialiasing | poppler::page_renderer::text_antialiasing);
    const auto pixels = renderer.render_page(sheet.get(), dpi, dpi);
    if (!pixels.is_valid() || pixels.format() != poppler::image::format_rgb24)
        return;
    result.image = QImage(reinterpret_cast<const uchar *>(pixels.const_data()), pixels.width(), pixels.height(),
                          pixels.bytes_per_row(), QImage::Format_RGB888).copy();
    result.count = doc->pages();
}

QPageLayout pageLayout(const QVariantMap &options)
{
    static constexpr QPageSize::PageSizeId sizes[]{QPageSize::A4, QPageSize::Letter, QPageSize::Legal, QPageSize::A5};
    const int paper = options.value("paper").toInt();
    const QMarginsF margins(options.value("left", 15).toInt(), options.value("top", 15).toInt(),
                            options.value("right", 15).toInt(), options.value("bottom", 15).toInt());
    const auto valid = [](qreal margin) { return margin >= 0 && margin <= 50; };
    if (paper < 0 || paper >= int(std::size(sizes)) || !valid(margins.top()) || !valid(margins.bottom())
        || !valid(margins.left()) || !valid(margins.right()))
        return {};
    return QPageLayout(QPageSize(sizes[paper]),
        options.value("landscape").toBool() ? QPageLayout::Landscape : QPageLayout::Portrait,
        margins, QPageLayout::Millimeter);
}
} // namespace

EditorPrint::EditorPrint(EditorTabs &tabs) : tabs_(tabs)
{
    debounce_.setSingleShot(true);
    connect(&debounce_, &QTimer::timeout, this, &EditorPrint::render);
    connect(&tabs_, &EditorTabs::currentChanged, this, &EditorPrint::invalidate);
}

EditorPrint::~EditorPrint()
{
    if (cancel_)
        cancel_->store(true);
}

void EditorPrint::begin(bool code, const QString &family, int start, int end,
                        QObject *source)
{
    if (saving_)
        return;
    clear();
    auto *note = tabs_.current();
    if (!note || start < 0 || end < start || end > note->text().size()) {
        error_ = tr("The selection changed. Reopen print preview.");
        emit changed();
        return;
    }
    active_ = true;
    source_ = source;
    text_ = note->text();
    edited_ = connect(note, &TextDocument::textChanged, this, &EditorPrint::invalidate);
    start_ = start;
    end_ = end;
    const auto &style = code ? tabs_.appearance_.code : tabs_.appearance_.regular;
    request_.code = code;
    request_.family = family;
    request_.size = style.size;
    request_.spacing = style.spacing;
    request_.tabWidth = tabs_.tabWidth();
    emit changed();
}

void EditorPrint::configure(const QVariantMap &options)
{
    if (!active_ || saving_ || target_.exists)
        return;
    const bool selection = options.value("selection").toBool();
    request_.page = pageLayout(options);
    request_.text = selection ? text_.mid(start_, end_ - start_) : text_;
    const int offset = selection ? start_ : 0;
    request_.firstLine = 1 + QStringView(text_).left(offset).count(u'\n');
    markdown_ = options.value("markdown").toBool();
    if (request_.code && !markdown_ && source_ && syntaxSelection_ != selection) {
        PrintLayout::captureSyntax(request_, source_, offset);
        syntaxSelection_ = selection;
    }
    request_.header = options.value("header").toString();
    request_.footer = options.value("footer").toString();
    request_.pageNumbers = options.value("pageNumbers", true).toBool();
    request_.lineNumbers = !markdown_ && request_.code && options.value("lineNumbers").toBool();
    pdf_.clear();
    count_ = 0;
    schedule(1);
}

void EditorPrint::goTo(int page)
{
    if (ready() && page > 0 && page <= count_ && page != page_)
        schedule(page);
}

void EditorPrint::schedule(int page)
{
    if (cancel_)
        cancel_->store(true);
    page_ = page;
    image_ = {};
    error_.clear();
    notice_.clear();
    rendering_ = true;
    debounce_.start(pdf_.isEmpty() ? 140 : 0);
    emit changed();
}

void EditorPrint::render()
{
    if (running_ || !rendering_ || !active_)
        return;
    if (pdf_.isEmpty()) {
        request_.markdownHtml.clear();
        if (markdown_ && !request_.text.isEmpty()) {
            request_.markdownHtml = Markdown::render(request_.text, false, error_);
            if (request_.markdownHtml.isEmpty() || !error_.isEmpty()) {
                if (error_.isEmpty())
                    error_ = tr("No printable Markdown content. Switch to source text or select a different range.");
                rendering_ = false;
                emit changed();
                return;
            }
        }
    }
    running_ = true;
    const auto token = cancel_ = std::make_shared<std::atomic_bool>(false);
    auto snapshot = request_;
    if (markdown_ && snapshot.code) {
        const auto &style = tabs_.appearance_.regular;
        snapshot.family = style.family.isEmpty() ? QStringLiteral("sans-serif") : style.family;
        snapshot.size = style.size;
        snapshot.spacing = style.spacing;
    }
    run(this, [token, page = page_, request = std::move(snapshot), pdf = pdf_] {
        Preview result;
        if (!request.page.isValid())
            result.error = tr("Check the paper size and margins.");
        else if (request.text.isEmpty())
            result.error = tr("There is no text to print.");
        else
            result.pdf = pdf.isEmpty() ? PrintLayout::render(request, *token, result.error) : pdf;
        if (!token->load() && !result.pdf.isEmpty())
            rasterize(result, page);
        if (result.image.isNull() && result.error.isEmpty())
            result.error = tr("Could not display this PDF. Try another page setup.");
        return result;
    }, [this, token](const Preview &result) {
        running_ = false;
        cancel_.reset();
        if (token->load()) {
            if (!debounce_.isActive())
                render();
            return;
        }
        rendering_ = false;
        pdf_ = result.error.isEmpty() ? result.pdf : QByteArray();
        image_ = result.image;
        count_ = result.count;
        error_ = result.error;
        emit changed();
    });
}

void EditorPrint::exportPdf(const QUrl &file)
{
    if (!ready())
        return;
    saving_ = true;
    error_.clear();
    notice_.clear();
    QList<QUrl> sources;
    for (auto *note : std::as_const(tabs_.documents_)) {
        if (!note->fileUrl().isEmpty())
            sources.append(note->fileUrl());
    }
    emit changed();
    run(this, [file, sources] {
        QString error;
        auto target = PdfExport::inspect(file, sources, error);
        return std::pair(target, error);
    }, [this](const auto &result) {
        const auto &[target, error] = result;
        if (active_ && error.isEmpty() && !target.exists) {
            save(target);
            return;
        }
        saving_ = false;
        if (active_) {
            target_ = target;
            error_ = error;
        }
        emit changed();
        if (target_.exists)
            emit confirmOverwrite();
    });
}

void EditorPrint::replacePdf(bool confirm)
{
    if (!target_.exists)
        return;
    const auto target = std::exchange(target_, {});
    if (confirm && ready())
        save(target);
    else
        emit changed();
}

void EditorPrint::save(PdfExport::Target target)
{
    saving_ = true;
    emit changed();
    run(this, [target, pdf = pdf_] {
        QString error;
        if (!PdfExport::save(target, pdf, target.exists, error) && error.isEmpty())
            error = tr("Could not save this PDF.");
        return error;
    }, [this, name = target.url.fileName()](const QString &error) {
        saving_ = false;
        if (active_) {
            error_ = error;
            if (error.isEmpty())
                notice_ = tr("Saved %1").arg(name);
        }
        emit changed();
    });
}

void EditorPrint::findPrinters()
{
    if (!ready() || discovering_)
        return;
    discovering_ = true;
    error_.clear();
    printers_.clear();
    printerError_.clear();
    emit changed();
    run(this, [] {
        QString error;
        const auto names = PrintQueue::printers(error);
        return std::pair(names, error);
    }, [this, session = session_](const auto &result) {
        if (session != session_)
            return;
        discovering_ = false;
        printers_ = result.first;
        printerError_ = result.second;
        if (printers_.isEmpty() && printerError_.isEmpty())
            printerError_ = tr("No printers found. Configure a printer in CUPS or export a PDF.");
        emit changed();
    });
}

void EditorPrint::print(const QString &printer, int copies)
{
    if (!ready() || discovering_ || !printers_.contains(printer) || copies < 1 || copies > PrintQueue::maxCopies)
        return;
    saving_ = true;
    printerError_.clear();
    notice_.clear();
    error_.clear();
    emit changed();
    run(this, [printer, pdf = pdf_, page = request_.page, copies] {
        QString error;
        const int id = PrintQueue::submit(printer, pdf, page, copies, error);
        return std::pair(id, error);
    }, [this, printer](const auto &result) {
        saving_ = false;
        printerError_ = result.second;
        if (result.first > 0)
            notice_ = tr("Sent job %1 to %2").arg(result.first).arg(printer);
        emit changed();
        if (result.first > 0)
            emit printed();
    });
}

void EditorPrint::invalidate()
{
    if (!active_)
        return;
    clear();
    error_ = tr("The text changed. Reopen print preview to use the latest version.");
    emit changed();
}

void EditorPrint::clear()
{
    ++session_;
    disconnect(edited_);
    active_ = false;
    debounce_.stop();
    if (cancel_)
        cancel_->store(true);
    rendering_ = discovering_ = false;
    start_ = end_ = page_ = count_ = 0;
    request_ = {};
    markdown_ = false;
    source_.clear();
    syntaxSelection_.reset();
    target_ = {};
    image_ = {};
    pdf_.clear();
    text_.clear();
    printers_.clear();
    error_.clear();
    notice_.clear();
    printerError_.clear();
    emit changed();
}
} // namespace HyprShelld
