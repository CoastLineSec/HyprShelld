#include "startup_status.hpp"

#include <algorithm>
#include <cerrno>
#include <climits>
#include <cstring>
#include <fcntl.h>
#include <limits>
#include <poll.h>
#include <span>
#include <sys/file.h>
#include <sys/random.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

namespace HsdLogin {
namespace {
class Fd {
  public:
    explicit Fd(int fd = -1) : value(fd) {}
    ~Fd() { if (value >= 0) ::close(value); }
    Fd(const Fd&) = delete;
    Fd& operator=(const Fd&) = delete;
    int value;
};
template<std::size_t N> bool zero(const std::array<std::uint8_t, N>& bytes) {
    return std::all_of(bytes.begin(), bytes.end(), [](auto value) { return value == 0; });
}
bool sameToken(const Token& first, const Token& second) {
    unsigned difference = 0;
    for (std::size_t i = 0; i < first.size(); ++i) difference |= first[i] ^ second[i];
    return difference == 0;
}
void put64(std::uint8_t* p, std::uint64_t value) {
    for (unsigned i = 0; i < 8; ++i) p[i] = static_cast<std::uint8_t>(value >> (8 * i));
}
std::uint64_t get64(const std::uint8_t* p) {
    std::uint64_t value = 0;
    for (unsigned i = 0; i < 8; ++i) value |= std::uint64_t(p[i]) << (8 * i);
    return value;
}
void put32(std::uint8_t* p, std::uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) p[i] = static_cast<std::uint8_t>(value >> (8 * i));
}
std::uint32_t get32(const std::uint8_t* p) {
    std::uint32_t value = 0;
    for (unsigned i = 0; i < 4; ++i) value |= std::uint32_t(p[i]) << (8 * i);
    return value;
}
int remaining(Deadline deadline) {
    const auto ns = deadline - Clock::now();
    if (ns <= Clock::duration::zero()) return 0;
    const auto ms = std::chrono::ceil<std::chrono::milliseconds>(ns).count();
    return static_cast<int>(std::min<std::int64_t>(ms, INT_MAX));
}
bool interrupted(const std::atomic_bool* cancelled) { return cancelled && cancelled->load(); }
bool waitFor(int fd, short events, Deadline deadline, const std::atomic_bool* cancelled = nullptr) {
    while (const int timeout = remaining(deadline)) {
        if (interrupted(cancelled)) return false;
        pollfd p{fd, events, 0};
        const int result = ::poll(&p, 1, cancelled ? std::min(timeout, 25) : timeout);
        if (result > 0) return (p.revents & (events | POLLHUP)) && !(p.revents & (POLLERR | POLLNVAL));
        if (result == 0) continue;
        if (errno != EINTR) return false;
    }
    return false;
}
bool sendWire(int fd, const Wire& bytes, Deadline deadline, const std::atomic_bool* cancelled = nullptr) {
    std::size_t sent = 0;
    while (sent < bytes.size() && remaining(deadline) && !interrupted(cancelled)) {
        const auto n = ::send(fd, bytes.data() + sent, bytes.size() - sent, MSG_NOSIGNAL | MSG_DONTWAIT);
        if (n > 0) sent += static_cast<std::size_t>(n);
        else if (n < 0 && errno == EINTR) continue;
        else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK) && waitFor(fd, POLLOUT, deadline, cancelled)) continue;
        else return false;
    }
    return sent == bytes.size();
}
// EOF is part of the frame. This rejects a second frame or trailing bytes before any mutation.
bool receiveWire(int fd, Wire& bytes, Deadline deadline, const std::atomic_bool* cancelled = nullptr) {
    std::size_t received = 0;
    std::uint8_t extra = 0;
    while (remaining(deadline) && !interrupted(cancelled)) {
        iovec iov{received < bytes.size() ? bytes.data() + received : &extra,
                  received < bytes.size() ? bytes.size() - received : std::size_t(1)};
        alignas(cmsghdr) std::array<char, CMSG_SPACE(sizeof(int) * 16)> control{};
        msghdr msg{};
        msg.msg_iov = &iov;
        msg.msg_iovlen = 1;
        msg.msg_control = control.data();
        msg.msg_controllen = control.size();
        const auto n = ::recvmsg(fd, &msg, MSG_DONTWAIT | MSG_CMSG_CLOEXEC);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            if (waitFor(fd, POLLIN, deadline, cancelled)) continue;
            return false;
        }
        if (n < 0) return false;
        bool ancillary = msg.msg_flags & (MSG_CTRUNC | MSG_TRUNC);
        for (auto* cmsg = CMSG_FIRSTHDR(&msg); cmsg; cmsg = CMSG_NXTHDR(&msg, cmsg)) {
            ancillary = true;
            if (cmsg->cmsg_level == SOL_SOCKET && cmsg->cmsg_type == SCM_RIGHTS && cmsg->cmsg_len >= CMSG_LEN(0)) {
                const auto count = (cmsg->cmsg_len - CMSG_LEN(0)) / sizeof(int);
                const auto* descriptors = reinterpret_cast<const int*>(CMSG_DATA(cmsg));
                for (std::size_t i = 0; i < count; ++i) ::close(descriptors[i]);
            }
        }
        if (ancillary) return false;
        if (n == 0) return received == bytes.size();
        if (received == bytes.size()) return false;
        received += static_cast<std::size_t>(n);
    }
    return false;
}
bool validRequest(const Request& r) {
    if (r.op < Op::Inspect || r.op > Op::Failed) return false;
    if (r.op == Op::Inspect) return r.generation == 0 && zero(r.token);
    if (!r.generation) return false;
    if (r.op == Op::Arm || r.op == Op::Take) return zero(r.token);
    return !zero(r.token);
}
bool controlOp(Op op) { return op >= Op::Inspect && op <= Op::Take; }
bool terminal(Phase p) { return p == Phase::Started || p == Phase::EndedCleanly || p == Phase::Failed; }
bool retire(State& state) {
    if (state.generation == std::numeric_limits<std::uint64_t>::max()) return false;
    ++state.generation;
    state.phase = Phase::Empty;
    state.claimedUid = UINT32_MAX;
    state.token.fill(0);
    return true;
}
bool secureFile(int fd, uid_t owner, off_t expected = -1) {
    struct stat st{};
    return ::fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_uid == owner &&
           (st.st_mode & 07777) == 0600 && st.st_nlink == 1 && (expected < 0 || st.st_size == expected);
}
std::uint32_t crc(std::span<const std::uint8_t> data) {
    std::uint32_t value = UINT32_MAX;
    for (const auto byte : data) {
        value ^= byte;
        for (int bit = 0; bit < 8; ++bit) value = (value >> 1) ^ (0xedb88320U & (0U - (value & 1U)));
    }
    return ~value;
}
using Record = std::array<std::uint8_t, 128>;
Record encodeState(const State& s) {
    Record bytes{};
    std::memcpy(bytes.data(), "HSS1", 4);
    bytes[4] = 1;
    bytes[5] = static_cast<std::uint8_t>(s.phase);
    put64(bytes.data() + 8, s.generation);
    std::copy(s.boot.begin(), s.boot.end(), bytes.begin() + 16);
    std::copy(s.token.begin(), s.token.end(), bytes.begin() + 32);
    put32(bytes.data() + 64, s.claimedUid);
    put32(bytes.data() + 124, crc(std::span(bytes).first(124)));
    return bytes;
}
bool decodeState(const Record& bytes, State& s) {
    if (std::memcmp(bytes.data(), "HSS1", 4) || bytes[4] != 1 || bytes[5] > static_cast<std::uint8_t>(Phase::Failed) ||
        bytes[6] || bytes[7] || std::any_of(bytes.begin() + 68, bytes.begin() + 124, [](auto b) { return b != 0; }) ||
        get32(bytes.data() + 124) != crc(std::span(bytes).first(124))) return false;
    s.phase = static_cast<Phase>(bytes[5]);
    s.generation = get64(bytes.data() + 8);
    std::copy_n(bytes.begin() + 16, 16, s.boot.begin());
    std::copy_n(bytes.begin() + 32, 32, s.token.begin());
    s.claimedUid = get32(bytes.data() + 64);
    return s.generation && !zero(s.boot) &&
           ((s.phase == Phase::Empty && zero(s.token) && s.claimedUid == UINT32_MAX) ||
            (s.phase == Phase::Pending && !zero(s.token) && s.claimedUid == UINT32_MAX) ||
            (s.phase >= Phase::Claimed && !zero(s.token) && s.claimedUid != UINT32_MAX));
}
bool writeRecord(int dir, uid_t owner, const State& state) {
    // A previous interrupted replacement may exist; only our private regular file is replaceable.
    Fd old(::openat(dir, "state.new", O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK));
    if (old.value >= 0) {
        if (!secureFile(old.value, owner) || ::unlinkat(dir, "state.new", 0) != 0) return false;
    } else if (errno != ENOENT) return false;
    Fd file(::openat(dir, "state.new", O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600));
    if (file.value < 0 || !secureFile(file.value, owner)) return false;
    const auto bytes = encodeState(state);
    std::size_t done = 0;
    while (done < bytes.size()) {
        const auto n = ::write(file.value, bytes.data() + done, bytes.size() - done);
        if (n > 0) done += static_cast<std::size_t>(n);
        else if (n < 0 && errno == EINTR) continue;
        else return false;
    }
    return ::fsync(file.value) == 0 && ::renameat(dir, "state.new", dir, "state") == 0 && ::fsync(dir) == 0;
}
}

