#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/magic.h>
#include <seccomp.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/statfs.h>
#include <unistd.h>

static const char payload[] = "/usr/lib/hyprshelld/qualification/hyprshelld-worker-calculation";

static bool private_pipe(int fd, int direction)
{
    struct stat st;
    struct statfs fs;
    int flags = fcntl(fd, F_GETFL);
    return flags >= 0 && (flags & O_ACCMODE) == direction && fstat(fd, &st) == 0
        && S_ISFIFO(st.st_mode) && fstatfs(fd, &fs) == 0 && fs.f_type == PIPEFS_MAGIC;
}

static bool read_limit(int directory, const char *file, unsigned long *limit, unsigned long *period)
{
    int fd = openat(directory, file, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0)
        return false;
    FILE *stream = fdopen(fd, "r");
    if (!stream) {
        close(fd);
        return false;
    }
    bool ok = period ? fscanf(stream, "%lu %lu", limit, period) == 2
                     : fscanf(stream, "%lu", limit) == 1;
    fclose(stream);
    return ok;
}

// User managers may accept a resource property even when the matching
// controller was not delegated. Require the limits on this service's cgroup.
static bool bounded_cgroup(void)
{
    FILE *membership = fopen("/proc/self/cgroup", "re");
    if (!membership)
        return false;
    char line[PATH_MAX];
    bool found = fgets(line, sizeof(line), membership) && strncmp(line, "0::/", 4) == 0
        && strchr(line, '\n');
    fclose(membership);
    if (!found)
        return false;
    line[strcspn(line, "\n")] = 0;
    char path[PATH_MAX];
    int length = snprintf(path, sizeof(path), "/sys/fs/cgroup%s", line + 3);
    if (length < 0 || (size_t)length >= sizeof(path))
        return false;
    int dir = open(path, O_DIRECTORY | O_CLOEXEC);
    if (dir < 0)
        return false;
    struct statfs fs;
    unsigned long memory, swap, tasks, quota, period;
    bool ok = fstatfs(dir, &fs) == 0 && fs.f_type == CGROUP2_SUPER_MAGIC
        && read_limit(dir, "memory.max", &memory, NULL) && memory > 0 && memory <= 64UL * 1024 * 1024
        && read_limit(dir, "memory.swap.max", &swap, NULL) && swap == 0
        && read_limit(dir, "pids.max", &tasks, NULL) && tasks > 0 && tasks <= 12
        && read_limit(dir, "cpu.max", &quota, &period) && quota > 0 && quota <= period / 4;
    close(dir);
    return ok;
}

// The filter is installed by bwrap immediately before executing the one static
// binary. Ordinary fork is allowed for lifecycle qualification inside the unit.
static bool write_filter(int fd)
{
    scmp_filter_ctx filter = seccomp_init(SCMP_ACT_ERRNO(EPERM));
    if (!filter)
        return false;
    const int calls[] = {
        SCMP_SYS(execve), SCMP_SYS(exit), SCMP_SYS(exit_group), SCMP_SYS(read),
        SCMP_SYS(write), SCMP_SYS(close), SCMP_SYS(brk), SCMP_SYS(mprotect),
        SCMP_SYS(openat), SCMP_SYS(newfstatat), SCMP_SYS(fstat), SCMP_SYS(fcntl), SCMP_SYS(statfs),
        SCMP_SYS(unlinkat), SCMP_SYS(readlinkat), SCMP_SYS(getrandom),
        SCMP_SYS(set_tid_address), SCMP_SYS(set_robust_list), SCMP_SYS(rseq),
        SCMP_SYS(rt_sigaction), SCMP_SYS(rt_sigprocmask), SCMP_SYS(rt_sigreturn),
        SCMP_SYS(getpid), SCMP_SYS(gettid), SCMP_SYS(tgkill), SCMP_SYS(clock_nanosleep),
        SCMP_SYS(wait4), // bwrap's PID-namespace init reaps the fixture with this filter active.
#ifdef __x86_64__
        SCMP_SYS(arch_prctl), SCMP_SYS(readlink),
#endif
    };
    bool ok = true;
    for (size_t i = 0; ok && i < sizeof(calls) / sizeof(calls[0]); ++i)
        ok = seccomp_rule_add(filter, SCMP_ACT_ALLOW, calls[i], 0) == 0;
    ok = ok && seccomp_rule_add(filter, SCMP_ACT_ALLOW, SCMP_SYS(clone), 1,
                                SCMP_A0(SCMP_CMP_EQ, SIGCHLD)) == 0
        && seccomp_rule_add(filter, SCMP_ACT_ALLOW, SCMP_SYS(prctl), 1,
                            SCMP_A0(SCMP_CMP_EQ, PR_GET_NO_NEW_PRIVS)) == 0
        && seccomp_rule_add(filter, SCMP_ACT_ALLOW, SCMP_SYS(prctl), 1,
                            SCMP_A0(SCMP_CMP_EQ, PR_GET_SECCOMP)) == 0
        && seccomp_rule_add(filter, SCMP_ACT_ALLOW, SCMP_SYS(prlimit64), 1,
                            SCMP_A2(SCMP_CMP_EQ, 0)) == 0
        && seccomp_export_bpf(filter, fd) == 0 && lseek(fd, 0, SEEK_SET) == 0;
    seccomp_release(filter);
    return ok;
}

