#include "startup_status.hpp"

#include <string>
#include <sys/resource.h>
#include <unistd.h>

int main(int argc, char** argv) {
    // This program must be launched as the dedicated greeter account, never privileged.
    if (::geteuid() == 0 || ::getuid() != ::geteuid() || ::getgid() != ::getegid()) return 1;
    std::string directory(HsdLogin::kDefaultState);
    if (argc == 3 && std::string_view(argv[1]) == "--state-dir") directory = argv[2];
    else if (argc != 1) return 1;
    if (directory.empty() || directory.front() != '/' || directory.find('\0') != std::string::npos) return 1;
    const rlimit core{0, 0};
    if (::setrlimit(RLIMIT_CORE, &core) != 0) return 1;
    HsdLogin::BootId boot{};
    if (!HsdLogin::currentBootId(boot)) return 1;
    HsdLogin::Store store(std::move(directory), boot, ::geteuid());
    return HsdLogin::serveConnection(STDIN_FILENO, store) ? 0 : 1;
}
