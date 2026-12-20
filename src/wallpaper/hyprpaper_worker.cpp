#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <hyprwire/hyprwire.hpp>
#include <hyprpaper_core-client.hpp>

#include <cerrno>
#include <csignal>
#include <cstring>
#include <iterator>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

using namespace Hyprutils::Memory;

namespace {
bool validText(const QString &text, qsizetype limit) {
    return text.size() <= limit && !text.contains(QChar::Null)
        && QString::fromUtf8(text.toUtf8()) == text;
}

QJsonObject result(bool success, const QString &error, qint64 pid = 0,
                   const QJsonArray &active = {}) {
    return {{QStringLiteral("success"), success},
            {QStringLiteral("error"), error},
            {QStringLiteral("peerPid"), QString::number(pid)},
            {QStringLiteral("active"), active}};
}

QJsonObject execute(const QJsonObject &request) {
    const auto kind = request.value(QStringLiteral("kind")).toString();
    const auto path = request.value(QStringLiteral("socket")).toString();
    const auto monitor = request.value(QStringLiteral("monitor")).toString();
    const auto image = request.value(QStringLiteral("path")).toString();
    const auto fit = request.value(QStringLiteral("fit")).toString();
    bool pidOk = false;
    const qint64 expectedPid = request.value(QStringLiteral("pid")).toString().toLongLong(&pidOk);
    const auto encodedPath = QFile::encodeName(path);
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    if ((kind != QStringLiteral("status") && kind != QStringLiteral("apply"))
        || !pidOk || expectedPid <= 0 || !QDir::isAbsolutePath(path)
        || !validText(path, 107) || encodedPath.size() >= qsizetype(sizeof(address.sun_path))
        || (kind == QStringLiteral("apply")
            && (!QDir::isAbsolutePath(image) || !validText(image, 4096)
                || !validText(monitor, 128)
                || (fit != QStringLiteral("cover") && fit != QStringLiteral("contain")
                    && fit != QStringLiteral("tile")))))
        return result(false, QStringLiteral("invalid-request"));

    std::memcpy(address.sun_path, encodedPath.constData(), encodedPath.size());
    // Type=simple can report the renderer running before its socket listens.
    // Wait only during discovery, within the worker's four-second deadline.
    int fd = -1;
    constexpr int startupDelaysMs[]{25, 50, 100, 200, 400, 500};
    for (size_t attempt = 0; ; ++attempt) {
        fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        if (fd < 0)
            return result(false, QStringLiteral("connection-failed"));
        if (::connect(fd, reinterpret_cast<sockaddr *>(&address), sizeof(address)) == 0)
            break;
        const int failure = errno;
        ::close(fd);
        if (kind != QStringLiteral("status") || attempt >= std::size(startupDelaysMs)
            || (failure != ENOENT && failure != ECONNREFUSED))
            return result(false, QStringLiteral("connection-failed"));
        ::usleep(startupDelaysMs[attempt] * 1000);
    }
    ucred credentials{};
    socklen_t length = sizeof(credentials);
    if (::getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &credentials, &length) != 0
        || length != sizeof(credentials) || credentials.uid != ::geteuid()
        || credentials.pid != expectedPid) {
        ::close(fd);
        return result(false, QStringLiteral("external-owner"));
    }

    // Hyprwire can block indefinitely in bind/send. This operation is isolated
    // from the coordinator and bounded both by its parent and this alarm.
    auto socket = Hyprwire::IClientSocket::open(fd);
    if (!socket)
        return result(false, QStringLiteral("connection-failed"));
    socket->addImplementation(makeShared<CCHyprpaperCoreImpl>(2));
    if (!socket->waitForHandshake())
        return result(false, QStringLiteral("protocol-failed"));
    auto offered = socket->getSpec("hyprpaper_core");
    if (!offered || offered->specVer() < 2)
        return result(false, QStringLiteral("incompatible-protocol"));
    auto implementation = makeShared<CCHyprpaperCoreImpl>(2);
    auto managerObject = socket->bindProtocol(implementation->protocol(), 2);
    if (!managerObject)
        return result(false, QStringLiteral("protocol-failed"));
    CCHyprpaperCoreManagerObject manager(std::move(managerObject));

