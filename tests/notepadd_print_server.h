#pragma once

#include <QByteArray>

#include <cups/cups.h>
#include <cstring>
#include <future>
#include <memory>
#include <poll.h>
#include <sys/un.h>
#include <unistd.h>

namespace TestPrinter {
using Message = std::unique_ptr<ipp_t, decltype(&ippDelete)>;

enum class Reply { Accept, Reject, MissingId, Disconnect };

struct Capture {
    int jobs = 0;
    QByteArray path, uri, media, format, title, payload;
    int copies = 0;
    bool orientation = false;
};

inline void addPrinter(ipp_t *response, const char *name, int type)
{
    if (ippFindAttribute(response, "printer-name", IPP_TAG_NAME))
        ippAddSeparator(response);
    ippAddString(response, IPP_TAG_PRINTER, IPP_TAG_NAME, "printer-name", nullptr, name);
    ippAddInteger(response, IPP_TAG_PRINTER, IPP_TAG_ENUM, "printer-type", type | CUPS_PRINTER_COLOR);
    ippAddInteger(response, IPP_TAG_PRINTER, IPP_TAG_ENUM, "printer-state", IPP_PSTATE_IDLE);
    ippAddBoolean(response, IPP_TAG_PRINTER, "printer-is-accepting-jobs", !(type & CUPS_PRINTER_REJECTING));
    ippAddString(response, IPP_TAG_PRINTER, IPP_TAG_URI, "printer-uri-supported", nullptr,
                 ("ipp://localhost/printers/" + QByteArray(name)).constData());
}

inline int listenAt(const QByteArray &path)
{
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    if (path.isEmpty() || path.size() >= int(sizeof(address.sun_path)))
        return -1;
    std::memcpy(address.sun_path, path.constData(), path.size());
    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0)
        return -1;
    if (::bind(fd, reinterpret_cast<sockaddr *>(&address), sizeof(address)) || ::listen(fd, 1)) {
        ::close(fd);
        return -1;
    }
    return fd;
}

// The complete request is consumed by a private Unix socket, never a printer.
inline Capture serve(int listener, Reply reply)
{
    Capture capture;
    pollfd wait{listener, POLLIN, 0};
    if (::poll(&wait, 1, 1500) != 1)
        return capture;
    std::unique_ptr<http_t, decltype(&httpClose)> http(httpAcceptConnection(listener, 1), httpClose);
    if (!http)
        return capture;
    httpSetTimeout(http.get(), 2, nullptr, nullptr);
    char path[512];
    while (httpReadRequest(http.get(), path, sizeof(path)) == HTTP_STATE_POST) {
        if (httpUpdate(http.get()) != HTTP_STATUS_OK)
            break;
        if (httpGetExpect(http.get()) == HTTP_STATUS_CONTINUE)
            httpWriteResponse(http.get(), HTTP_STATUS_CONTINUE);
        Message request(ippNew(), ippDelete);
        if (ippRead(http.get(), request.get()) != IPP_STATE_DATA)
            break;
        Message response(ippNewResponse(request.get()), ippDelete);
        if (ippGetOperation(request.get()) == IPP_OP_CUPS_GET_PRINTERS) {
            addPrinter(response.get(), "Alpha", 0);
            addPrinter(response.get(), "Group", CUPS_PRINTER_CLASS);
            addPrinter(response.get(), "Office", CUPS_PRINTER_DEFAULT);
            addPrinter(response.get(), "Disabled", CUPS_PRINTER_REJECTING);
            addPrinter(response.get(), "Nearby", CUPS_PRINTER_DISCOVERED);
        } else if (ippGetOperation(request.get()) == IPP_OP_CUPS_GET_DEFAULT) {
            addPrinter(response.get(), "Office", CUPS_PRINTER_DEFAULT);
        } else if (ippGetOperation(request.get()) == IPP_OP_PRINT_JOB) {
            auto attribute = [&](const char *name) { return ippFindAttribute(request.get(), name, IPP_TAG_ZERO); };
            auto string = [&](const char *name) { return QByteArray(ippGetString(attribute(name), 0, nullptr)); };
            ++capture.jobs;
            capture.path = path;
            capture.uri = string("printer-uri");
            capture.title = string("job-name");
            capture.format = string("document-format");
            capture.media = string("media");
            capture.copies = ippGetInteger(attribute("copies"), 0);
            capture.orientation = attribute("orientation-requested");
            char bytes[4096];
            while (const auto count = httpRead2(http.get(), bytes, sizeof(bytes))) {
                if (count < 0)
                    return capture;
                capture.payload.append(bytes, count);
            }
            if (reply == Reply::Disconnect)
                break;
            if (reply == Reply::Reject)
                ippSetStatusCode(response.get(), IPP_STATUS_ERROR_NOT_AUTHORIZED);
            if (reply == Reply::Accept)
                ippAddInteger(response.get(), IPP_TAG_JOB, IPP_TAG_INTEGER, "job-id", 41);
        }
        httpSetKeepAlive(http.get(), HTTP_KEEPALIVE_ON);
        httpClearFields(http.get());
        httpSetField(http.get(), HTTP_FIELD_CONTENT_TYPE, "application/ipp");
        httpSetLength(http.get(), ippLength(response.get()));
        if (httpWriteResponse(http.get(), HTTP_STATUS_OK) < 0 || ippWrite(http.get(), response.get()) != IPP_STATE_DATA)
            break;
    }
    return capture;
}
} // namespace TestPrinter
