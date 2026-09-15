#include "system_service.h"
#include "profile.h"
#include <QElapsedTimer>
#include <QFile>
#include <QProcess>
#include <QProcessEnvironment>
#include <grp.h>
#include <pwd.h>
#include <csignal>
#include <sys/resource.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef HYPRSHELLD_LOGIN_IMAGE_EXECUTABLE
#define HYPRSHELLD_LOGIN_IMAGE_EXECUTABLE "/usr/lib/hyprshelld/hyprshelld-login-image"
#endif

namespace HyprShelld::Login {
bool sanitizeSystemImage(const QByteArray &source, QByteArray &result) {
    if (::geteuid() != 0 || source.isEmpty() || source.size() > maximumAssetBytes) return false;
    const auto account = ::getpwnam("nobody");
    if (!account || account->pw_uid == 0 || account->pw_gid == 0) return false;
    const uid_t uid = account->pw_uid;
    const gid_t gid = account->pw_gid;
    struct stat st{};
    if (::lstat(HYPRSHELLD_LOGIN_IMAGE_EXECUTABLE, &st) != 0 || !S_ISREG(st.st_mode) || st.st_uid != 0 || (st.st_mode & 0022)) return false;
    QProcess process;
    process.setProgram(QString::fromLatin1(HYPRSHELLD_LOGIN_IMAGE_EXECUTABLE));
    process.setArguments({QStringLiteral("--sanitize-stdin")});
    process.setWorkingDirectory(QStringLiteral("/"));
    QProcessEnvironment environment;
    environment.insert(QStringLiteral("PATH"), QStringLiteral("/usr/bin"));
    environment.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("offscreen"));
    environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C.UTF-8"));
    process.setProcessEnvironment(environment);
    process.setStandardErrorFile(QProcess::nullDevice());
    const auto parentPid = ::getpid();
    process.setChildProcessModifier([uid, gid, parentPid] {
        const rlimit memory{512 * 1024 * 1024, 512 * 1024 * 1024};
        const rlimit cpu{4, 4};
        const rlimit core{0, 0};
        if (::setgroups(0, nullptr) != 0 || ::setresgid(gid, gid, gid) != 0 || ::setresuid(uid, uid, uid) != 0
            || ::prctl(PR_SET_PDEATHSIG, SIGKILL) != 0 || ::getppid() != parentPid
            || ::prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0 || ::setrlimit(RLIMIT_AS, &memory) != 0
            || ::setrlimit(RLIMIT_CPU, &cpu) != 0 || ::setrlimit(RLIMIT_CORE, &core) != 0) ::_exit(126);
    });
    QElapsedTimer deadline;
    deadline.start();
    process.start(QIODevice::ReadWrite);
    if (!process.waitForStarted(250)) return false;
    process.write(source);
    process.closeWriteChannel();
    result.clear();
    while (process.state() != QProcess::NotRunning && deadline.elapsed() < 2500) {
        process.waitForReadyRead(25);
        result += process.readAllStandardOutput();
        if (result.size() > maximumAssetBytes) break;
    }
    if (process.state() != QProcess::NotRunning) { process.kill(); process.waitForFinished(250); result.clear(); return false; }
    result += process.readAllStandardOutput();
    return process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0 && !result.isEmpty() && result.size() <= maximumAssetBytes;
}
} // namespace HyprShelld::Login
