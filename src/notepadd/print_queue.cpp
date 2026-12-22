#include "print_queue.h"

#include "print_layout.h"

#include <QCoreApplication>
#include <QScopeGuard>
#include <QUrl>

#include <algorithm>
#include <cups/cups.h>
#include <memory>

namespace HyprShelld::PrintQueue {
namespace {

using Connection = std::unique_ptr<http_t, decltype(&httpClose)>;
using Message = std::unique_ptr<ipp_t, decltype(&ippDelete)>;

QString tr(const char *text)
{
    return QCoreApplication::translate("PrintQueue", text);
}

const char *mediaName(QPageSize::PageSizeId size)
{
    switch (size) {
    case QPageSize::A4: return "iso_a4_210x297mm";
    case QPageSize::A5: return "iso_a5_148x210mm";
    case QPageSize::Letter: return "na_letter_8.5x11in";
    case QPageSize::Legal: return "na_legal_8.5x14in";
    default: return nullptr;
    }
}

struct Queue {
    QString name;
    bool group;
    bool rejecting;
};

// Use the configured scheduler for both listing and delivery. Keep its
// credentials and network activity out of preview and PDF export.
Connection connectScheduler(QString &error)
{
    Connection http(httpConnect2(cupsServer(), ippPort(), nullptr, AF_UNSPEC, cupsEncryption(), 1, 2000, nullptr),
                    httpClose);
    if (!http)
        error = tr("Could not reach CUPS. Check the print service or save a PDF.");
    else
        httpSetTimeout(http.get(), 8, nullptr, nullptr);
    return http;
}

QList<Queue> queues(http_t *http, QString &error)
{
    cups_dest_t *destinations = nullptr;
    const int count = cupsGetDests2(http, &destinations);
    const auto release = qScopeGuard([&] { cupsFreeDests(count, destinations); });
    QList<Queue> result;
    for (int i = 0; i < count; ++i) {
        const auto &dest = destinations[i];
        if (dest.instance || !dest.name)
            continue;
        const auto name = QString::fromUtf8(dest.name);
        const auto *flags = cupsGetOption("printer-type", dest.num_options, dest.options);
        const int type = flags ? QByteArray(flags).toInt() : 0;
        if (name.isEmpty() || name == "." || name == ".." || name.contains('/') || name.toUtf8() != dest.name
            || (type & (CUPS_PRINTER_DISCOVERED | CUPS_PRINTER_SCANNER | CUPS_PRINTER_3D)))
            continue;
        const auto *accepting = cupsGetOption("printer-is-accepting-jobs", dest.num_options, dest.options);
        const bool rejecting = (type & CUPS_PRINTER_REJECTING) || (accepting && !qstricmp(accepting, "false"));
        const Queue queue{name, bool(type & CUPS_PRINTER_CLASS), rejecting};
        if (dest.is_default)
            result.prepend(queue);
        else
            result.append(queue);
    }
    if (result.isEmpty())
        error = tr("No configured printers found. Check your CUPS printers or save a PDF.");
    return result;
}

const char *noPassword(const char *, http_t *, const char *, const char *, void *)
{
    return nullptr;
}

} // namespace

QStringList printers(QString &error)
{
    error.clear();
    cupsSetPasswordCB2(noPassword, nullptr);
    const auto reset = qScopeGuard([] { cupsSetPasswordCB2(nullptr, nullptr); });
    QStringList names;
    if (auto http = connectScheduler(error)) {
        for (const auto &queue : queues(http.get(), error))
            names.append(queue.name);
    }
    return names;
}

int submit(const QString &name, const QByteArray &pdf, const QPageLayout &page, int copies, QString &error)
{
    error.clear();
    const auto *media = mediaName(page.pageSize().id());
    if (name.isEmpty() || !page.isValid() || !media || copies < 1 || copies > maxCopies
        || !pdf.startsWith("%PDF-") || pdf.size() > PrintLayout::maxBytes) {
        error = tr("Check the printer, copy count and paper size before printing.");
        return 0;
    }

    cupsSetPasswordCB2(noPassword, nullptr);
    const auto reset = qScopeGuard([] { cupsSetPasswordCB2(nullptr, nullptr); });
    auto http = connectScheduler(error);
    if (!http)
        return 0;

    const auto available = queues(http.get(), error);
    const auto selected = std::find_if(available.cbegin(), available.cend(),
                                       [&](const Queue &queue) { return queue.name == name; });
    if (selected == available.cend() || selected->rejecting) {
        error = tr("The selected printer is no longer available or is rejecting jobs. Refresh printers.");
        return 0;
    }

    const auto resource = (selected->group ? "/classes/" : "/printers/") + QUrl::toPercentEncoding(name);
    const auto uri = "ipp://localhost" + resource;
    Message request(ippNewRequest(IPP_OP_PRINT_JOB), ippDelete);
    ippAddString(request.get(), IPP_TAG_OPERATION, IPP_TAG_URI, "printer-uri", nullptr, uri.constData());
    ippAddString(request.get(), IPP_TAG_OPERATION, IPP_TAG_NAME, "requesting-user-name", nullptr, cupsUser());
    ippAddString(request.get(), IPP_TAG_OPERATION, IPP_TAG_NAME, "job-name", nullptr, "Notepadd");
    ippAddString(request.get(), IPP_TAG_OPERATION, IPP_TAG_MIMETYPE, "document-format", nullptr, CUPS_FORMAT_PDF);
    ippAddInteger(request.get(), IPP_TAG_JOB, IPP_TAG_INTEGER, "copies", copies);
    // The preview PDF already includes orientation and margins.
    ippAddString(request.get(), IPP_TAG_JOB, IPP_TAG_KEYWORD, "media", nullptr, media);

    // One fixed-length Print-Job keeps an interrupted upload from finalizing
    // a partial document. Never replay the bytes after an ambiguous response.
    const auto length = ippLength(request.get()) + pdf.size();
    if (cupsSendRequest(http.get(), request.get(), resource.constData(), length) != HTTP_STATUS_CONTINUE) {
        error = tr("CUPS could not accept this request. Check printer access and availability.");
        return 0;
    }
    if (cupsWriteRequestData(http.get(), pdf.constData(), pdf.size()) == HTTP_STATUS_CONTINUE) {
        Message response(cupsGetResponse(http.get(), resource.constData()), ippDelete);
        if (response) {
            if (ippGetStatusCode(response.get()) > IPP_STATUS_OK_CONFLICTING) {
                error = tr("CUPS rejected the print job. Check the printer, its settings and your access.");
                return 0;
            }
            auto *id = ippFindAttribute(response.get(), "job-id", IPP_TAG_INTEGER);
            if (id && ippGetInteger(id, 0) > 0)
                return ippGetInteger(id, 0);
        }
    }
    error = tr("Printing could not be confirmed. Check the printer queue before trying again.");
    return 0;
}

} // namespace HyprShelld::PrintQueue
