#include "startup_status.hpp"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstring>
#include <filesystem>
#include <fcntl.h>
#include <iostream>
#include <poll.h>
#include <stdexcept>
#include <string>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>

using namespace HsdLogin;
namespace {
unsigned checks = 0;
void require(bool condition, const char* description) {
    ++checks;
    if (!condition) { std::cerr << "Assertion: " << description << '\n'; throw std::runtime_error(description); }
}
struct Fixture {
    std::string directory;
    BootId boot{};
    Fixture() {
        std::array<char, 32> path{};
        std::strcpy(path.data(), "/tmp/hsd-status-XXXXXX");
        auto* made = ::mkdtemp(path.data());
        if (!made) throw std::runtime_error("mkdtemp");
        directory = made;
        boot.fill(1);
    }
    ~Fixture() { std::error_code error; std::filesystem::remove_all(directory, error); }
    Store store() { return Store(directory, boot, ::geteuid()); }
};
Reply apply(Store& store, Request request, uid_t uid = ::geteuid()) {
    return store.apply(request, uid, Clock::now() + kRequestTimeout);
}
Token testToken(unsigned value = 1) { Token token{}; token.fill(static_cast<std::uint8_t>(value)); return token; }
Request report(Op op, const Reply& armed) { return {op, armed.generation, armed.token}; }
Reply arm(Store& store) {
    auto inspected = apply(store, {Op::Inspect});
    require(inspected.code == Code::Ok, "inspect before arm");
    auto armed = apply(store, {Op::Arm, inspected.generation});
    require(armed.code == Code::Ok && armed.generation > inspected.generation && armed.token != Token{}, "arm");
    return armed;
}
void modelTests() {
    constexpr uid_t greeter = 20;
    constexpr uid_t user = 1000;
    auto fresh = testToken();
    State s;
    s.boot.fill(1);
    s.generation = 100;
    require(transition(s, {Op::Inspect}, user, greeter, fresh).code == Code::Unauthorized, "foreign inspect denied");
    require(transition(s, {Op::Arm, 100}, user, greeter, fresh).code == Code::Unauthorized, "foreign arm denied");
    auto armed = transition(s, {Op::Arm, 100}, greeter, greeter, fresh);
    require(armed.code == Code::Ok && armed.generation == 101 && armed.token == fresh, "pending arm");
    require(transition(s, {Op::Arm, 100}, greeter, greeter, fresh).code == Code::Stale, "old arm cannot overwrite");
    require(transition(s, {Op::Arm, 101}, greeter, greeter, fresh).code == Code::Conflict, "active arm cannot overwrite");
    require(transition(s, report(Op::Started, armed), user, greeter, fresh).code == Code::Unauthorized, "report before claim");
    require(transition(s, {Op::Claim, 101, testToken(2)}, user, greeter, fresh).code == Code::Stale, "wrong capability rejected");
    require(transition(s, report(Op::Claim, armed), user, greeter, fresh).code == Code::Ok && s.claimedUid == user, "first claim binds observed UID");
    require(transition(s, report(Op::Claim, armed), user, greeter, fresh).code == Code::Ok, "claim retry idempotent");
    require(transition(s, report(Op::Failed, armed), user + 1, greeter, fresh).code == Code::Unauthorized, "bound foreign report rejected");
    require(transition(s, report(Op::Claim, armed), user + 1, greeter, fresh).code == Code::Unauthorized, "bound foreign claim rejected");
    require(transition(s, report(Op::Started, armed), user, greeter, fresh).code == Code::Ok, "started");
    require(transition(s, report(Op::Started, armed), user, greeter, fresh).code == Code::Ok, "same terminal retry");
    require(transition(s, report(Op::Failed, armed), user, greeter, fresh).code == Code::Conflict && s.phase == Phase::Started, "success sticky");
    require(transition(s, {Op::Take, 101}, user, greeter, fresh).code == Code::Unauthorized, "foreign take denied");
    auto took = transition(s, {Op::Take, 101}, greeter, greeter, fresh);
    require(took.code == Code::Ok && took.notice == Notice::None && took.generation == 102 && s.token == Token{}, "silent consumed success");
    require(transition(s, report(Op::Failed, armed), user, greeter, fresh).code == Code::Stale, "retired report cannot revive");
    armed = transition(s, {Op::Arm, 102}, greeter, greeter, testToken(3));
    require(transition(s, {Op::Take, 101}, greeter, greeter, fresh).code == Code::Stale && s.phase == Phase::Pending, "old take cannot consume new attempt");
    require(transition(s, report(Op::Claim, armed), user + 1, greeter, fresh).code == Code::Ok && s.claimedUid == user + 1, "leaked bearer first claim limitation");
    require(transition(s, report(Op::Failed, armed), user + 1, greeter, fresh).code == Code::Ok, "known failure report");
    require(transition(s, report(Op::EndedCleanly, armed), user + 1, greeter, fresh).code == Code::Conflict, "failed sticky");
    require(transition(s, {Op::Take, armed.generation}, greeter, greeter, fresh).notice == Notice::Failed, "known failure notice");
    for (const auto phase : {Phase::Empty, Phase::Pending, Phase::Claimed, Phase::Started, Phase::EndedCleanly, Phase::Failed}) {
        s.generation = 100;
        s.phase = phase;
        s.token = phase == Phase::Empty ? Token{} : fresh;
        s.claimedUid = phase <= Phase::Pending ? UINT32_MAX : user;
        auto reply = transition(s, {Op::Take, 100}, greeter, greeter, fresh);
        const auto expected = phase == Phase::Failed ? Notice::Failed :
            (phase == Phase::Pending || phase == Phase::Claimed ? Notice::Unconfirmed : Notice::None);
        require(reply.code == Code::Ok && reply.notice == expected && s.phase == Phase::Empty && s.generation == 101, "every phase take disposition");
    }
    s.generation = UINT64_MAX;
    require(transition(s, {Op::Arm, UINT64_MAX}, greeter, greeter, fresh).code == Code::Unavailable, "generation cannot wrap");
    require(transition(s, {Op::Take, UINT64_MAX}, greeter, greeter, fresh).code == Code::Unavailable, "take cannot wrap");
    s.generation = 100;
    s.phase = Phase::Empty;
    require(transition(s, {Op::Arm, 100}, greeter, greeter, {}).code == Code::Unavailable, "zero entropy rejected");
    armed = transition(s, {Op::Arm, 100}, greeter, greeter, fresh);
    require(transition(s, report(Op::Cancel, armed), user, greeter, fresh).code == Code::Unauthorized, "foreign cancel denied");
    require(transition(s, report(Op::Cancel, armed), greeter, greeter, fresh).code == Code::Ok && s.phase == Phase::Empty, "confirmed cancel retires");
}
void wireTests() {
    for (unsigned value = 0; value < 256; ++value) {
        auto wire = encodeRequest({Op::Inspect});
        wire[5] = static_cast<std::uint8_t>(value);
        Request parsed;
        require(decodeRequest(wire, parsed) == (value == 1), "invalid op or missing generation rejected");
    }
    for (const auto op : {Op::Inspect, Op::Arm, Op::Cancel, Op::Take, Op::Claim, Op::Started, Op::EndedCleanly, Op::Failed}) {
        Request request{op, op == Op::Inspect ? 0UL : 42UL, (op == Op::Inspect || op == Op::Arm || op == Op::Take) ? Token{} : testToken()};
        auto bytes = encodeRequest(request);
        Request decoded;
        require(decodeRequest(bytes, decoded) && decoded.op == op && decoded.token == request.token && decoded.generation == request.generation, "wire round trip");
        for (const auto offset : {4, 6, 7, 48, 63}) {
            auto bad = bytes;
            bad[offset] = 99;
            require(!decodeRequest(bad, decoded), "noncanonical version/reserved rejected");
        }
    }
    Token value{};
    require(parseToken(tokenHex(testToken(22)), value) && value == testToken(22), "token hex round trip");
    require(!parseToken(std::string(64, '0'), value), "zero token rejected");
    require(!parseToken(std::string(64, 'A'), value), "noncanonical token hex rejected");
    require(!parseToken(std::string(63, 'a'), value), "short token rejected");
    require(!parseToken(std::string(65, 'a'), value), "long token rejected");
    BootId boot{};
    require(currentBootId(boot), "kernel boot id available");
}
void storeTests() {
    Fixture fixture;
    auto store = fixture.store();
    const auto initial = apply(store, {Op::Inspect});
    require(initial.code == Code::Ok && initial.generation != 0, "create bounded state");
    require(apply(store, {Op::Inspect}).generation == initial.generation, "inspect stable generation");
    require(std::filesystem::file_size(fixture.directory + "/state") == 128, "fixed record bound");
    auto armed = arm(store);
    auto next = fixture.store();
    require(apply(next, {Op::Inspect}).generation == armed.generation, "process restart preserves generation");
    require(apply(next, report(Op::Claim, armed)).code == Code::Ok, "stored claim");
    require(apply(next, report(Op::Failed, armed)).code == Code::Ok, "stored failure");
    auto took = apply(store, {Op::Take, armed.generation});
    require(took.code == Code::Ok && took.notice == Notice::Failed, "stored take");
    require(apply(store, {Op::Take, armed.generation}).code == Code::Stale, "lost take reply cannot replay notice");
    require(apply(store, {Op::Take, took.generation}).notice == Notice::None, "new greeter silent after consumed notice");
    armed = arm(store);
    require(apply(store, {Op::Take, armed.generation}).notice == Notice::Unconfirmed, "pending launcher never ran");
    armed = arm(store);
    require(apply(store, report(Op::Claim, armed)).code == Code::Ok, "claim for reboot");
    require(apply(store, report(Op::Failed, armed)).code == Code::Ok, "failure for reboot");
    fixture.boot.fill(2);
    auto reboot = fixture.store();
    auto fresh = apply(reboot, {Op::Inspect});
    require(fresh.code == Code::Ok && fresh.generation != armed.generation, "reboot rotates generation");
    require(apply(reboot, {Op::Take, fresh.generation}).notice == Notice::None, "reboot cannot display stale notice");
    require(apply(reboot, report(Op::Started, armed)).code == Code::Stale, "reboot stale report rejected");
    require(std::distance(std::filesystem::directory_iterator(fixture.directory), std::filesystem::directory_iterator{}) == 2, "only stable lock and bounded state");
    const int file = ::open((fixture.directory + "/state").c_str(), O_WRONLY);
    require(file >= 0 && ::ftruncate(file, 9) == 0, "truncate synthetic record");
    ::close(file);
    require(apply(reboot, {Op::Inspect}).code == Code::Unavailable, "truncated state fails open unavailable");
    require(std::filesystem::file_size(fixture.directory + "/state") == 9, "corrupt state not silently replaced");
    require(::unlink((fixture.directory + "/state").c_str()) == 0, "remove test record");
    fresh = apply(reboot, {Op::Inspect});
    require(fresh.code == Code::Ok, "explicit fixed state clear resets");
    const int corrupt = ::open((fixture.directory + "/state").c_str(), O_WRONLY);
    const char byte = 7;
    require(corrupt >= 0 && ::pwrite(corrupt, &byte, 1, 17) == 1, "corrupt checksum");
    ::close(corrupt);
    require(apply(reboot, {Op::Inspect}).code == Code::Unavailable, "bit corruption rejected");
}
void filesystemTests() {
    for (int variant = 0; variant < 8; ++variant) {
        Fixture fixture;
        auto store = fixture.store();
        require(apply(store, {Op::Inspect}).code == Code::Ok, "secure fixture");
        auto path = fixture.directory + "/state";
        if (variant == 0) require(::chmod(path.c_str(), 0644) == 0, "test file mode");
        if (variant == 1) require(::chmod(fixture.directory.c_str(), 0755) == 0, "test directory mode");
        if (variant == 2) require(::link(path.c_str(), (fixture.directory + "/extra").c_str()) == 0, "test hardlink");
        if (variant == 3) {
            require(::unlink(path.c_str()) == 0 && ::symlink("absent", path.c_str()) == 0, "test symlink");
        }
        if (variant == 4) {
            require(::unlink(path.c_str()) == 0 && ::mkfifo(path.c_str(), 0600) == 0, "test fifo");
        }
        if (variant == 5) {
            auto lock = fixture.directory + "/lock";
            require(::unlink(lock.c_str()) == 0 && ::symlink("state", lock.c_str()) == 0, "test lock symlink");
        }
        if (variant == 6) {
            require(::symlink(fixture.directory.c_str(), (fixture.directory + "/link").c_str()) == 0, "test directory symlink");
            store = Store(fixture.directory + "/link", fixture.boot, ::geteuid());
        }
        if (variant == 7) store = Store(fixture.directory, fixture.boot, ::geteuid() + 1);
        require(apply(store, {Op::Inspect}, variant == 7 ? ::geteuid() + 1 : ::geteuid()).code == Code::Unavailable, "unsafe filesystem refused");
    }
    Fixture fixture;
    auto store = fixture.store();
    const auto initial = apply(store, {Op::Inspect});
    const int lock = ::open((fixture.directory + "/lock").c_str(), O_RDWR);
    require(lock >= 0 && ::flock(lock, LOCK_EX | LOCK_NB) == 0, "hold lock");
    auto start = Clock::now();
    require(store.apply({Op::Arm, initial.generation}, ::geteuid(), start + std::chrono::milliseconds(40)).code == Code::Unavailable, "bounded lock contention");
    require(Clock::now() - start < std::chrono::milliseconds(150), "lock absolute deadline");
    ::close(lock);
    require(apply(store, {Op::Inspect}).generation == initial.generation, "timeout does not mutate");
}
void concurrencyTests() {
    Fixture fixture;
    auto store = fixture.store();
    auto initial = apply(store, {Op::Inspect});
    std::array<Reply, 12> replies{};
    std::vector<std::jthread> workers;
    for (auto& reply : replies) workers.emplace_back([&fixture, &reply, initial] {
        auto local = fixture.store();
        reply = apply(local, {Op::Arm, initial.generation});
    });
    for (auto& worker : workers) worker.join();
    require(std::count_if(replies.begin(), replies.end(), [](const auto& r) { return r.code == Code::Ok; }) == 1, "concurrent arm exact one winner");
    auto armed = *std::find_if(replies.begin(), replies.end(), [](const auto& r) { return r.code == Code::Ok; });
    require(apply(store, report(Op::Claim, armed)).code == Code::Ok, "claim concurrency winner");
    Reply reported;
    Reply consumed;
    std::jthread reporting([&] { auto local = fixture.store(); reported = apply(local, report(Op::Started, armed)); });
    std::jthread consuming([&] { auto local = fixture.store(); consumed = apply(local, {Op::Take, armed.generation}); });
    reporting.join(); consuming.join();
    require(consumed.code == Code::Ok, "consume race success");
    require((reported.code == Code::Ok && consumed.notice == Notice::None) ||
            (reported.code == Code::Stale && consumed.notice == Notice::Unconfirmed), "race serializes without false failure");
    require(apply(store, report(Op::Failed, armed)).code == Code::Stale, "race retired token stays retired");
    require(apply(store, {Op::Take, consumed.generation}).notice == Notice::None, "race tombstone silent");
}
void interruptedWriteTests() {
    Fixture fixture;
    auto store = fixture.store();
    auto initial = apply(store, {Op::Inspect});
    const auto temporary = fixture.directory + "/state.new";
    const int file = ::open(temporary.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0600);
    require(file >= 0 && ::write(file, "partial", 7) == 7, "interrupted atomic replacement fixture");
    ::close(file);
    const auto armed = apply(store, {Op::Arm, initial.generation});
    require(armed.code == Code::Ok && !std::filesystem::exists(temporary), "interrupted temp retired under stable lock");
    auto took = apply(store, {Op::Take, armed.generation});
    require(took.code == Code::Ok && took.notice == Notice::Unconfirmed, "pending after atomic replacement");
    require(::symlink("state", temporary.c_str()) == 0, "unsafe replacement fixture");
    require(apply(store, {Op::Arm, took.generation}).code == Code::Unavailable, "unsafe replacement refused");
    require(apply(store, {Op::Inspect}).generation == took.generation, "failed replacement leaves old atomic state");
    require(::unlink(temporary.c_str()) == 0, "remove test replacement symlink");
    int fd[2];
    require(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, fd) == 0, "lost reply socketpair");
    auto wire = encodeRequest({Op::Arm, took.generation});
    require(::send(fd[0], wire.data(), wire.size(), MSG_NOSIGNAL) == 64 && ::shutdown(fd[0], SHUT_WR) == 0, "lost reply request complete");
    ::close(fd[0]);
    require(!serveConnection(fd[1], store), "lost reply not acknowledged");
    ::close(fd[1]);
    initial = apply(store, {Op::Inspect});
    require(initial.generation == took.generation + 1, "lost arm acknowledgement retains committed attempt");
    require(apply(store, {Op::Take, initial.generation}).notice == Notice::Unconfirmed, "lost arm reply is unconfirmed not fabricated failure");
}
void rawSocketTests() {
    for (int variant = 0; variant < 7; ++variant) {
        Fixture fixture;
        auto store = fixture.store();
        auto initial = apply(store, {Op::Inspect});
        int fd[2];
        require(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, fd) == 0, "socketpair");
        bool served = true;
        std::jthread server([&] { served = serveConnection(fd[1], store, Clock::now() + std::chrono::milliseconds(60)); ::close(fd[1]); });
        auto bytes = encodeRequest({Op::Arm, initial.generation});
        if (variant == 0) bytes[5] = 255;
        if (variant == 1) {
            require(::send(fd[0], bytes.data(), 8, MSG_NOSIGNAL) == 8, "truncated request");
        } else if (variant == 5) {
            iovec iov{bytes.data(), bytes.size()};
            alignas(cmsghdr) std::array<char, CMSG_SPACE(sizeof(int))> control{};
            msghdr msg{};
            msg.msg_iov = &iov; msg.msg_iovlen = 1; msg.msg_control = control.data(); msg.msg_controllen = control.size();
            auto* cmsg = CMSG_FIRSTHDR(&msg);
            cmsg->cmsg_level = SOL_SOCKET; cmsg->cmsg_type = SCM_RIGHTS; cmsg->cmsg_len = CMSG_LEN(sizeof(int));
            std::memcpy(CMSG_DATA(cmsg), &fd[0], sizeof(int));
            require(::sendmsg(fd[0], &msg, MSG_NOSIGNAL) == static_cast<ssize_t>(bytes.size()), "unsolicited descriptor");
        } else if (variant != 4) {
            require(::send(fd[0], bytes.data(), bytes.size(), MSG_NOSIGNAL) == static_cast<ssize_t>(bytes.size()), "request send");
        }
        if (variant == 2) require(::send(fd[0], "x", 1, MSG_NOSIGNAL) == 1, "trailing byte");
        if (variant != 3 && variant != 4) ::shutdown(fd[0], SHUT_WR);
        std::array<char, 128> response{};
        const auto count = ::recv(fd[0], response.data(), response.size(), 0);
        server.join();
        ::close(fd[0]);
        require(served == (variant == 6), "strict malformed/slow socket rejection");
        require((variant == 6) == (count == 64), "only valid frame replied");
        require(apply(store, {Op::Inspect}).generation == initial.generation + (variant == 6 ? 1 : 0), "no malformed mutation");
    }
}
void clientTests() {
    Fixture fixture;
    auto store = fixture.store();
    const std::string path = fixture.directory + "/socket";
    const int listener = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    require(listener >= 0, "listener");
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::copy(path.begin(), path.end(), addr.sun_path);
    require(::bind(listener, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0 && ::listen(listener, 8) == 0, "private listener");
    std::jthread server([&] {
        for (int i = 0; i < 7; ++i) {
            pollfd ready{listener, POLLIN, 0};
            if (::poll(&ready, 1, 250) <= 0) return;
            int connection = ::accept4(listener, nullptr, nullptr, SOCK_CLOEXEC);
            if (connection < 0) return;
            serveConnection(connection, store);
            ::close(connection);
        }
    });
    const auto initial = exchange({Op::Inspect}, path);
    require(initial.code == Code::Ok, "client inspect");
    const auto armed = exchange({Op::Arm, initial.generation}, path);
    require(armed.code == Code::Ok && armed.token != Token{}, "client arm");
    require(exchange(report(Op::Claim, armed), path).code == Code::Ok, "client claim via kernel peercred");
    require(exchange(report(Op::Failed, armed), path).code == Code::Ok, "client failed");
    const auto took = exchange({Op::Take, armed.generation}, path);
    require(took.code == Code::Ok && took.notice == Notice::Failed, "client fixed notice");
    require(exchange({Op::Take, armed.generation}, path).code == Code::Stale, "client stale");
    require(exchange({Op::Take, took.generation}, path).notice == Notice::None, "client no repeated notice");
    server.join();
    ::close(listener);
    require(exchange({Op::Inspect}, path).code == Code::Unavailable, "stopped helper fail open");
    require(exchange({Op::Inspect}, "relative").code == Code::Unavailable, "relative path rejected");
    require(exchange({Op::Inspect}, std::string(200, '/')).code == Code::Unavailable, "long path rejected");
    require(exchange({Op::Inspect}, path, Clock::now()).code == Code::Unavailable, "expired client deadline");
}
void hostileReplyTests() {
    for (int variant = 0; variant < 5; ++variant) {
        Fixture fixture;
        const auto path = fixture.directory + "/socket";
        const int listener = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        require(listener >= 0, "reply listener");
        sockaddr_un address{};
        address.sun_family = AF_UNIX;
        std::copy(path.begin(), path.end(), address.sun_path);
        require(::bind(listener, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0 && ::listen(listener, 1) == 0, "reply bind");
        std::jthread server([&] {
            pollfd ready{listener, POLLIN, 0};
            if (::poll(&ready, 1, 250) <= 0) return;
            int connection = ::accept4(listener, nullptr, nullptr, SOCK_CLOEXEC);
            if (connection < 0) return;
            std::array<char, 128> request{};
            while (::read(connection, request.data(), request.size()) > 0) {}
            auto response = encodeReply({Code::Ok, 42});
            if (variant == 0) response[63] = 1;
            if (variant == 1) response[6] = static_cast<std::uint8_t>(Notice::Failed);
            if (variant == 2) response[16] = 1;
            if (variant != 4) ::send(connection, response.data(), response.size(), MSG_NOSIGNAL);
            if (variant == 3) ::send(connection, "x", 1, MSG_NOSIGNAL);
            if (variant == 4) ::poll(nullptr, 0, 90);
            ::close(connection);
        });
        const auto started = Clock::now();
        const auto reply = exchange({Op::Inspect}, path, started + std::chrono::milliseconds(40));
        const auto elapsed = Clock::now() - started;
        server.join();
        ::close(listener);
        require(reply.code == Code::Unavailable, "hostile reply/timeout unavailable");
        require(elapsed < std::chrono::milliseconds(150), "absolute client deadline maintained");
    }
}
void helperProcessTests() {
    std::array<char, 4096> exe{};
    const auto count = ::readlink("/proc/self/exe", exe.data(), exe.size() - 1);
    require(count > 0, "test executable path");
    const auto helper = std::filesystem::path(HSD_LOGIN_STATUS_HELPER);
    require(std::filesystem::exists(helper), "helper binary exists");
    for (const bool malformed : {false, true}) {
        Fixture fixture;
        int sockets[2];
        int diagnostics[2];
        require(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sockets) == 0 && ::pipe2(diagnostics, O_CLOEXEC) == 0, "helper fixture channels");
        const auto child = ::fork();
        require(child >= 0, "helper fork");
        if (child == 0) {
            ::dup2(sockets[1], STDIN_FILENO);
            ::dup2(diagnostics[1], STDOUT_FILENO);
            ::dup2(diagnostics[1], STDERR_FILENO);
            ::close(sockets[0]); ::close(sockets[1]); ::close(diagnostics[0]); ::close(diagnostics[1]);
            ::execl(helper.c_str(), helper.c_str(), "--state-dir", fixture.directory.c_str(), nullptr);
            ::_exit(127);
        }
        ::close(sockets[1]); ::close(diagnostics[1]);
        auto request = encodeRequest({Op::Inspect});
        if (malformed) request[0] = 0;
        const auto sent = ::send(sockets[0], request.data(), request.size(), MSG_NOSIGNAL);
        ::shutdown(sockets[0], SHUT_WR);
        Wire response{};
        const auto bytes = ::recv(sockets[0], response.data(), response.size(), MSG_WAITALL);
        ::close(sockets[0]);
        std::array<char, 1024> output{};
        const auto printed = ::read(diagnostics[0], output.data(), output.size());
        ::close(diagnostics[0]);
        int status = 0;
        require(::waitpid(child, &status, 0) == child && WIFEXITED(status), "helper reaped");
        require(printed == 0, "helper never logs request/data/credentials");
        Reply reply;
        if (::geteuid() == 0) {
            require(WEXITSTATUS(status) == 1, "helper refuses root");
        } else if (malformed) {
            require(WEXITSTATUS(status) == 1 && bytes <= 0, "malformed real helper exits bounded without reply");
        } else {
            require(sent == 64 && bytes == 64 && decodeReply(response, reply) && reply.code == Code::Ok && WEXITSTATUS(status) == 0, "actual fd0 helper round trip");
        }
    }
}
void activationBudgetTests() {
    require(kRequestTimeout == std::chrono::milliseconds(250), "server request budget unchanged");
    require(kClientTimeout == std::chrono::milliseconds(1500), "separate bounded client activation budget");
    for (int variant = 0; variant < 3; ++variant) {
        Fixture fixture;
        auto store = fixture.store();
        const auto path = fixture.directory + "/socket";
        const int listener = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        require(listener >= 0, "activation listener");
        sockaddr_un address{};
        address.sun_family = AF_UNIX;
        std::copy(path.begin(), path.end(), address.sun_path);
        require(::bind(listener, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0 && ::listen(listener, 1) == 0, "activation bind");
        std::atomic_bool cancelled = false;
        std::jthread server([&] {
            pollfd ready{listener, POLLIN, 0};
            if (::poll(&ready, 1, 500) <= 0) return;
            const int connection = ::accept4(listener, nullptr, nullptr, SOCK_CLOEXEC);
            if (connection < 0) return;
            // Activation precedes helper execution and therefore its250-ms budget.
            ::poll(nullptr, 0, variant == 1 ? 1750 : 400);
            serveConnection(connection, store);
            ::close(connection);
        });
        std::jthread interrupt([&] {
            if (variant == 2) {
                ::poll(nullptr, 0, 40);
                cancelled = true;
            }
        });
        const auto started = Clock::now();
        const auto reply = exchange({Op::Inspect}, path, started + kClientTimeout, variant == 2 ? &cancelled : nullptr);
        const auto elapsed = Clock::now() - started;
        server.join(); interrupt.join();
        ::close(listener);
        if (variant == 0) {
            require(reply.code == Code::Ok && elapsed >= std::chrono::milliseconds(350), "cold activation beyond250ms succeeds");
            require(elapsed < kClientTimeout, "cold activation remains bounded");
        } else if (variant == 1) {
            require(reply.code == Code::Unavailable, "activation outage remains advisory unavailable");
            require(elapsed >= std::chrono::milliseconds(1300) && elapsed < std::chrono::milliseconds(1700), "outage stops at absolute client deadline");
        } else {
            require(reply.code == Code::Unavailable && elapsed < std::chrono::milliseconds(200), "cancelled client wakes promptly during activation");
        }
    }
}
}
int main() {
    try {
        modelTests(); wireTests(); storeTests(); filesystemTests(); concurrencyTests(); interruptedWriteTests(); rawSocketTests(); clientTests(); hostileReplyTests(); helperProcessTests(); activationBudgetTests();
        std::cout << "PASS " << checks << " state, framing, storage, concurrency and socket assertions\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL: " << e.what() << '\n';
        return 1;
    }
}