Reply transition(State& state, const Request& request, uid_t peer, uid_t greeter, const Token& freshToken) noexcept {
    Reply reply;
    if (!validRequest(request)) { reply.code = Code::Invalid; return reply; }
    if (controlOp(request.op) && peer != greeter) { reply.code = Code::Unauthorized; return reply; }
    if (request.op == Op::Inspect) { reply.code = Code::Ok; reply.generation = state.generation; return reply; }
    if (request.generation != state.generation) { reply.code = Code::Stale; return reply; }
    if (request.op == Op::Arm) {
        if (state.phase != Phase::Empty) { reply.code = Code::Conflict; return reply; }
        if (zero(freshToken) || !retire(state)) return reply;
        state.phase = Phase::Pending;
        state.token = freshToken;
        reply.token = state.token;
    } else if (request.op == Op::Take) {
        const auto notice = state.phase == Phase::Failed ? Notice::Failed :
            (state.phase == Phase::Pending || state.phase == Phase::Claimed ? Notice::Unconfirmed : Notice::None);
        if (!retire(state)) return reply;
        reply.notice = notice;
    } else {
        if (state.phase == Phase::Empty || !sameToken(request.token, state.token)) { reply.code = Code::Stale; return reply; }
        if (request.op == Op::Cancel) {
            if (!retire(state)) return reply;
        } else if (request.op == Op::Claim) {
            if (state.phase == Phase::Pending && peer != UINT32_MAX) {
                state.phase = Phase::Claimed;
                state.claimedUid = peer;
            } else if (state.claimedUid != peer) { reply.code = Code::Unauthorized; return reply; }
            else if (state.phase != Phase::Claimed) { reply.code = Code::Conflict; return reply; }
        } else {
            if (state.phase == Phase::Pending || state.claimedUid != peer) { reply.code = Code::Unauthorized; return reply; }
            const auto desired = request.op == Op::Started ? Phase::Started :
                (request.op == Op::EndedCleanly ? Phase::EndedCleanly : Phase::Failed);
            if (terminal(state.phase) && state.phase != desired) { reply.code = Code::Conflict; return reply; }
            state.phase = desired;
        }
    }
    reply.code = Code::Ok;
    reply.generation = state.generation;
    return reply;
}

