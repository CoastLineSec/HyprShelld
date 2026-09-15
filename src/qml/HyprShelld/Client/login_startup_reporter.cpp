#include "login_startup_reporter.h"

#include <QPromise>
#include <QThreadPool>

#include <array>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

namespace HyprShelld {
namespace {

using Clock = std::chrono::steady_clock;
constexpr auto ioTimeout = std::chrono::milliseconds(250);
constexpr auto contextPrefix = "HSD_FRAME_V1\n";
constexpr auto frameSuffix = "FRAME_QUEUED\n";

class Descriptor {
public:
    explicit Descriptor(int value = -1) : value_(value) {}
    ~Descriptor() { if (value_ >= 0) ::close(value_); }
    Descriptor(const Descriptor &) = delete;
    Descriptor &operator=(const Descriptor &) = delete;
    Descriptor(Descriptor &&other) noexcept : value_(other.value_) { other.value_ = -1; }
    int get() const { return value_; }
private:
    int value_;
};

bool ownedDirectory(int descriptor, bool privateMode) {
    struct stat st {};
    return descriptor >= 0 && ::fstat(descriptor, &st) == 0
        && S_ISDIR(st.st_mode) && st.st_uid == ::geteuid()
        && (privateMode ? (st.st_mode & 07777) == 0700 : (st.st_mode & 0022) == 0);
}

Descriptor childDirectory(int parent, const char *name, bool privateMode) {
    const int descriptor = ::openat(parent, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (!ownedDirectory(descriptor, privateMode)) {
        if (descriptor >= 0) ::close(descriptor);
        return Descriptor{};
    }
    return Descriptor{descriptor};
}

Descriptor runtimeDirectory(const QByteArray &path) {
    if (!path.startsWith('/') || path.size() > 1024 || path.contains('\0')
        || path.endsWith('/') || path.contains("//")) return Descriptor{};
    int descriptor = ::open("/", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    for (const auto &part : path.mid(1).split('/')) {
        if (part.isEmpty() || part == "." || part == ".." || part.size() > 255) {
            if (descriptor >= 0) ::close(descriptor);
            return Descriptor{};
        }
        const int next = ::openat(descriptor, part.constData(),
            O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (descriptor >= 0) ::close(descriptor);
        descriptor = next;
        if (descriptor < 0) return Descriptor{};
    }
    if (!ownedDirectory(descriptor, true)) {
        if (descriptor >= 0) ::close(descriptor);
        return Descriptor{};
    }
    return Descriptor{descriptor};
}

bool validSignature(const QByteArray &signature) {
    if (signature.isEmpty() || signature.size() > 128) return false;
    for (const auto c : signature) {
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
              || (c >= '0' && c <= '9') || c == '_' || c == '-')) return false;
    }
    return true;
}

bool lowerHex(const QByteArray &value, qsizetype size) {
    if (value.size() != size) return false;
    for (const auto c : value)
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    return true;
}

QByteArray readContext(int directory, const QByteArray &name) {
    const Descriptor file{::openat(directory, name.constData(),
        O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC)};
    struct stat st {};
    constexpr auto expectedSize = sizeof("HSD_FRAME_V1\n") - 1 + 64 + 1 + 24 + 1;
    if (file.get() < 0 || ::fstat(file.get(), &st) != 0 || !S_ISREG(st.st_mode)
        || st.st_uid != ::geteuid() || (st.st_mode & 07777) != 0600
        || st.st_nlink != 1 || st.st_size != expectedSize) return {};
    std::array<char, expectedSize + 1> bytes {};
    const auto count = ::read(file.get(), bytes.data(), bytes.size());
    if (count != expectedSize) return {};
    return QByteArray(bytes.data(), expectedSize);
}

bool ownedSocket(int directory) {
    struct stat st {};
    return ::fstatat(directory, "frame.sock", &st, AT_SYMLINK_NOFOLLOW) == 0
        && S_ISSOCK(st.st_mode) && st.st_uid == ::geteuid()
        && (st.st_mode & 07777) == 0600;
}

template<typename Result, typename Work>
void runAsync(QFutureWatcher<Result> &watcher, Work work) {
    auto promise = std::make_shared<QPromise<Result>>();
    promise->start();
    watcher.setFuture(promise->future());
    QThreadPool::globalInstance()->start([promise, work = std::move(work)] {
        // Status reporting must never propagate an exception into the shell.
        try { promise->addResult(work()); }
        catch (...) { promise->addResult(Result{}); }
        promise->finish();
    });
}

} // namespace

struct LoginStartupContext {
    Descriptor directory;
    Descriptor channelDirectory;
    QByteArray fileName;
    QByteArray contents;
    QByteArray token;
    QByteArray socketPath;
    LoginStartupContext(Descriptor directory, Descriptor channelDirectory)
        : directory(std::move(directory)), channelDirectory(std::move(channelDirectory)) {}
};

namespace {

std::shared_ptr<LoginStartupContext> discover(const QByteArray &runtime, const QByteArray &signature) {
    if (!validSignature(signature)) return {};
    const auto root = runtimeDirectory(runtime);
    if (root.get() < 0) return {};
    const auto shell = childDirectory(root.get(), "hyprshelld", false);
    if (shell.get() < 0) return {};
    auto contexts = childDirectory(shell.get(), "login-startup", true);
    if (contexts.get() < 0) return {};
    const auto fileName = signature + ".ctx";
    const auto contents = readContext(contexts.get(), fileName);
    const auto parts = contents.split('\n');
    if (parts.size() != 4 || parts.at(0) != "HSD_FRAME_V1"
        || !lowerHex(parts.at(1), 64) || !lowerHex(parts.at(2), 24)
        || !parts.at(3).isEmpty()) return {};
    const auto channelName = "hsd-login." + parts.at(2);
    auto channel = childDirectory(root.get(), channelName.constData(), true);
    if (channel.get() < 0 || !ownedSocket(channel.get())) return {};
    const auto socketPath = runtime + '/' + channelName + "/frame.sock";
    if (socketPath.size() >= qsizetype(sizeof(sockaddr_un::sun_path))) return {};
    auto context = std::make_shared<LoginStartupContext>(std::move(contexts), std::move(channel));
    context->fileName = fileName;
    context->contents = contents;
    context->token = parts.at(1);
    context->socketPath = socketPath;
    return context;
}

bool deliver(const std::shared_ptr<LoginStartupContext> &context) {
    const auto deadline = Clock::now() + ioTimeout;
    if (readContext(context->directory.get(), context->fileName) != context->contents
        || !ownedSocket(context->channelDirectory.get())) return false;
    const Descriptor socket{::socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0)};
    if (socket.get() < 0) return false;
    sockaddr_un address {};
    address.sun_family = AF_UNIX;
    std::memcpy(address.sun_path, context->socketPath.constData(), size_t(context->socketPath.size()));
    if (::connect(socket.get(), reinterpret_cast<const sockaddr *>(&address), sizeof(address)) != 0) return false;
    const auto message = QByteArray(contextPrefix) + context->token + '\n' + frameSuffix;
    while (Clock::now() < deadline) {
        if (::send(socket.get(), message.constData(), size_t(message.size()), MSG_NOSIGNAL) == message.size()) return true;
        if (errno == EINTR) continue;
        if (errno != EAGAIN && errno != EWOULDBLOCK) return false;
        pollfd writable {socket.get(), POLLOUT, 0};
        const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now()).count();
        if (remaining <= 0 || ::poll(&writable, 1, int(remaining)) == 0) return false;
        if (Clock::now() >= deadline) return false;
    }
    return false;
}

} // namespace