int main(int argc, char **argv)
{
    (void)argv;
    if (argc != 1 || !bounded_cgroup() || !private_pipe(STDIN_FILENO, O_RDONLY)
        || !private_pipe(STDOUT_FILENO, O_WRONLY)
        || close_range(3, UINT_MAX, 0) != 0 || prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0)
        return 125;
    struct stat input, output;
    if (fstat(STDIN_FILENO, &input) != 0 || fstat(STDOUT_FILENO, &output) != 0
        || (input.st_dev == output.st_dev && input.st_ino == output.st_ino))
        return 125;
    struct rlimit files;
    if (getrlimit(RLIMIT_NOFILE, &files) < 0)
        return 125;
    if (files.rlim_cur > 64)
        files.rlim_cur = 64;
    files.rlim_max = files.rlim_cur;
    if (setrlimit(RLIMIT_NOFILE, &files) < 0)
        return 125;
    int sink = open("/dev/null", O_WRONLY | O_CLOEXEC);
    if (sink < 0 || dup2(sink, STDERR_FILENO) < 0)
        return 125;
    if (sink != STDERR_FILENO)
        close(sink);

    // Both descriptors must survive exec of bwrap. It consumes them and
    // closes them before entering the payload.
    int executable = open(payload, O_PATH | O_NOFOLLOW);
    struct stat st;
    if (executable < 0 || fstat(executable, &st) < 0 || !S_ISREG(st.st_mode)
        || st.st_uid != 0 || (st.st_mode & 0022) || !(st.st_mode & 0111))
        return 125;
    int filter = memfd_create("hyprshelld-worker-policy", 0);
    if (filter < 0 || !write_filter(filter))
        return 125;
    char executable_fd[16], filter_fd[16];
    snprintf(executable_fd, sizeof(executable_fd), "%d", executable);
    snprintf(filter_fd, sizeof(filter_fd), "%d", filter);
    char *const arguments[] = {
        "/usr/bin/bwrap", "--unshare-user", "--disable-userns", "--assert-userns-disabled",
        "--unshare-pid", "--unshare-ipc", "--unshare-net", "--unshare-uts", "--unshare-cgroup",
        "--die-with-parent", "--new-session", "--cap-drop", "ALL", "--clearenv",
        "--ro-bind-fd", executable_fd, "/worker",
        "--size", "1048576", "--tmpfs", "/tmp", "--remount-ro", "/", "--chdir", "/tmp",
        "--seccomp", filter_fd, "--", "/worker", NULL
    };
    char *const environment[] = {NULL};
    execve(arguments[0], arguments, environment);
    return 125;
}
