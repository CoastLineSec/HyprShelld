#include "attachment_pdf.h"
#include "email_attachment.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QImage>

#include <poppler-document.h>
#include <poppler-page-renderer.h>
#include <poppler-page.h>

#include <algorithm>
#include <memory>
#include <mutex>

namespace HyprShelld {
namespace {

using namespace Qt::StringLiterals;

QVariantMap unavailable()
{
    return {{u"error"_s, QCoreApplication::translate("EmailAttachments", "This PDF can’t be previewed.")}};
}

} // namespace

QVariantMap attachmentPdfPreview(const QByteArray &data, int page)
{
    if (!data.startsWith("%PDF-") || data.size() > EmailAttachment::maxFileBytes || page < 0)
        return unavailable();

    // Poppler's default diagnostic handler can print document contents to stderr.
    static std::once_flag diagnostics;
    std::call_once(diagnostics, [] {
        poppler::set_debug_error_function([](const std::string &, void *) {}, nullptr);
    });

    std::unique_ptr<poppler::document> document(
        poppler::document::load_from_raw_data(data.constData(), static_cast<int>(data.size())));
    if (!document || !poppler::page_renderer::can_render())
        return unavailable();
    if (document->is_locked())
        return {{u"error"_s, QCoreApplication::translate("EmailAttachments", "This PDF requires a password.")}};

    const int count = document->pages();
    if (count > 1000)
        return {{u"error"_s, QCoreApplication::translate("EmailAttachments", "This PDF has too many pages to preview.")}};
    if (page >= count)
        return unavailable();
    std::unique_ptr<poppler::page> source(document->create_page(page));
    if (!source)
        return unavailable();

    const auto box = source->page_rect();
    const double width = box.width();
    const double height = box.height();
    if (!(width >= 1 && width <= 14400 && height >= 1 && height <= 14400))
        return unavailable();

    // Limit the actual render slice, including documents with rotated pages.
    constexpr int edge = 1440;
    const double scale = std::min(4.0, edge / std::max(width, height));
    const double dpi = 72 * scale;
    const auto orientation = source->orientation();
    const bool sideways = orientation == poppler::page::landscape || orientation == poppler::page::seascape;
    const int w = std::max(1, qRound((sideways ? height : width) * scale));
    const int h = std::max(1, qRound((sideways ? width : height) * scale));
    poppler::page_renderer renderer;
    renderer.set_image_format(poppler::image::format_rgb24);
    renderer.set_render_hints(poppler::page_renderer::antialiasing | poppler::page_renderer::text_antialiasing);
    const auto pixels = renderer.render_page(source.get(), dpi, dpi, 0, 0, w, h);
    if (!pixels.is_valid() || pixels.format() != poppler::image::format_rgb24
        || pixels.width() != w || pixels.height() != h)
        return unavailable();

    const QImage frame(reinterpret_cast<const uchar *>(pixels.const_data()), w, h,
                       pixels.bytes_per_row(), QImage::Format_RGB888);
    QBuffer png;
    if (!png.open(QIODevice::WriteOnly) || !frame.save(&png, "PNG"))
        return unavailable();
    return {{u"image"_s, u"data:image/png;base64,"_s + QString::fromLatin1(png.data().toBase64())},
            {u"page"_s, page}, {u"pageCount"_s, count}};
}

} // namespace HyprShelld
