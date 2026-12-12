#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/magic.h>
#include <linux/seccomp.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/statfs.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

extern char **environ;

static bool read_request(char *request, size_t capacity)
{
    size_t size = 0;
    while (size < capacity) {
        ssize_t count = read(STDIN_FILENO, request + size, capacity - size);
        if (count < 0 && errno == EINTR)
            continue;
        if (count < 0)
            return false;
        if (count == 0)
            break;
        size += (size_t)count;
    }
    if (size == 0 || size == capacity || request[size - 1] != '\n'
        || memchr(request, '\0', size) != NULL)
        return false;
    request[size - 1] = '\0';
    return true;
}

static bool operand(const char **cursor, unsigned *number)
{
    const char *p = *cursor;
    if (*p < '0' || *p > '9')
        return false;
    unsigned value = 0;
    do {
        value = 10 * value + (unsigned)(*p++ - '0');
        if (value > 65535)
            return false;
    } while (*p >= '0' && *p <= '9');
    *number = value;
    *cursor = p;
    return true;
}

static int reply(const char *text)
{
    size_t n = strlen(text);
    return write(STDOUT_FILENO, text, n) == (ssize_t)n ? 0 : 1;
}

static bool isolated(void)
{
    if (prctl(PR_GET_NO_NEW_PRIVS, 0, 0, 0, 0) != 1
        || prctl(PR_GET_SECCOMP, 0, 0, 0, 0) != SECCOMP_MODE_FILTER)
        return false;
    for (char **p = environ; *p; ++p) {
        if (strcmp(*p, "PWD=/tmp") != 0)
            return false;
    }

    // These roots would otherwise expose the desktop's bus, compositor,
    // device nodes, credentials and other processes.
    const char *const missing[] = {"/home", "/run", "/etc", "/proc", "/sys", "/dev"};
    for (size_t i = 0; i < sizeof(missing) / sizeof(missing[0]); ++i) {
        if (open(missing[i], O_RDONLY) >= 0 || errno != ENOENT)
            return false;
    }
    const int families[] = {AF_UNIX, AF_INET, AF_INET6};
    for (size_t i = 0; i < sizeof(families) / sizeof(families[0]); ++i) {
        if (socket(families[i], SOCK_STREAM, 0) >= 0 || errno != EPERM)
            return false;
    }

    struct rlimit files;
    if (getrlimit(RLIMIT_NOFILE, &files) < 0 || files.rlim_cur > 64)
        return false;
    for (int fd = 3; fd < (int)files.rlim_cur; ++fd) {
        if (fcntl(fd, F_GETFD) >= 0 || errno != EBADF)
            return false;
    }
    struct statfs root, program, tmp;
    if (statfs("/", &root) != 0 || !(root.f_flags & ST_RDONLY)
        || statfs("/worker", &program) != 0 || !(program.f_flags & ST_RDONLY)
        || statfs("/tmp", &tmp) != 0 || tmp.f_type != TMPFS_MAGIC || tmp.f_bsize <= 0
        || tmp.f_blocks > 1048576UL / (unsigned long)tmp.f_bsize)
        return false;
    int scratch = open("/tmp/fixture", O_CREAT | O_EXCL | O_WRONLY, 0600);
    if (scratch < 0)
        return false;
    return write(scratch, "ok", 2) == 2 && close(scratch) == 0
        && unlinkat(AT_FDCWD, "/tmp/fixture", 0) == 0;
}

static int hold(void)
{
    // A regular fork in the existing namespaces gives the supervisor a real
    // descendant to collect when the owning widget or shell goes away.
    pid_t child = (pid_t)syscall(SYS_clone, SIGCHLD, NULL, NULL, NULL, 0UL);
    if (child < 0)
        return 1;
    if (child > 0 && reply("READY\n") != 0)
        return 1;
    const struct timespec interval = {.tv_sec = 120};
    for (;;)
        clock_nanosleep(CLOCK_MONOTONIC, 0, &interval, NULL);
}

int main(void)
{
    char request[64];
    if (!read_request(request, sizeof(request)))
        return 2;
    if (strcmp(request, "CHECK") == 0)
        return isolated() ? reply("ISOLATED\n") : 1;
    if (strcmp(request, "HOLD") == 0)
        return hold();
    if (strcmp(request, "CRASH") == 0) {
        raise(SIGABRT);
        return 1;
    }
    if (strncmp(request, "SUM ", 4) != 0)
        return 2;

    const char *cursor = request + 4;
    unsigned a, b;
    if (!operand(&cursor, &a) || *cursor++ != ' ' || !operand(&cursor, &b) || *cursor != '\0')
        return 2;
    char result[24];
    snprintf(result, sizeof(result), "SUM %u\n", a + b);
    return reply(result);
}
