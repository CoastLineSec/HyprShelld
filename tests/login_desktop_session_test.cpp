#define HSD_DESKTOP_SESSION_TEST 1
#define HSD_SESSION_COMPOSITOR "/proc/self/exe"
#define HSD_SESSION_WATCHDOG "/proc/self/exe"
#define HSD_SESSION_PREPARE "/usr/bin/true"
#define HSD_SESSION_CLEANUP "/usr/bin/true"
#include "../src/login/desktop_session.cpp"
#include <filesystem>
#include <fstream>
#include <stdexcept>

namespace {
int checks = 0;
void check(bool value, const char* name) {
    if (!value) throw std::runtime_error(name);
    ++checks;
}
struct Temporary {
    std::string path;
    Temporary() {
        char pattern[] = "/tmp/hsd-launch.XXXXXX";
        char* made = mkdtemp(pattern);
        if (!made) throw std::runtime_error("temporary directory");
        path = made;
    }
    ~Temporary() { std::filesystem::remove_all(path); }
};
void writeFixture(const std::string& path, const std::string& text) {
    Fd file(open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600));
    check(file && write(file.n, text.data(), text.size()) == ssize_t(text.size()), "fixture write");
}
void starterUpgradeFixture() {
    namespace fs = std::filesystem;
    Temporary temp;
    const auto root = temp.path + "/.config";
    const auto main = root + "/hypr/hyprland.lua";
    const auto starter = fs::path(__FILE__).parent_path().parent_path() / "data/login/desktop.lua";
    const auto contents = [](const fs::path& path) {
        std::ifstream file(path);
        return std::string(std::istreambuf_iterator<char>(file), {});
    };
    const auto shipped = contents(starter);
    check(shipped.contains("hl.bind(\"SUPER + q\", hl.dsp.window.close(), {description = \"Close the focused window\"})")
          && !shipped.contains("window.kill()"), "starter requests a graceful close");
    auto original = shipped;
    original.replace(original.find("window.close()"), sizeof("window.close()") - 1, "window.kill()");
    for (bool existing : {false, true}) {
        Temporary current;
        const auto config = current.path + "/.config";
        const auto entry = config + "/hypr/hyprland.lua";
        if (existing) {
            fs::create_directories(config + "/hypr");
            writeFixture(entry, shipped);
        }
        check(selectedConfig(config, starter.c_str()) == entry && contents(entry) == shipped,
              "select the current starter with or without a previous installation");
        writeFixture(entry, original);
        check(selectedConfig(config, starter.c_str()) == entry && contents(entry) == original
              && !fs::exists(config + "/hypr/.hyprland.lua.before-graceful-close"),
              "preserve an exact hand edit back to kill on a current starter");
    }

    fs::create_directories(root + "/hypr");
    writeFixture(main, original);
    check(selectedConfig(root, starter.c_str()) == main && contents(main) == shipped,
          "unchanged starter receives the graceful-close default");
    const auto backup = root + "/hypr/.hyprland.lua.before-graceful-close";
    check(contents(backup) == original && selectedConfig(root, starter.c_str()) == main && contents(main) == shipped,
          "keep the previous starter and avoid repeat publication");
    fs::rename(backup, main);
    check(selectedConfig(root, starter.c_str()) == main && contents(main) == original && !fs::exists(backup),
          "moving the backup over the starter is a persistent user choice");

    for (const std::string& bytes : {std::string{}, shipped}) {
        Temporary interrupted;
        const auto config = interrupted.path + "/.config";
        const auto entry = config + "/hypr/hyprland.lua";
        const auto copy = config + "/hypr/.hyprland.lua.before-graceful-close";
        fs::create_directories(config + "/hypr");
        writeFixture(entry, original);
        writeFixture(copy, bytes);
        check(selectedConfig(config, starter.c_str()) == entry && contents(entry) == shipped
              && contents(copy) == original, "recover incomplete legacy backup publication");
    }

    for (bool exchanged : {false, true}) {
        Temporary interrupted;
        const auto config = interrupted.path + "/.config";
        const auto entry = config + "/hypr/hyprland.lua";
        const auto pending = config + "/hypr/.hyprland.lua.graceful-close-pending";
        const auto copy = config + "/hypr/.hyprland.lua.before-graceful-close";
        fs::create_directories(config + "/hypr");
        writeFixture(entry, exchanged ? shipped : original);
        writeFixture(pending, exchanged ? original : shipped);
        check(selectedConfig(config, starter.c_str()) == entry && contents(entry) == shipped
              && contents(copy) == original && !fs::exists(pending), "resume either side of the starter exchange");
        fs::rename(copy, entry);
        check(selectedConfig(config, starter.c_str()) == entry && contents(entry) == original,
              "restored backup after interruption stays restored");
    }

    const auto marker = root + "/hypr/.hyprland.lua.graceful-close-done";
    fs::remove(marker);
    writeFixture(main, shipped);
    writeFixture(backup, original);
    check(selectedConfig(root, starter.c_str()) == main && contents(main) == shipped && contents(backup) == original,
          "recognize a previous build's completed migration");
    fs::rename(backup, main);
    check(selectedConfig(root, starter.c_str()) == main && contents(main) == original && !fs::exists(backup),
          "honor moving a previous build's backup after upgrading");
    fs::remove(marker);
    auto customized = original;
    customized.replace(customized.find("SUPER + q"), sizeof("SUPER + q") - 1, "SUPER + z");
    writeFixture(main, customized);
    check(selectedConfig(root, starter.c_str()) == main && contents(main) == customized && !fs::exists(backup),
          "preserve a user shortcut of the same length");
    writeFixture(main, original);
    writeFixture(backup, "unrelated backup");
    check(selectedConfig(root, starter.c_str()) == main && contents(main) == original
          && contents(backup) == "unrelated backup", "do not overwrite an existing backup");
    fs::remove(backup);
    fs::remove(main);
    const auto linked = temp.path + "/user.lua";
    writeFixture(linked, original);
    fs::create_symlink(linked, main);
    check(selectedConfig(root, starter.c_str()) == main && fs::is_symlink(main) && contents(linked) == original,
          "never rewrite linked configuration");
}
void configSelectionFixture() {
    namespace fs = std::filesystem;
    Temporary temp;
    const auto root = temp.path + "/.config";
    const auto hypr = root + "/hypr";
    const auto main = hypr + "/hyprland.lua";
    const auto starter = temp.path + "/starter.lua";
    const std::string defaults = "-- starter\nhl.monitor({output = \"\"})\n";
    writeFixture(starter, defaults);
    check(selectedConfig("relative", starter.c_str()).empty(), "relative config root rejected");
    check(selectedConfig(root + "/../other", starter.c_str()).empty() && !fs::exists(root),
          "reject traversal before creating directories");
    check(selectedConfig(root, starter.c_str()) == main, "first session selects the ordinary entrypoint");
    Fd file(open(main.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC));
    std::array<char, 128> bytes{};
    check(file && owned(file.n, S_IFREG, 0600) && read(file.n, bytes.data(), bytes.size()) == ssize_t(defaults.size())
          && bytes.data() == defaults, "fresh main is a complete private copy");

    const std::string original = "-- preserve user entrypoint\n";
    writeFixture(main, original);
    // A user can create their main file between the absence check and publication.
    installStarter(root, defaults);
    check(selectedConfig(root, starter.c_str()) == main, "real user main selected without wrapper");
    file = Fd(open(main.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC));
    check(file && read(file.n, bytes.data(), bytes.size()) == ssize_t(original.size())
          && std::string_view(bytes.data(), original.size()) == original, "concurrent and repeat logins never overwrite");

    fs::remove(main);
    fs::create_symlink("missing.lua", main);
    check(selectedConfig(root, starter.c_str()).empty() && fs::is_symlink(main), "dangling link preserved");
    fs::remove(main);
    check(mkfifo(main.c_str(), 0600) == 0 && selectedConfig(root, starter.c_str()).empty()
          && fs::is_fifo(main), "special file is not replaced");
    fs::remove(main);
    check(chmod(hypr.c_str(), 0777) == 0 && selectedConfig(root, starter.c_str()) == starter
          && !fs::exists(main), "unsafe directory falls back without writing");
    fs::remove(hypr);
    fs::create_directory_symlink(temp.path, hypr);
    check(selectedConfig(root, starter.c_str()) == starter && !fs::exists(temp.path + "/hyprland.lua"),
          "never install through a symlink");
}
void bootstrapFixture(const Temporary& temp, const char* reply, bool wrongPid, ShellStart expected) {
    const auto base = temp.path + "/hypr/instance-boot";
    std::filesystem::create_directories(base);
    const auto socketPath = base + "/.socket.sock";
    int pipes[2];
    check(pipe2(pipes, O_CLOEXEC) == 0, "bootstrap ready pipe");
    const auto child = fork();
    check(child >= 0, "bootstrap compositor fixture");
    if (child == 0) {
        close(pipes[0]);
        Fd server(socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0));
        sockaddr_un addr{};
        if (!server || !address(socketPath, addr) || bind(server.n, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 || listen(server.n, 1) != 0) _exit(21);
        const auto lock = base + "/hyprland.lock";
        Fd file(open(lock.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600));
        const auto text = std::to_string(wrongPid ? getppid() : getpid()) + "\nwayland-1\n";
        if (!file || write(file.n, text.data(), text.size()) != ssize_t(text.size()) || write(pipes[1], "x", 1) != 1) _exit(22);
        Fd connection(accept4(server.n, nullptr, nullptr, SOCK_CLOEXEC));
        if (!connection) _exit(23);
        std::array<char, 128> bytes{};
        const auto count = read(connection.n, bytes.data(), bytes.size());
        if (wrongPid) _exit(count == 0 ? 0 : 24);
        if (count <= 0 || std::string_view(bytes.data(), size_t(count)) != "/eval hl.exec_cmd(\"/usr/lib/hyprshelld/login-start-shell\")") _exit(25);
        if (reply) {
            if (send(connection.n, reply, strlen(reply), MSG_NOSIGNAL) != ssize_t(strlen(reply))) _exit(26);
        } else poll(nullptr, 0, 350);
        _exit(0);
    }
    close(pipes[1]);
    char ready{};
    check(read(pipes[0], &ready, 1) == 1, "bootstrap native instance published");
    close(pipes[0]);
    Runtime runtime;
    const auto identity = process(wrongPid ? getpid() : child);
    std::string shellInstance;
    check(startShell(runtime, identity, wrongPid ? getppid() : getpid(), shellInstance) == expected, "bootstrap authenticated result");
    if (expected == ShellStart::Sent || expected == ShellStart::Unconfirmed)
        check(shellInstance == "instance-boot", "only the requested instance may clean up the shell");
    else
        check(shellInstance.empty(), "failed bootstrap does not own shell cleanup");
    int status = 0;
    check(waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 0, "bootstrap fixed request and child cleanup");
    std::filesystem::remove_all(base);
}