    bool succeeded = kind == QStringLiteral("status");
    QString error;
    if (kind == QStringLiteral("apply")) {
        auto object = manager.sendGetWallpaperObject();
        if (!object)
            return result(false, QStringLiteral("protocol-failed"));
        CCHyprpaperWallpaperObject wallpaper(std::move(object));
        bool finished = false;
        wallpaper.setSuccess([&] { succeeded = true; finished = true; });
        wallpaper.setFailed([&](uint32_t code) {
            finished = true;
            error = code == HYPRPAPER_CORE_APPLYING_ERROR_INVALID_PATH
                ? QStringLiteral("invalid-path")
                : code == HYPRPAPER_CORE_APPLYING_ERROR_INVALID_MONITOR
                ? QStringLiteral("invalid-monitor") : QStringLiteral("apply-failed");
        });
        const auto imageBytes = image.toUtf8();
        const auto monitorBytes = monitor.toUtf8();
        wallpaper.sendPath(imageBytes.constData());
        wallpaper.sendMonitorName(monitorBytes.constData());
        wallpaper.sendFitMode(fit == QStringLiteral("contain")
            ? HYPRPAPER_CORE_WALLPAPER_FIT_MODE_CONTAIN
            : fit == QStringLiteral("tile") ? HYPRPAPER_CORE_WALLPAPER_FIT_MODE_TILE
                                            : HYPRPAPER_CORE_WALLPAPER_FIT_MODE_COVER);
        wallpaper.sendApply();
        while (!finished) {
            if (!socket->dispatchEvents(true))
                return result(false, QStringLiteral("connection-lost"));
        }
        wallpaper.sendDestroy();
        if (!succeeded)
            return result(false, error, credentials.pid);
    }

    auto statusObject = manager.sendGetStatusObject();
    if (!statusObject)
        return result(false, QStringLiteral("protocol-failed"));
    CCHyprpaperStatusObject status(std::move(statusObject));
    QJsonArray active;
    bool invalidStatus = false;
    status.setActiveWallpaper([&](const char *name, const char *wallpaper) {
        const auto output = QString::fromUtf8(name);
        const auto file = QString::fromUtf8(wallpaper);
        if (active.size() >= 64 || !validText(output, 128) || !validText(file, 4096)) {
            invalidStatus = true;
            return;
        }
        active.append(QJsonObject{{QStringLiteral("monitor"), output},
                                  {QStringLiteral("path"), file}});
    });
    socket->roundtrip();
    if (invalidStatus || !socket->dispatchEvents(false))
        return result(false, QStringLiteral("protocol-failed"));
    return result(succeeded, error, credentials.pid, active);
}
} // namespace

int main(int argc, char **argv) {
    QCoreApplication application(argc, argv);
    if (argc != 1)
        return 2;
    ::signal(SIGPIPE, SIG_IGN);
    ::alarm(4);
    QFile input;
    if (!input.open(STDIN_FILENO, QIODevice::ReadOnly))
        return 2;
    QByteArray bytes;
    while (bytes.size() <= 32768) {
        const auto chunk = input.read(32769 - bytes.size());
        if (chunk.isEmpty())
            break;
        bytes += chunk;
    }
    QJsonParseError error;
    const auto document = QJsonDocument::fromJson(bytes, &error);
    if (bytes.size() > 32768 || error.error != QJsonParseError::NoError || !document.isObject())
        return 2;
    const auto response = execute(document.object());
    QFile output;
    if (!output.open(STDOUT_FILENO, QIODevice::WriteOnly))
        return 2;
    const auto encoded = QJsonDocument(response).toJson(QJsonDocument::Compact);
    return output.write(encoded) == encoded.size() && output.flush() ? 0 : 2;
}