Wire encodeRequest(const Request& r) noexcept {
    Wire bytes{};
    std::memcpy(bytes.data(), "HSQ1", 4);
    bytes[4] = 1;
    bytes[5] = static_cast<std::uint8_t>(r.op);
    put64(bytes.data() + 8, r.generation);
    std::copy(r.token.begin(), r.token.end(), bytes.begin() + 16);
    return bytes;
}
bool decodeRequest(const Wire& bytes, Request& r) noexcept {
    if (std::memcmp(bytes.data(), "HSQ1", 4) || bytes[4] != 1 || bytes[6] || bytes[7] ||
        std::any_of(bytes.begin() + 48, bytes.end(), [](auto b) { return b != 0; })) return false;
    r.op = static_cast<Op>(bytes[5]);
    r.generation = get64(bytes.data() + 8);
    std::copy_n(bytes.begin() + 16, 32, r.token.begin());
    return validRequest(r);
}
Wire encodeReply(const Reply& r) noexcept {
    Wire bytes{};
    std::memcpy(bytes.data(), "HSA1", 4);
    bytes[4] = 1;
    bytes[5] = static_cast<std::uint8_t>(r.code);
    bytes[6] = static_cast<std::uint8_t>(r.notice);
    put64(bytes.data() + 8, r.generation);
    std::copy(r.token.begin(), r.token.end(), bytes.begin() + 16);
    return bytes;
}
bool decodeReply(const Wire& bytes, Reply& r) noexcept {
    if (std::memcmp(bytes.data(), "HSA1", 4) || bytes[4] != 1 || bytes[5] > static_cast<std::uint8_t>(Code::Conflict) ||
        bytes[6] > static_cast<std::uint8_t>(Notice::Unconfirmed) || bytes[7] ||
        std::any_of(bytes.begin() + 48, bytes.end(), [](auto b) { return b != 0; })) return false;
    r.code = static_cast<Code>(bytes[5]);
    r.notice = static_cast<Notice>(bytes[6]);
    r.generation = get64(bytes.data() + 8);
    std::copy_n(bytes.begin() + 16, 32, r.token.begin());
    return r.code == Code::Ok ? r.generation != 0 : r.generation == 0 && zero(r.token) && r.notice == Notice::None;
}
Reply exchange(const Request& request, std::string_view path, Deadline deadline, const std::atomic_bool* cancelled) noexcept {
    try {
        if (!validRequest(request) || path.empty() || path.front() != '/' || path.find('\0') != std::string_view::npos) return {};
        sockaddr_un address{};
        if (path.size() >= sizeof(address.sun_path)) return {};
        address.sun_family = AF_UNIX;
        std::memcpy(address.sun_path, path.data(), path.size());
        Fd fd(::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0));
        if (fd.value < 0 || !remaining(deadline) || interrupted(cancelled)) return {};
        if (::connect(fd.value, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0) {
            if (errno != EINPROGRESS || !waitFor(fd.value, POLLOUT, deadline, cancelled)) return {};
            int error = 0;
            socklen_t length = sizeof(error);
            if (::getsockopt(fd.value, SOL_SOCKET, SO_ERROR, &error, &length) != 0 || error) return {};
        }
        if (!sendWire(fd.value, encodeRequest(request), deadline, cancelled) || ::shutdown(fd.value, SHUT_WR) != 0) return {};
        Wire response{};
        Reply reply;
        if (!receiveWire(fd.value, response, deadline, cancelled) || !decodeReply(response, reply)) return {};
        if (reply.code == Code::Ok && ((request.op != Op::Arm && !zero(reply.token)) ||
            (request.op == Op::Arm && zero(reply.token)) || (request.op != Op::Take && reply.notice != Notice::None))) return {};
        return reply;
    } catch (...) { return {}; }
}
bool randomToken(Token& token) noexcept {
    std::size_t done = 0;
    while (done < token.size()) {
        const auto n = ::getrandom(token.data() + done, token.size() - done, GRND_NONBLOCK);
        if (n > 0) done += static_cast<std::size_t>(n);
        else if (n < 0 && errno == EINTR) continue;
        else { token.fill(0); return false; }
    }
    return !zero(token);
}
bool parseToken(std::string_view text, Token& token) noexcept {
    Token parsed{};
    if (text.size() != 64) return false;
    for (std::size_t i = 0; i < parsed.size(); ++i) {
        unsigned value = 0;
        for (unsigned j = 0; j < 2; ++j) {
            const char c = text[2 * i + j];
            if (c >= '0' && c <= '9') value = value * 16 + static_cast<unsigned>(c - '0');
            else if (c >= 'a' && c <= 'f') value = value * 16 + static_cast<unsigned>(c - 'a' + 10);
            else return false;
        }
        parsed[i] = static_cast<std::uint8_t>(value);
    }
    if (zero(parsed)) return false;
    token = parsed;
    return true;
}
std::string tokenHex(const Token& token) {
    constexpr char digits[] = "0123456789abcdef";
    std::string text(64, '0');
    for (std::size_t i = 0; i < token.size(); ++i) {
        text[2 * i] = digits[token[i] >> 4];
        text[2 * i + 1] = digits[token[i] & 15];
    }
    return text;
}
bool currentBootId(BootId& boot) noexcept {
    Fd fd(::open("/proc/sys/kernel/random/boot_id", O_RDONLY | O_CLOEXEC | O_NOFOLLOW));
    std::array<char, 38> text{};
    if (fd.value < 0 || ::read(fd.value, text.data(), text.size()) != 37 || text[36] != '\n') return false;
    BootId result{};
    std::size_t index = 0;
    for (std::size_t i = 0; i < 36; ++i) {
        if (i == 8 || i == 13 || i == 18 || i == 23) { if (text[i] != '-') return false; continue; }
        unsigned value = 0;
        if (text[i] >= '0' && text[i] <= '9') value = static_cast<unsigned>(text[i] - '0');
        else if (text[i] >= 'a' && text[i] <= 'f') value = static_cast<unsigned>(text[i] - 'a' + 10);
        else return false;
        result[index / 2] = static_cast<std::uint8_t>(result[index / 2] * 16 + value);
        ++index;
    }
    if (zero(result)) return false;
    boot = result;
    return true;
}
Store::Store(std::string directory, BootId boot, uid_t owner) : directory_(std::move(directory)), boot_(boot), owner_(owner) {}
Reply Store::apply(const Request& request, uid_t peer, Deadline deadline) noexcept {
    try {
        if (!validRequest(request)) return {Code::Invalid};
        if (controlOp(request.op) && peer != owner_) return {Code::Unauthorized};
        if (zero(boot_) || !remaining(deadline)) return {};
        Fd dir(::open(directory_.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW));
        struct stat st{};
        if (dir.value < 0 || ::fstat(dir.value, &st) != 0 || st.st_uid != owner_ || (st.st_mode & 07777) != 0700) return {};
        Fd lock(::openat(dir.value, "lock", O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK, 0600));
        if (lock.value < 0 || !secureFile(lock.value, owner_, 0)) return {};
        while (::flock(lock.value, LOCK_EX | LOCK_NB) != 0) {
            if (errno != EWOULDBLOCK && errno != EINTR) return {};
            const auto timeout = remaining(deadline);
            if (!timeout) return {};
            ::poll(nullptr, 0, std::min(timeout, 2));
        }
        if (!remaining(deadline)) return {};
        State state;
        bool needsWrite = false;
        Fd old(::openat(dir.value, "state", O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK));
        if (old.value < 0 && errno != ENOENT) return {};
        if (old.value >= 0) {
            Record record{};
            if (!secureFile(old.value, owner_, record.size()) || ::pread(old.value, record.data(), record.size(), 0) != static_cast<ssize_t>(record.size()) ||
                !decodeState(record, state)) return {};
        }
        if (old.value < 0 || state.boot != boot_) {
            Token initial{};
            if (!randomToken(initial)) return {};
            state = {};
            state.boot = boot_;
            state.generation = (get64(initial.data()) & 0x3fffffffffffffffULL) + 1;
            needsWrite = true;
        }
        Token fresh{};
        if (request.op == Op::Arm && !randomToken(fresh)) return {};
        Reply reply = transition(state, request, peer, owner_, fresh);
        if (reply.code != Code::Ok) return reply;
        needsWrite |= request.op != Op::Inspect;
        if (needsWrite && (!remaining(deadline) || !writeRecord(dir.value, owner_, state))) return {};
        return reply;
    } catch (...) { return {}; }
}
bool serveConnection(int fd, Store& store, Deadline deadline) noexcept {
    try {
        sockaddr_un address{};
        socklen_t length = sizeof(address);
        int type = 0;
        socklen_t typeLength = sizeof(type);
        ucred peer{};
        socklen_t peerLength = sizeof(peer);
        if (::getsockname(fd, reinterpret_cast<sockaddr*>(&address), &length) != 0 || address.sun_family != AF_UNIX ||
            ::getsockopt(fd, SOL_SOCKET, SO_TYPE, &type, &typeLength) != 0 || type != SOCK_STREAM ||
            ::getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &peer, &peerLength) != 0 || peerLength != sizeof(peer) || peer.pid <= 0) return false;
        Wire bytes{};
        Request request;
        if (!receiveWire(fd, bytes, deadline) || !decodeRequest(bytes, request)) return false;
        const Reply reply = store.apply(request, peer.uid, deadline);
        const bool sent = sendWire(fd, encodeReply(reply), deadline);
        ::shutdown(fd, SHUT_WR);
        return sent;
    } catch (...) { return false; }
}
}