void legacyLifetimeFixture(const Temporary& temp) {
    const auto base = temp.path + "/hypr/legacy-instance";
    std::filesystem::create_directories(base);
    int pids[2];
    check(pipe2(pids, O_CLOEXEC) == 0, "watchdog fixture pipe");
    const auto watchdog = fork();
    check(watchdog >= 0, "watchdog fixture forked");
    if (watchdog == 0) {
        close(pids[0]);
        const auto child = fork();
        if (child == 0) {
            close(pids[1]);
            pause();
            _exit(22);
        }
        if (child < 0 || write(pids[1], &child, sizeof(child)) != sizeof(child)) _exit(20);
        _exit(waitpid(child, nullptr, 0) == child ? 0 : 21);
    }

    close(pids[1]);
    pid_t compositorPid = -1;
    check(read(pids[0], &compositorPid, sizeof(compositorPid)) == sizeof(compositorPid), "watchdog published child");
    close(pids[0]);
    writeFixture(base + "/hyprland.lock", std::to_string(compositorPid) + "\nwayland-3\n");
    setenv("HYPRLAND_INSTANCE_SIGNATURE", "legacy-instance", 1);
    setenv("WAYLAND_DISPLAY", "wayland-3", 1);
    check(legacyInstance("other-instance").pid < 0, "reject wrong legacy signature");
    check(legacyInstance("legacy-instance") == process(compositorPid), "authenticate packaged legacy ancestry");

    const auto stop = fork();
    check(stop >= 0, "legacy lifetime end fixture forked");
    if (stop == 0) {
        usleep(250000);
        _exit(kill(compositorPid, SIGTERM) == 0 ? 0 : 23);
    }
    check(holdLegacyInstance("legacy-instance") == 0, "legacy lifetime follows the exact compositor through exit");
    int stopped = 0, reaped = 0;
    check(waitpid(stop, &stopped, 0) == stop && stopped == 0, "legacy compositor fixture stopped");
    check(waitpid(watchdog, &reaped, 0) == watchdog && reaped == 0, "legacy watchdog reaped");
    check(legacyInstance("legacy-instance").pid < 0, "reject exited legacy compositor");
    std::filesystem::remove_all(base);
}
}
int main(int argc, char** argv) {
    if (argc != 1) {
        return argc == 6 && std::string_view(argv[1]) == "--path" &&
            std::string_view(argv[2]) == HSD_SESSION_COMPOSITOR &&
            std::string_view(argv[3]) == "--" && std::string_view(argv[4]) == "--config" &&
            std::string_view(argv[5]) == HSD_SESSION_CONFIG ? 0 : 77;
    }
    try {
        unsetenv("HSD_LOGIN_ATTEMPT"); // Never contact an inherited/host status endpoint.
        const std::string token(64, 'a');
        Attempt a("123:" + token);
        check(a.valid && a.generation == 123, "valid attempt");
        for (const auto& value : {"0:" + token, "18446744073709551616:" + token, "-1:" + token,
                                  "1:" + std::string(64, 'A'), "1:" + token + "x", token, "1:" + std::string(63, 'a')})
            check(!Attempt(value).valid, "reject malformed attempt");
        check(signature("a_b-12") && !signature("../x") && !signature(std::string(129, 'a')), "instance basename");
        Temporary temp;
        setenv("XDG_RUNTIME_DIR", temp.path.c_str(), 1);
        unsetenv("NOTIFY_SOCKET");
        std::string channelDir, contextPath;
        {
            Channel ch(a);
            check(ch.frame && ch.notify && hex(ch.id, 24), "private sockets");
            channelDir = temp.path + "/" + ch.dirname;
            setenv("HSD_LOGIN_FRAME_CHANNEL", ch.id.c_str(), 1);
            setenv("HYPRLAND_INSTANCE_SIGNATURE", "instance-1", 1);
            check(publishContext(a), "publish private context");
            Observations observations;
            observations.frame(receive(ch.frame.n), ch);
            check(ch.context == "instance-1", "only authenticated context announcement");
            contextPath = temp.path + "/hyprshelld/login-startup/instance-1.ctx";
            check(!publishContext(a), "no context overwrite");
            auto contexts = ch.runtime.contexts(false);
            check(contexts && readContext(contexts.n, "instance-1.ctx", contextText(a, ch.id)), "exact context payload");
            auto wrong = contextText(Attempt("124:" + std::string(64, 'b')), ch.id);
            check(!readContext(contexts.n, "instance-1.ctx", wrong), "reject replaced token");
            chmod(contextPath.c_str(), 0644);
            check(!readContext(contexts.n, "instance-1.ctx", contextText(a, ch.id)), "reject readable context");
            chmod(contextPath.c_str(), 0600);
            check(sendDatagram(channelDir + "/frame.sock", std::string(300, 'x')), "oversized datagram fixture");
            check(!receive(ch.frame.n).valid, "reject truncated datagram");
            check(sendDatagram(channelDir + "/frame.sock", "not-a-frame"), "synthetic same-uid advisory");
            observations.frame(receive(ch.frame.n), ch);
            check(!observations.started, "invalid event never proves startup");

            const Process self = process(getpid());
            check(self.pid == getpid() && self.parent == getppid() && self.birth > 0, "bounded process generation");
            check(compositor(self, getppid()) && !compositor(self, getpid()), "direct parent required");
            Datagram d{"READY=1", {getpid(), geteuid(), getegid()}, true};
            observations.notify(d, getpid());
            check(!observations.ready, "inherited child notification rejected");
            observations.notify(d, getppid());
            check(observations.ready && !observations.stopping, "positive initialization only");
            d.text = "STOPPING=1";
            observations.notify(d, getppid());
            check(observations.stopping, "same generation graceful stopping");
            Observations missing;
            missing.notify(d, getppid());
            check(!missing.stopping && !missing.ready, "stopping alone not initialized");
            d.peer.pid = 2147483647;
            observations.notify(d, getppid());
            check(observations.current == self, "missing pid cannot change generation");
        }
        check(!std::filesystem::exists(channelDir) && !std::filesystem::exists(contextPath), "retire own socket/context only");
        {
            setenv("NOTIFY_SOCKET", "/tmp/already-supervised", 1);
            Channel ch(a);
            check(ch.frame && !ch.notify && env("NOTIFY_SOCKET") == "/tmp/already-supervised", "preserve existing supervisor");
            unsetenv("NOTIFY_SOCKET");
        }
        chmod(temp.path.c_str(), 0755);
        check(!Runtime().root, "reject public runtime root");
        chmod(temp.path.c_str(), 0700);
        configSelectionFixture();
        starterUpgradeFixture();
        std::filesystem::create_directory(temp.path + "/hypr");
        std::string shellInstance;
        check(startShell(Runtime(), process(getpid()), getppid(), shellInstance) == ShellStart::Waiting, "missing native instance waits");
        check(shellInstance.empty(), "missing native instance cannot authorize cleanup");
        bootstrapFixture(temp, "ok", false, ShellStart::Sent);
        bootstrapFixture(temp, "error", false, ShellStart::Failed);
        bootstrapFixture(temp, nullptr, false, ShellStart::Unconfirmed);
        bootstrapFixture(temp, "ok", true, ShellStart::Waiting);
        legacyLifetimeFixture(temp);
        check(boundedShellStart(ShellStart::Waiting, Clock::now() - std::chrono::seconds(1)) == ShellStart::Failed, "missing instance deadline fails safely");
        check(boundedShellStart(ShellStart::Waiting, Clock::now() + std::chrono::seconds(10)) == ShellStart::Waiting, "delayed instance may retry before deadline");
        check(boundedShellStart(ShellStart::Unconfirmed, Deadline{}) == ShellStart::Unconfirmed, "ambiguous sent request never retried");
        check(boundedShellStart(ShellStart::Sent, Deadline{}) == ShellStart::Sent, "successful request remains once only");
        auto contexts = Runtime().contexts(false);
        check(symlinkat("/dev/null", contexts.n, "link.ctx") == 0, "symlink fixture");
        check(!readContext(contexts.n, "link.ctx", ""), "never follow context symlink");

        sigset_t watched{}, original{};
        sigemptyset(&watched);
        for (int s : {SIGTERM, SIGINT, SIGHUP, SIGQUIT, SIGCHLD}) sigaddset(&watched, s);
        check(sigprocmask(SIG_BLOCK, &watched, &original) == 0, "signal mask");
        Fd signals(signalfd(-1, &watched, SFD_NONBLOCK | SFD_CLOEXEC));
        Observations seen;
        bool interrupted = false;
        char* missingArgs[]{const_cast<char*>("/no-such-hsd-test-program"), nullptr};
        auto status = waitSession(spawn(missingArgs[0], missingArgs, original), signals.n, nullptr, seen, interrupted);
        check(WIFEXITED(status) && WEXITSTATUS(status) == 127, "explicit exec failure retained");
        char* slow[]{const_cast<char*>("/usr/bin/sleep"), const_cast<char*>("10"), nullptr};
        auto child = spawn(slow[0], slow, original);
        check(child > 0, "synthetic child started");
        kill(getpid(), SIGTERM);
        status = waitSession(child, signals.n, nullptr, seen, interrupted);
        check(interrupted && WIFSIGNALED(status) && WTERMSIG(status) == SIGTERM, "forward signal and reap child");
        check(waitpid(child, nullptr, WNOHANG) == -1 && errno == ECHILD, "no unreaped session child");
        sigprocmask(SIG_SETMASK, &original, nullptr);
        check(run() == 0, "fixed compositor selection and preserved watchdog argument boundary");
        sigprocmask(SIG_SETMASK, &original, nullptr);
        std::printf("PASS: %d fixed-launcher checks\n", checks);
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "FAIL: %s\n", e.what());
        return 1;
    }
}
