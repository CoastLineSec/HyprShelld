// Fixed optional-login launcher. Advisory feedback never grants session authority.
#include "startup_status.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <dirent.h>
#include <poll.h>
#include <sstream>
#include <string>
#include <string_view>
#include <sys/file.h>
#include <sys/prctl.h>
#include <sys/signalfd.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

#ifndef HSD_SESSION_PREPARE
#define HSD_SESSION_PREPARE "/usr/lib/hyprshelld/login-desktop-prepare"
#endif
#ifndef HSD_SESSION_CONFIG
#define HSD_SESSION_CONFIG "/etc/hyprshelld/login/desktop.lua"
#endif
#ifndef HSD_SESSION_WATCHDOG
#define HSD_SESSION_WATCHDOG "/usr/bin/start-hyprland"
#endif
#ifndef HSD_SESSION_COMPOSITOR
#define HSD_SESSION_COMPOSITOR "/usr/bin/Hyprland"
#endif
#ifndef HSD_SESSION_CLEANUP
#define HSD_SESSION_CLEANUP "/usr/lib/hyprshelld/login-desktop-cleanup"
#endif

namespace {
using namespace HsdLogin;
struct Fd {
    int n = -1;
    Fd() = default;
    explicit Fd(int fd) : n(fd) {}
    Fd(const Fd&) = delete;
    Fd& operator=(const Fd&) = delete;
    Fd(Fd&& other) noexcept : n(other.n) { other.n = -1; }
    Fd& operator=(Fd&& other) noexcept {
        if (this != &other) { if (n >= 0) close(n); n = other.n; other.n = -1; }
        return *this;
    }
    ~Fd() { if (n >= 0) close(n); }
    explicit operator bool() const { return n >= 0; }
};
std::string env(const char* key) { const char* v = getenv(key); return v ? v : ""; }
bool hex(std::string_view s, size_t size) {
    return s.size() == size && std::all_of(s.begin(), s.end(), [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    });
}
bool signature(std::string_view s) {
    return !s.empty() && s.size() <= 128 && s != "." && s != ".." &&
        std::all_of(s.begin(), s.end(), [](char c) {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                   (c >= '0' && c <= '9') || c == '-' || c == '_';
        });
}
struct Attempt {
    std::uint64_t generation = 0;
    Token token{};
    bool valid = false;
    explicit Attempt(std::string_view value) {
        const auto colon = value.find(':');
        if (colon == std::string_view::npos || colon == 0 || colon > 20 ||
            !hex(value.substr(colon + 1), 64)) return;
        const auto [end, ec] = std::from_chars(value.data(), value.data() + colon, generation);
        valid = ec == std::errc{} && end == value.data() + colon && generation != 0 &&
                parseToken(value.substr(colon + 1), token);
    }
    bool report(Op op) const {
        return valid && exchange({op, generation, token}).code == Code::Ok;
    }
};
bool owned(int fd, mode_t type, mode_t mode, bool strict = true) {
    struct stat st{};
    return fstat(fd, &st) == 0 && (st.st_mode & S_IFMT) == type && st.st_uid == geteuid() &&
        (type != S_IFREG || st.st_nlink == 1) &&
        (strict ? (st.st_mode & 07777) == mode : (st.st_mode & 0022) == 0);
}
Fd directory(int parent, const char* name, bool create, bool strict = true) {
    if (create && mkdirat(parent, name, 0700) != 0 && errno != EEXIST) return {};
    Fd fd(openat(parent, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    return fd && owned(fd.n, S_IFDIR, 0700, strict) ? std::move(fd) : Fd{};
}
Fd openDirectoryPath(const std::string& path, bool create) {
    Fd current(open("/", O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    for (size_t begin = 1; current && begin < path.size();) {
        const auto end = path.find('/', begin);
        const auto part = path.substr(begin, end == std::string::npos ? end : end - begin);
        if (part.empty() || part == "." || part == "..") return {};
        Fd next(openat(current.n, part.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
        if (!next && create && errno == ENOENT && owned(current.n, S_IFDIR, 0700, false))
            next = directory(current.n, part.c_str(), true);
        current = std::move(next);
        if (end == std::string::npos) break;
        begin = end + 1;
    }
    return current;
}
struct Runtime {
    std::string path;
    Fd root;
    Runtime() : path(env("XDG_RUNTIME_DIR")) {
        if (path.empty() || path.front() != '/' || path.size() > 70 || path.back() == '/') return;
        root = openDirectoryPath(path, false);
        if (!root || !owned(root.n, S_IFDIR, 0700)) root = Fd{};
    }
    Fd contexts(bool create) const {
        if (!root) return {};
        auto parent = directory(root.n, "hyprshelld", create, false);
        return parent ? directory(parent.n, "login-startup", create) : Fd{};
    }
};
std::string contextText(const Attempt& a, std::string_view channel) {
    return "HSD_FRAME_V1\n" + tokenHex(a.token) + "\n" + std::string(channel) + "\n";
}
bool readContext(int dir, const std::string& name, std::string_view expected) {
    Fd fd(openat(dir, name.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC));
    if (!fd || !owned(fd.n, S_IFREG, 0600)) return false;
    std::array<char, 128> data{};
    auto n = read(fd.n, data.data(), data.size());
    return n >= 0 && std::string_view(data.data(), static_cast<size_t>(n)) == expected;
}
bool address(std::string_view path, sockaddr_un& addr) {
    if (path.empty() || path.size() >= sizeof(addr.sun_path)) return false;
    addr.sun_family = AF_UNIX;
    std::memcpy(addr.sun_path, path.data(), path.size());
    return true;
}
bool sendDatagram(std::string_view path, std::string_view message) {
    sockaddr_un addr{};
    if (!address(path, addr)) return false;
    Fd fd(socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0));
    return fd && sendto(fd.n, message.data(), message.size(), MSG_NOSIGNAL,
                       reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == static_cast<ssize_t>(message.size());
}
bool publishContext(const Attempt& a) {
    Runtime r;
    const auto channel = env("HSD_LOGIN_FRAME_CHANNEL");
    const auto sig = env("HYPRLAND_INSTANCE_SIGNATURE");
    if (!a.valid || !r.root || !hex(channel, 24) || !signature(sig)) return false;
    auto dir = directory(r.root.n, ("hsd-login." + channel).c_str(), false);
    struct stat st{};
    if (!dir || fstatat(dir.n, "frame.sock", &st, AT_SYMLINK_NOFOLLOW) != 0 ||
        !S_ISSOCK(st.st_mode) || st.st_uid != geteuid() || (st.st_mode & 0777) != 0600) return false;
    auto contexts = r.contexts(true);
    if (!contexts) return false;
    const auto name = sig + ".ctx";
    const auto text = contextText(a, channel);
    Fd file(openat(contexts.n, name.c_str(), O_WRONLY | O_NOFOLLOW | O_CREAT | O_EXCL | O_CLOEXEC, 0600));
    if (!file) return false; // No replacement of another instance's context.
    bool ok = write(file.n, text.data(), text.size()) == static_cast<ssize_t>(text.size()) && fsync(file.n) == 0;
    const auto announcement = "HSD_CONTEXT_V1\n" + tokenHex(a.token) + "\n" + sig + "\n";
    ok = ok && sendDatagram(r.path + "/hsd-login." + channel + "/frame.sock", announcement);
    if (!ok) unlinkat(contexts.n, name.c_str(), 0);
    return ok;
}
struct Channel {
    Runtime runtime;
    std::string id, dirname, context;
    Fd dir, frame, notify;
    const Attempt& attempt;
    explicit Channel(const Attempt& a) : attempt(a) {
        if (!runtime.root) return;
        Token random{};
        if (!randomToken(random)) return;
        id = tokenHex(random).substr(0, 24);
        dirname = "hsd-login." + id;
        if (mkdirat(runtime.root.n, dirname.c_str(), 0700) != 0) return;
        dir = directory(runtime.root.n, dirname.c_str(), false);
        if (!dir) return;
        if (a.valid) frame = bindSocket("frame.sock");
        // Do not take an existing supervisor's notification channel.
        if (env("NOTIFY_SOCKET").empty()) notify = bindSocket("notify.sock");
    }
    Fd bindSocket(const char* name) {
        sockaddr_un addr{};
        if (!address(runtime.path + "/" + dirname + "/" + name, addr)) return {};
        Fd fd(socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0));
        int enabled = 1;
        if (!fd || setsockopt(fd.n, SOL_SOCKET, SO_PASSCRED, &enabled, sizeof(enabled)) != 0 ||
            bind(fd.n, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) return {};
        if (fchmodat(dir.n, name, 0600, 0) != 0) { unlinkat(dir.n, name, 0); return {}; }
        return fd;
    }
    void retireContext() {
        if (context.empty()) return;
        auto contexts = runtime.contexts(false);
        const auto name = context + ".ctx";
        if (contexts && readContext(contexts.n, name, contextText(attempt, id)))
            unlinkat(contexts.n, name.c_str(), 0);
        context.clear();
    }
    ~Channel() {
        retireContext();
        if (dir) {
            if (frame) unlinkat(dir.n, "frame.sock", 0);
            if (notify) unlinkat(dir.n, "notify.sock", 0);
            unlinkat(runtime.root.n, dirname.c_str(), AT_REMOVEDIR);
        }
    }
};
struct Datagram { std::string text; ucred peer{}; bool valid = false; };
Datagram receive(int fd) {
    Datagram result;
    std::array<char, 256> data{};
    alignas(cmsghdr) std::array<char, CMSG_SPACE(sizeof(ucred)) + CMSG_SPACE(sizeof(int) * 16)> control{};
    iovec io{data.data(), data.size()};
    msghdr msg{};
    msg.msg_iov = &io; msg.msg_iovlen = 1; msg.msg_control = control.data(); msg.msg_controllen = control.size();
    auto n = recvmsg(fd, &msg, MSG_DONTWAIT | MSG_CMSG_CLOEXEC);
    if (n < 0) return result;
    bool creds = false, bad = (msg.msg_flags & (MSG_TRUNC | MSG_CTRUNC)) != 0;
    for (cmsghdr* c = CMSG_FIRSTHDR(&msg); c; c = CMSG_NXTHDR(&msg, c)) {
        if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_CREDENTIALS && c->cmsg_len == CMSG_LEN(sizeof(ucred)) && !creds) {
            std::memcpy(&result.peer, CMSG_DATA(c), sizeof(ucred)); creds = true;
        } else {
            bad = true;
            if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS) {
                const auto count = (c->cmsg_len - CMSG_LEN(0)) / sizeof(int);
                const int* descriptors = reinterpret_cast<const int*>(CMSG_DATA(c));
                for (size_t i = 0; i < count; ++i) close(descriptors[i]);
            }
        }
    }
    result.valid = !bad && creds && result.peer.uid == geteuid();
    if (result.valid) result.text.assign(data.data(), static_cast<size_t>(n));
    return result;
}
struct Process {
    pid_t pid = -1, parent = -1;
    unsigned long long birth = 0;
    bool operator==(const Process&) const = default;
};
Process process(pid_t pid) {
    Process p;
    const auto base = "/proc/" + std::to_string(pid);
    Fd stat(open((base + "/stat").c_str(), O_RDONLY | O_CLOEXEC));
    std::array<char, 4096> text{};
    auto n = stat ? read(stat.n, text.data(), text.size() - 1) : -1;
    if (n <= 0) return p;
    const std::string_view data(text.data(), static_cast<size_t>(n));
    const auto end = data.rfind(')');
    if (end == std::string_view::npos) return p;
    std::istringstream fields(std::string(data.substr(end + 1)));
    std::string skip;
    char state;
    fields >> state >> p.parent;
    for (int field = 5; field <= 21; ++field) fields >> skip;
    fields >> p.birth;
    if (!fields || p.birth == 0) return {};
    p.pid = pid;
    return p;
}
bool sameExecutable(const Process& p, const char* path) {
    if (p.pid <= 0) return false;
    struct stat actual{}, expected{};
    const auto exe = "/proc/" + std::to_string(p.pid) + "/exe";
    return stat(exe.c_str(), &actual) == 0 && stat(path, &expected) == 0 &&
        actual.st_dev == expected.st_dev && actual.st_ino == expected.st_ino && process(p.pid) == p;
}
bool compositor(const Process& p, pid_t watchdog) {
    return p.parent == watchdog && sameExecutable(p, HSD_SESSION_COMPOSITOR);
}

Process legacyInstance(std::string_view instance) {
    if (!signature(instance) || env("HYPRLAND_INSTANCE_SIGNATURE") != instance) return {};
    Runtime runtime;
    if (!runtime.root) return {};
    const auto instances = directory(runtime.root.n, "hypr", false, false);
    if (!instances) return {};
    const auto name = std::string(instance);
    const auto candidate = directory(instances.n, name.c_str(), false, false);
    if (!candidate) return {};
    Fd lock(openat(candidate.n, "hyprland.lock", O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC));
    if (!lock || !owned(lock.n, S_IFREG, 0600, false)) return {};

    std::array<char, 256> bytes{};
    const auto length = read(lock.n, bytes.data(), bytes.size());
    if (length <= 0 || length >= ssize_t(bytes.size())) return {};
    const std::string_view text(bytes.data(), size_t(length));
    const auto firstLine = text.find('\n');
    const auto display = env("WAYLAND_DISPLAY");
    if (firstLine == std::string_view::npos || !display.starts_with("wayland-") ||
        !signature(display) || text.substr(firstLine + 1) != display + "\n") return {};
    pid_t pid = -1;
    const auto [end, error] = std::from_chars(text.data(), text.data() + firstLine, pid);
    if (error != std::errc{} || end != text.data() + firstLine || pid <= 0) return {};

    const auto found = process(pid);
    const auto watchdog = process(found.parent);
    if (!compositor(found, watchdog.pid) || !sameExecutable(watchdog, HSD_SESSION_WATCHDOG) ||
        !sameExecutable(process(watchdog.parent), "/proc/self/exe")) return {};
    return found;
}

int holdLegacyInstance(std::string_view instance) {
    const auto expected = legacyInstance(instance);
    if (expected.pid <= 0) return 1;
    Fd lifetime(static_cast<int>(syscall(SYS_pidfd_open, expected.pid, 0)));
    if (!lifetime || process(expected.pid) != expected) return 1;
    pollfd end{lifetime.n, POLLIN, 0};
    int result;
    do {
        result = poll(&end, 1, -1);
    } while (result < 0 && errno == EINTR);
    return result > 0 && (end.revents & POLLIN) ? 0 : 1;
}

struct Observations {
    Process current;
    std::string shellInstance;
    bool ready = false, stopping = false, started = false;
    void notify(const Datagram& d, pid_t watchdog) {
        if (!d.valid || (d.text != "READY=1" && d.text != "STOPPING=1")) return;
        const auto p = process(d.peer.pid);
        if (!compositor(p, watchdog)) return; // Missing/exited/ambiguous identity stays unknown.
        if (d.text == "READY=1") {
            if (p != current) { current = p; ready = true; stopping = false; }
        } else if (ready && p == current) stopping = true;
    }
    void frame(const Datagram& d, Channel& ch) {
        if (!d.valid) return;
        const auto prefix = "HSD_CONTEXT_V1\n" + tokenHex(ch.attempt.token) + "\n";
        if (d.text.starts_with(prefix) && d.text.ends_with('\n')) {
            const auto sig = d.text.substr(prefix.size(), d.text.size() - prefix.size() - 1);
            if (signature(sig)) {
                auto contexts = ch.runtime.contexts(false);
                if (contexts && readContext(contexts.n, sig + ".ctx", contextText(ch.attempt, ch.id))) {
                    if (ch.context != sig) { ch.retireContext(); ch.context = sig; }
                }
            }
        } else if (!started && d.text == "HSD_FRAME_V1\n" + tokenHex(ch.attempt.token) + "\nFRAME_QUEUED\n") {
            // Advisory same-UID capability; not executable or physical-display attestation.
            started = ch.attempt.report(Op::Started);
        }
    }
};
enum class ShellStart { Waiting, Sent, Failed, Unconfirmed };
ShellStart boundedShellStart(ShellStart result, Deadline deadline) {
    return result == ShellStart::Waiting && Clock::now() >= deadline ? ShellStart::Failed : result;
}
// A fixed launcher command, sent only to the already observed direct-child
// compositor. No public command, path, or arbitrary IPC argument is accepted.
ShellStart startShell(const Runtime& runtime, const Process& expected, pid_t watchdog, std::string& shellInstance) {
    if (!runtime.root || !compositor(expected, watchdog)) return ShellStart::Waiting;
    Fd instances(openat(runtime.root.n, "hypr", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    if (!instances || !owned(instances.n, S_IFDIR, 0700, false)) return ShellStart::Waiting;
    DIR* listing = fdopendir(dup(instances.n));
    if (!listing) return ShellStart::Waiting;
    std::string selected;
    unsigned count = 0;
    while (auto* entry = readdir(listing)) {
        if (++count > 256) break;
        const std::string name(entry->d_name);
        if (!signature(name)) continue;
        Fd candidate(openat(instances.n, name.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
        if (!candidate || !owned(candidate.n, S_IFDIR, 0700, false)) continue;
        Fd lock(openat(candidate.n, "hyprland.lock", O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC));
        if (!lock || !owned(lock.n, S_IFREG, 0600, false)) continue;
        std::array<char, 256> bytes{};
        const auto length = read(lock.n, bytes.data(), bytes.size());
        if (length <= 0 || length >= ssize_t(bytes.size())) continue;
        const std::string_view content(bytes.data(), size_t(length));
        const auto prefix = std::to_string(expected.pid) + "\n";
        if (!content.starts_with(prefix) || !content.ends_with('\n')) continue;
        const auto display = content.substr(prefix.size(), content.size() - prefix.size() - 1);
        if (!display.starts_with("wayland-") || !signature(display)) continue;
        if (!selected.empty()) { selected.clear(); break; }
        selected = name;
    }
    closedir(listing);
    if (selected.empty() || count > 256) return ShellStart::Waiting;
    const auto path = runtime.path + "/hypr/" + selected + "/.socket.sock";
    sockaddr_un addr{};
    if (!address(path, addr)) return ShellStart::Failed;
    Fd socketFd(socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0));
    if (!socketFd) return ShellStart::Waiting;
    if (connect(socketFd.n, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        if (errno != EINPROGRESS) return ShellStart::Waiting;
        pollfd ready{socketFd.n, POLLOUT, 0};
        if (poll(&ready, 1, 50) <= 0) return ShellStart::Waiting;
        int error = 0; socklen_t size = sizeof(error);
        if (getsockopt(socketFd.n, SOL_SOCKET, SO_ERROR, &error, &size) != 0 || error) return ShellStart::Waiting;
    }
    ucred peer{}; socklen_t peerSize = sizeof(peer);
    if (getsockopt(socketFd.n, SOL_SOCKET, SO_PEERCRED, &peer, &peerSize) != 0 || peerSize != sizeof(peer)
        || peer.uid != geteuid() || peer.pid != expected.pid || !compositor(expected, watchdog)) return ShellStart::Waiting;
    constexpr std::string_view command = "/eval hl.exec_cmd(\"/usr/lib/hyprshelld/login-start-shell\")";
    const auto sent = send(socketFd.n, command.data(), command.size(), MSG_NOSIGNAL);
    // A partial/unknown send must not be repeated and start a second helper.
    if (sent != ssize_t(command.size())) return ShellStart::Unconfirmed;
    pollfd reply{socketFd.n, POLLIN, 0};
    std::array<char, 32> bytes{};
    const auto length = poll(&reply, 1, 250) > 0 ? recv(socketFd.n, bytes.data(), bytes.size(), 0) : 0;
    if (length > 0 && std::string_view(bytes.data(), size_t(length)) != "ok") return ShellStart::Failed;
    shellInstance = selected;
    return length > 0 ? ShellStart::Sent : ShellStart::Unconfirmed;
}

std::string starterContents(const char* path) {
    Fd source(open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOFOLLOW));
    std::array<char, 16384> bytes{};
    struct stat st{};
    if (!source || fstat(source.n, &st) != 0 || !S_ISREG(st.st_mode)
        || st.st_size <= 0 || st.st_size > ssize_t(bytes.size())
        || read(source.n, bytes.data(), bytes.size()) != st.st_size) return {};
    return {bytes.data(), size_t(st.st_size)};
}

bool matchesStarter(int dir, const char* name, std::string_view expected) {
    Fd file(openat(dir, name, O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC));
    std::array<char, 16384> bytes{};
    return file && owned(file.n, S_IFREG, 0600) && expected.size() < bytes.size()
        && read(file.n, bytes.data(), bytes.size()) == ssize_t(expected.size())
        && std::string_view(bytes.data(), expected.size()) == expected;
}

bool publishStarter(int dir, const char* name, std::string_view contents) {
    Token id{};
    if (!randomToken(id)) return false;
    const auto temporary = ".hyprland.lua.start-" + tokenHex(id);
    Fd file(openat(dir, temporary.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600));
    if (!file) return false;
    if ((!contents.empty() && write(file.n, contents.data(), contents.size()) != ssize_t(contents.size()))
        || fsync(file.n) != 0 || renameat2(dir, temporary.c_str(), dir, name, RENAME_NOREPLACE) != 0) {
        unlinkat(dir, temporary.c_str(), 0);
        return false;
    }
    return fsync(dir) == 0;
}

constexpr std::string_view closeDispatcher = "hl.dsp.window.close()";

// A new session needs an editable entrypoint. An upgrade only owns an exact,
// private, unmodified copy of the previous starter, never a custom Lua file.
void installStarter(const std::string& configRoot, std::string_view contents, std::string_view previous = {}) {
    const bool upgrade = !previous.empty();
    auto root = openDirectoryPath(configRoot, !upgrade);
    if (!root || !owned(root.n, S_IFDIR, 0700, false)) return;
    auto dir = directory(root.n, "hypr", !upgrade, false);
    if (!dir) return;
    constexpr auto main = "hyprland.lua";
    constexpr auto done = ".hyprland.lua.graceful-close-done";
    if (!upgrade) {
        // Only our own successful publication can claim a fresh starter.
        // A later, deliberate edit can exactly reproduce the old binding.
        if (publishStarter(dir.n, main, contents) && contents.contains(closeDispatcher))
            publishStarter(dir.n, done, {});
        return;
    }

    constexpr auto backup = ".hyprland.lua.before-graceful-close";
    constexpr auto pending = ".hyprland.lua.graceful-close-pending";
    if (flock(dir.n, LOCK_EX | LOCK_NB) != 0) return;
    struct stat st{};
    if (matchesStarter(dir.n, main, previous)) {
        if (fstatat(dir.n, done, &st, AT_SYMLINK_NOFOLLOW) == 0 || errno != ENOENT) return;
        if (fstatat(dir.n, backup, &st, AT_SYMLINK_NOFOLLOW) == 0) {
            // Older builds staged the replacement under the backup name.
            // Rescue only those known incomplete states, never an unrelated file.
            constexpr auto leftover = ".hyprland.lua.graceful-close-interrupted";
            if ((!matchesStarter(dir.n, backup, {}) && !matchesStarter(dir.n, backup, contents))
                || renameat2(dir.n, backup, dir.n, leftover, RENAME_NOREPLACE) != 0) return;
        } else if (errno != ENOENT) return;

        // The pending file contains the replacement before the atomic exchange
        // and the original afterwards. Both states can resume on the next login.
        if (!matchesStarter(dir.n, pending, contents) && !publishStarter(dir.n, pending, contents)) return;
        if (renameat2(dir.n, pending, dir.n, main, RENAME_EXCHANGE) != 0) return;
        if (!matchesStarter(dir.n, pending, previous)) {
            if (matchesStarter(dir.n, main, contents))
                renameat2(dir.n, pending, dir.n, main, RENAME_EXCHANGE);
            fsync(dir.n);
            return;
        }
    } else if (!matchesStarter(dir.n, main, contents)) {
        return;
    } else if (!matchesStarter(dir.n, pending, previous)) {
        // A prior build could create the current starter without a marker.
        if (fstatat(dir.n, done, &st, AT_SYMLINK_NOFOLLOW) != 0 && errno == ENOENT)
            publishStarter(dir.n, done, {});
        return;
    }

    // Persist completion before exposing the backup. Moving it over the
    // starter is then a lasting choice even after an interrupted upgrade.
    if (fsync(dir.n) != 0 || (!matchesStarter(dir.n, done, {}) && !publishStarter(dir.n, done, {}))) return;
    if (renameat2(dir.n, pending, dir.n, backup, RENAME_NOREPLACE) == 0) fsync(dir.n);
}

std::string selectedConfig(const std::string& configRoot, const char* starter = HSD_SESSION_CONFIG) {
    if (configRoot.empty() || configRoot.front() != '/' || configRoot.size() > 4096
        || configRoot.find('\0') != std::string::npos || configRoot.back() == '/'
        || configRoot.contains("//") || configRoot.contains("/./") || configRoot.ends_with("/.")
        || configRoot.contains("/../") || configRoot.ends_with("/..")) return {};
    const auto path = configRoot + "/hypr/hyprland.lua";
    struct stat st{};
    // A broken existing symlink is still user configuration, not absence.
    if (lstat(path.c_str(), &st) != 0) {
        if (errno != ENOENT) return {};
        const auto contents = starterContents(starter);
        if (contents.empty()) return {};
        installStarter(configRoot, contents);
        // A concurrent creator wins. On a read-only home, keep login usable.
        if (lstat(path.c_str(), &st) != 0) return errno == ENOENT ? starter : std::string{};
    } else if (S_ISREG(st.st_mode) && st.st_uid == geteuid() && st.st_nlink == 1 && (st.st_mode & 07777) == 0600) {
        const auto contents = starterContents(starter);
        const auto offset = contents.find(closeDispatcher);
        if (offset != std::string::npos) {
            auto previous = contents;
            previous.replace(offset, closeDispatcher.size(), "hl.dsp.window.kill()");
            if (st.st_size == ssize_t(previous.size()) || st.st_size == ssize_t(contents.size()))
                installStarter(configRoot, contents, previous);
        }
    }
    Fd file(open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK));
    return file && fstat(file.n, &st) == 0 && S_ISREG(st.st_mode) ? path : std::string{};
}
pid_t spawn(const char* path, char* const args[], const sigset_t& original, const Channel* ch = nullptr) {
    const pid_t parent = getpid();
    pid_t child = fork();
    if (child != 0) return child;
    prctl(PR_SET_PDEATHSIG, SIGTERM);
    if (getppid() != parent) _exit(125);
    sigprocmask(SIG_SETMASK, &original, nullptr);
    if (ch) {
        if (ch->frame) setenv("HSD_LOGIN_FRAME_CHANNEL", ch->id.c_str(), 1);
        else unsetenv("HSD_LOGIN_FRAME_CHANNEL");
        if (ch->notify) setenv("NOTIFY_SOCKET", (ch->runtime.path + "/" + ch->dirname + "/notify.sock").c_str(), 1);
    }
    execv(path, args);
    _exit(127);
}
int waitSession(pid_t child, int signals, Channel* ch, Observations& seen, bool& interrupted, bool bootstrap = false) {
    if (child < 0) return 127 << 8;
    int status = 0;
    Process bootstrapProcess;
    ShellStart shell = ShellStart::Waiting;
    Deadline bootstrapDeadline{};
    for (;;) {
        pollfd fds[]{{signals, POLLIN, 0}, {ch ? ch->frame.n : -1, POLLIN, 0}, {ch ? ch->notify.n : -1, POLLIN, 0}};
        poll(fds, 3, 100);
        if (fds[0].revents & POLLIN) {
            signalfd_siginfo info{};
            while (read(signals, &info, sizeof(info)) == sizeof(info)) {
                if (info.ssi_signo != SIGCHLD) {
                    interrupted = true;
                    kill(child, static_cast<int>(info.ssi_signo));
                }
            }
        }
        // Bounded batches keep a same-UID socket flood from starving child reaping.
        for (int i = 0; ch && i < 16; ++i) {
            auto d = receive(ch->frame.n);
            if (!d.valid) break;
            seen.frame(d, *ch);
        }
        for (int i = 0; ch && i < 16; ++i) {
            auto d = receive(ch->notify.n);
            if (!d.valid) break;
            seen.notify(d, child);
        }
        if (bootstrap && ch && seen.ready && !seen.stopping) {
            if (seen.current != bootstrapProcess) {
                bootstrapProcess = seen.current;
                shell = ShellStart::Waiting;
                bootstrapDeadline = Clock::now() + std::chrono::seconds(10);
            }
            if (shell == ShellStart::Waiting) {
                shell = boundedShellStart(startShell(ch->runtime, seen.current, child, seen.shellInstance), bootstrapDeadline);
                if (shell == ShellStart::Failed) {
                    ch->attempt.report(Op::Failed);
                    kill(child, SIGTERM);
                }
            }
        }
        const auto ended = waitpid(child, &status, WNOHANG);
        if (ended == child) return status;
        if (ended < 0 && errno != EINTR) return 125 << 8;
    }
}
int run() {
    const Attempt a(env("HSD_LOGIN_ATTEMPT"));
    const bool claimed = a.report(Op::Claim);
    // Keep launching even if optional feedback is absent or unavailable.
    const Attempt inactive("");
    Channel channel(claimed ? a : inactive);
    sigset_t watched{}, original{};
    sigemptyset(&watched);
    for (int s : {SIGTERM, SIGINT, SIGHUP, SIGQUIT, SIGCHLD}) sigaddset(&watched, s);
    if (sigprocmask(SIG_BLOCK, &watched, &original) != 0) { a.report(Op::Failed); return 1; }
    Fd signals(signalfd(-1, &watched, SFD_NONBLOCK | SFD_CLOEXEC));
    if (!signals) { sigprocmask(SIG_SETMASK, &original, nullptr); a.report(Op::Failed); return 1; }
    Observations seen;
    bool interrupted = false;
    char* prepare[]{const_cast<char*>(HSD_SESSION_PREPARE), nullptr};
    auto status = waitSession(spawn(prepare[0], prepare, original), signals.n, nullptr, seen, interrupted);
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0 || interrupted) {
        if (!interrupted && WIFEXITED(status)) a.report(Op::Failed);
        return WIFEXITED(status) ? WEXITSTATUS(status) : 1;
    }
    std::string config = HSD_SESSION_CONFIG;
#ifndef HSD_DESKTOP_SESSION_TEST
    auto root = env("XDG_CONFIG_HOME");
    if (root.empty()) root = env("HOME") + "/.config";
    config = selectedConfig(root);
    if (config.empty()) { a.report(Op::Failed); return 1; }
    setenv("PATH", "/usr/local/bin:/usr/bin", 1);
    setenv("XDG_CURRENT_DESKTOP", "Hyprland", 1);
    setenv("XDG_SESSION_DESKTOP", "Hyprland", 1);
    setenv("XDG_SESSION_TYPE", "wayland", 1);
#endif
    char* args[]{const_cast<char*>(HSD_SESSION_WATCHDOG), const_cast<char*>("--path"),
                 const_cast<char*>(HSD_SESSION_COMPOSITOR), const_cast<char*>("--"), const_cast<char*>("--config"),
                 config.data(), nullptr};
    status = waitSession(spawn(args[0], args, original, &channel), signals.n, &channel, seen, interrupted, true);
    if (!seen.started && !interrupted && WIFEXITED(status)) {
        if (WEXITSTATUS(status) != 0) a.report(Op::Failed);
        else if (seen.ready && seen.stopping) a.report(Op::EndedCleanly);
        // Zero with insufficient observation is unconfirmed, never inferred success/failure.
    }
    if (!seen.shellInstance.empty()) {
        char* cleanup[]{const_cast<char*>(HSD_SESSION_CLEANUP), seen.shellInstance.data(), nullptr};
        waitSession(spawn(cleanup[0], cleanup, original), signals.n, nullptr, seen, interrupted);
    }
    return WIFEXITED(status) ? WEXITSTATUS(status) : 1;
}
}
#ifndef HSD_DESKTOP_SESSION_TEST
int main(int argc, char** argv) {
    // Invoked as the PAM-established user. This is never a setuid/root helper.
    if (geteuid() == 0 || geteuid() != getuid() || getegid() != getgid()) return 1;
    if (argc == 2 && std::string_view(argv[1]) == "--publish-context") {
        // Failure is advisory; start-shell must continue to start the actual shell.
        publishContext(Attempt(env("HSD_LOGIN_ATTEMPT")));
        return 0;
    }
    if (argc == 3 && std::string_view(argv[1]) == "--validate-legacy-instance")
        return legacyInstance(argv[2]).pid > 0 ? 0 : 1;
    if (argc == 3 && std::string_view(argv[1]) == "--hold-legacy-instance")
        return holdLegacyInstance(argv[2]);
    if (argc != 1) return 2;
    return run();
}
#endif
