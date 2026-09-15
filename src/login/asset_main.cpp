#include "asset.h"
#include <QCoreApplication>
#include <QFile>
#include <QImageReader>
#include <csignal>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    if (argc != 2 || QByteArray(argv[1]) != "--sanitize-stdin" || ::getuid() == 0
        || ::getuid() != ::geteuid() || ::getgid() != ::getegid()) return 1;
    const rlimit memory{512 * 1024 * 1024, 512 * 1024 * 1024};
    const rlimit cpu{4, 4}, core{0, 0}, files{32, 32};
    if (::setrlimit(RLIMIT_AS, &memory) || ::setrlimit(RLIMIT_CPU, &cpu)
        || ::setrlimit(RLIMIT_CORE, &core) || ::setrlimit(RLIMIT_NOFILE, &files)
        || ::prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0)) return 1;
    ::alarm(5);
    QCoreApplication app(argc, argv);
    QFile input;
    if (!input.open(STDIN_FILENO, QIODevice::ReadOnly)) return 1;
    QByteArray bytes;
    for (;;) {
        const auto part = input.read(qMin<qsizetype>(64 * 1024,
            HyprShelld::Login::maximumSanitizedBytes + 1 - bytes.size()));
        if (part.isEmpty()) break;
        bytes += part;
        if (bytes.size() > HyprShelld::Login::maximumSanitizedBytes) return 1;
    }
    if (bytes.isEmpty() || bytes.size() > HyprShelld::Login::maximumSanitizedBytes) return 1;
    QBuffer buffer(&bytes);
    if (!buffer.open(QIODevice::ReadOnly)) return 1;
    QImageReader::setAllocationLimit(64);
    QImageReader reader(&buffer);
    reader.setDecideFormatFromContent(true);
    reader.setAutoTransform(true);
    const auto format = reader.format();
    const auto size = reader.size();
    if ((format != "png" && format != "jpeg" && format != "jpg") || !size.isValid()
        || size.width() > 2560 || size.height() > 2560
        || qint64(size.width()) * size.height() > HyprShelld::Login::maximumSanitizedPixels
        || ((format == "jpeg" || format == "jpg") && !bytes.endsWith(QByteArray::fromHex("ffd9")))) return 1;
    const auto clean = HyprShelld::Login::sanitizeImage(reader.read());
    if (clean.isEmpty()) return 1;
    QFile output;
    return output.open(STDOUT_FILENO, QIODevice::WriteOnly)
        && output.write(clean) == clean.size() && output.flush() ? 0 : 1;
}
