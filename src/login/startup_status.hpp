#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>
#include <sys/types.h>

namespace HsdLogin {
using Token = std::array<std::uint8_t, 32>;
using BootId = std::array<std::uint8_t, 16>;
using Clock = std::chrono::steady_clock;
using Deadline = Clock::time_point;
inline constexpr std::string_view kDefaultSocket = "/run/hyprshelld-login-status.sock";
inline constexpr std::string_view kDefaultState = "/run/hyprshelld-login-status";
inline constexpr auto kRequestTimeout = std::chrono::milliseconds(250);
// Clients include cold systemd activation; the running helper retains its
// shorter request/store limit.
inline constexpr auto kClientTimeout = std::chrono::milliseconds(1500);
enum class Op : std::uint8_t { Inspect = 1, Arm, Cancel, Take, Claim, Started, EndedCleanly, Failed };
enum class Code : std::uint8_t { Ok, Unavailable, Invalid, Unauthorized, Stale, Conflict };
enum class Notice : std::uint8_t { None, Failed, Unconfirmed };
struct Request { Op op = Op::Inspect; std::uint64_t generation = 0; Token token{}; };
struct Reply { Code code = Code::Unavailable; std::uint64_t generation = 0; Token token{}; Notice notice = Notice::None; };

Reply exchange(const Request&, std::string_view socketPath = kDefaultSocket,
               Deadline deadline = Clock::now() + kClientTimeout,
               const std::atomic_bool* cancelled = nullptr) noexcept;
bool parseToken(std::string_view, Token&) noexcept;
std::string tokenHex(const Token&);
bool randomToken(Token&) noexcept;
bool currentBootId(BootId&) noexcept;

enum class Phase : std::uint8_t { Empty, Pending, Claimed, Started, EndedCleanly, Failed };
struct State {
    BootId boot{};
    std::uint64_t generation = 0;
    Phase phase = Phase::Empty;
    std::uint32_t claimedUid = UINT32_MAX;
    Token token{};
};
Reply transition(State&, const Request&, uid_t peer, uid_t greeter, const Token& freshToken) noexcept;
using Wire = std::array<std::uint8_t, 64>;
Wire encodeRequest(const Request&) noexcept;
bool decodeRequest(const Wire&, Request&) noexcept;
Wire encodeReply(const Reply&) noexcept;
bool decodeReply(const Wire&, Reply&) noexcept;

class Store {
  public:
    Store(std::string directory, BootId boot, uid_t owner);
    Reply apply(const Request&, uid_t peer, Deadline deadline) noexcept;
  private:
    std::string directory_;
    BootId boot_;
    uid_t owner_;
};
// fd must be an already-connected AF_UNIX stream socket. One request, then exit.
bool serveConnection(int fd, Store&, Deadline deadline = Clock::now() + kRequestTimeout) noexcept;
}