LoginStartupReporter::LoginStartupReporter(QObject *parent)
    : LoginStartupReporter(parent, qgetenv("XDG_RUNTIME_DIR"), qgetenv("HYPRLAND_INSTANCE_SIGNATURE")) {}

LoginStartupReporter::LoginStartupReporter(QObject *parent, const QByteArray &runtime,
                                         const QByteArray &signature) : QObject(parent) {
    connect(&discovery_, &QFutureWatcherBase::finished, this, [this] {
        context_ = discovery_.result();
        disconnect(&discovery_, nullptr, this, nullptr);
        discovery_.setFuture({});
        observeSurface();
        emit contextChecked(bool(context_));
    });
    connect(&delivery_, &QFutureWatcherBase::finished, this, [this] {
        context_.reset();
        emit finished(delivery_.result());
    });
    runAsync(discovery_, [runtime, signature] { return discover(runtime, signature); });
}

LoginStartupReporter::~LoginStartupReporter() { disconnectWindow(); }

void LoginStartupReporter::setSurface(QQuickItem *surface) {
    if (surface_ == surface) return;
    surface_ = surface;
    observeSurface();
    emit surfaceChanged();
}

void LoginStartupReporter::observeSurface() {
    disconnect(surfaceWindowConnection_);
    disconnect(surfaceDestroyedConnection_);
    disconnectWindow();
    if (context_ && surface_ && !attempted_) {
        surfaceWindowConnection_ = connect(surface_, &QQuickItem::windowChanged,
            this, [this] { observeWindow(); });
        surfaceDestroyedConnection_ = connect(surface_, &QObject::destroyed,
            this, [this] { disconnectWindow(); });
    }
    observeWindow();
}

void LoginStartupReporter::setOutputName(const QString &name) {
    if (outputName_ == name) return;
    outputName_ = name;
    if (window_ && !name.isEmpty()) window_->update();
    emit outputNameChanged();
}

void LoginStartupReporter::disconnectWindow() {
    ++windowGeneration_;
    disconnect(frameConnection_);
    disconnect(windowDestroyedConnection_);
    frameConnection_ = {};
    windowDestroyedConnection_ = {};
    window_ = nullptr;
}

void LoginStartupReporter::observeWindow() {
    disconnectWindow();
    if (attempted_ || !context_ || !surface_ || !surface_->window()) return;
    window_ = surface_->window();
    const auto generation = windowGeneration_;
    frameConnection_ = connect(window_, &QQuickWindow::frameSwapped,
        this, [this, generation] { queuedFrame(generation); }, Qt::QueuedConnection);
    windowDestroyedConnection_ = connect(window_, &QObject::destroyed,
        this, [this] { disconnectWindow(); });
    // Discovery may finish after the first static frame; request an actual new one.
    window_->update();
}

void LoginStartupReporter::queuedFrame(quint64 generation) {
    if (generation != windowGeneration_ || attempted_ || !context_ || !surface_ || !window_
        || surface_->window() != window_ || outputName_.isEmpty()
        || !surface_->isVisible() || surface_->opacity() <= 0
        || surface_->width() <= 0 || surface_->height() <= 0
        || !window_->isVisible() || !window_->isExposed() || !window_->screen()
        || window_->width() <= 0 || window_->height() <= 0) return;
    for (auto *parent = surface_->parentItem(); parent; parent = parent->parentItem())
        if (parent->opacity() <= 0) return;
    attempted_ = true;
    disconnectWindow();
    disconnect(surfaceWindowConnection_);
    disconnect(surfaceDestroyedConnection_);
    runAsync(delivery_, [context = context_] { return deliver(context); });
}

} // namespace HyprShelld
