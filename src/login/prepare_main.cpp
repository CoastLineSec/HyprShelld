#include "public_snapshot.h"
#include "component/strict_json.h"
#include "hyprland/monitor_profile.h"
#include "lock_login/avatar_image.h"
#include <QBuffer>
#include <QDeadlineTimer>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QIcon>
#include <QProcess>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QThread>
#include <algorithm>
#include <csignal>
#include <cstdio>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace HyprShelld;
namespace {
const QString runtime = QStringLiteral("/run/hyprshelld-login");
void report(const char *stage)
{
    // Fixed stages only: no profile, image bytes, user name or source paths.
    std::fprintf(stderr, "hyprshelld-login-prepare: %s\n", stage);
}
int failed(const char *stage)
{
    report(stage);
    return 1;
}
bool ownedDirectory(const QString &path)
{
    struct stat st{};
    return ::lstat(QFile::encodeName(path).constData(), &st) == 0 && S_ISDIR(st.st_mode)
        && st.st_uid == ::geteuid() && (st.st_mode & 0777) == 0700;
}
bool write(const QString &path, const QByteArray &bytes)
{
    // Only a freshly created private generation is written, never an existing
    // path supplied by the public profile.
    QFile file(path);
    return file.open(QIODevice::WriteOnly | QIODevice::NewOnly)
        && file.write(bytes) == bytes.size() && file.flush();
}
QByteArray run(const QString &program, const QStringList &args, int timeout, qsizetype maximum)
{
    if (timeout <= 0) return {};
    QProcess process;
    process.setProgram(program); process.setArguments(args);
    process.setStandardErrorFile(QProcess::nullDevice());
    process.setUnixProcessParameters(QProcess::UnixProcessFlag::CloseFileDescriptors);
    const auto parent = ::getpid();
    process.setChildProcessModifier([parent, &process] {
        if (::prctl(PR_SET_PDEATHSIG, SIGKILL) != 0 || ::getppid() != parent)
            process.failChildProcessModifier("login image worker lifetime");
    });
    process.start(); process.closeWriteChannel();
    QDeadlineTimer deadline(timeout);
    QByteArray bytes;
    while (process.state() != QProcess::NotRunning && !deadline.hasExpired()) {
        process.waitForReadyRead(int(std::min(qint64(10), deadline.remainingTime())));
        bytes += process.read(maximum + 1 - bytes.size());
        if (bytes.size() > maximum) break;
    }
    if (process.state() != QProcess::NotRunning) {
        process.kill(); process.waitForFinished(100); return {};
    }
    bytes += process.read(maximum + 1 - bytes.size());
    return bytes.size() <= maximum && process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0 ? bytes : QByteArray{};
}
QByteArray prepared(const QString &path, const QSize &size, const QString &fit, double scale, int timeout)
{
    const auto result = Components::parseStrictJsonObject(run(QStringLiteral(HYPRSHELLD_WALLPAPER_IMAGE_EXECUTABLE),
        {"--prepare", path, QString::number(size.width()), QString::number(size.height()), fit, QString::number(scale, 'g', 17)},
        timeout, 24 * 1024 * 1024), {.maximumBytes = 24 * 1024 * 1024, .maximumDepth = 2});
    if (!result) return {};
    const auto &o = *result.value;
    if (o.value("valid") != true || o.value("width") != size.width() || o.value("height") != size.height()
        || !o.value("preview").isString()) return {};
    const auto decoded = QByteArray::fromBase64Encoding(o.value("preview").toString().toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
    const auto &png = decoded.decoded;
    if (!decoded || png.size() < 33 || png.size() > 16 * 1024 * 1024
        || png.mid(0, 16) != QByteArray::fromHex("89504e470d0a1a0a0000000d49484452")
        || png[24] != 8 || png[25] != 2) return {};
    const auto dimension = [&png](int at) {
        return (quint32(quint8(png[at])) << 24) | (quint32(quint8(png[at + 1])) << 16)
            | (quint32(quint8(png[at + 2])) << 8) | quint32(quint8(png[at + 3]));
    };
    return dimension(16) == quint32(size.width()) && dimension(20) == quint32(size.height()) ? png : QByteArray{};
}
void retire()
{
    // The wrapper holds its greeter lifetime lock. No active native instance
    // reads these previous generations when this fixed cleanup is called.
    const QDir base(runtime);
    for (const auto &entry : base.entryInfoList({"presentation-*"}, QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks)) {
        if (!ownedDirectory(entry.absoluteFilePath())) continue;
        const QDir generation(entry.absoluteFilePath());
        for (const auto &file : generation.entryInfoList(QDir::Files | QDir::NoSymLinks)) {
            struct stat st{};
            const auto path = QFile::encodeName(file.absoluteFilePath());
            if (::lstat(path.constData(), &st) == 0 && S_ISREG(st.st_mode) && st.st_uid == ::geteuid() && st.st_nlink == 1)
                ::unlink(path.constData());
        }
        base.rmdir(entry.fileName());
    }
}
}
int main(int argc, char **argv)
{
    if (::geteuid() == 0 || ::geteuid() != ::getuid() || ::getgid() != ::getegid()
        || argc != 1 || !ownedDirectory(runtime)) return failed("invalid invocation or private runtime");
    // Login-only appearance work: cold compositor discovery must leave room
    // for bounded image decoding. Lock acquisition uses its separate budget.
    ::umask(0077); ::alarm(6);
    qputenv("QT_QPA_PLATFORM", "offscreen");
    report("initializing graphics");
    QGuiApplication app(argc, argv);
    report("loading public presentation");
    QDeadlineTimer deadline(4500);
    retire();
    QTemporaryDir directory(runtime + "/presentation-XXXXXX");
    if (!directory.isValid() || !ownedDirectory(directory.path())) return failed("cannot create private presentation");
    auto snapshot = Login::readPublicSnapshot(QStringLiteral("/var/lib/hyprshelld/login"));
    if (!snapshot) snapshot = Login::PublicSnapshot{};
    for (qsizetype i = 0; i < snapshot->assets.size(); ++i)
        if (!write(directory.filePath(snapshot->profile.assetDigests[i] + ".png"), snapshot->assets[i])) return failed("cannot copy public asset");
    snapshot->assets.clear();
    report("querying displays");
    auto topology = Hyprland::parseConnectedDisplayTopology(run(QStringLiteral(HYPRCTL_EXECUTABLE),
        {"-j", "monitors"}, 500, 512 * 1024));
    // The native start event can precede the compositor's IPC socket/monitor
    // publication. Retry only this fixed observation, within the same budget.
    while ((!topology || topology.value->outputs.isEmpty()) && deadline.remainingTime() > 700) {
        QThread::msleep(25);
        topology = Hyprland::parseConnectedDisplayTopology(run(QStringLiteral(HYPRCTL_EXECUTABLE),
            {"-j", "monitors"}, int(std::min(qint64(500), deadline.remainingTime() - 500)), 512 * 1024));
    }
    if (!topology || topology.value->outputs.isEmpty() || topology.value->outputs.size() > 32) return failed("display topology unavailable");
    QVector<LockLogin::OutputPresentation> outputs;
    for (const auto &o : topology.value->outputs) {
        if (!o.enabled || !o.mirrorOf.isEmpty()) continue;
        const QSize physical(o.transform % 2 ? o.height : o.width, o.transform % 2 ? o.width : o.height);
        outputs.append({o.selector, QSizeF(physical.width() / o.scale, physical.height() / o.scale), {}, {}, o.scale});
    }
    if (outputs.isEmpty()) return failed("no usable display");
    report("preparing display assets");
    const auto mode = Login::modeFor(snapshot->profile, QDateTime::currentDateTime());
    auto presentation = Login::presentationFor(snapshot->profile, mode, directory.path(), outputs);
    QIcon::setThemeSearchPaths({"/usr/share/icons", "/usr/local/share/icons"});
    QIcon::setThemeName(snapshot->profile.iconTheme);
    auto canvas = presentation.palette.value("canvas"); canvas.alpha = 1;
    auto avatar = LockLogin::renderAvatar(QColor(Colors::qtArgb(presentation.palette.value("primary"))), QColor(Colors::qtArgb(canvas)));
    QByteArray avatarBytes; QBuffer avatarBuffer(&avatarBytes);
    const bool hasAvatar = avatarBuffer.open(QIODevice::WriteOnly) && avatar.save(&avatarBuffer, "PNG")
        && write(directory.filePath("avatar.png"), avatarBytes);
    qsizetype total = 0;
    for (qsizetype i = 0; i < presentation.outputs.size(); ++i) {
        auto &output = presentation.outputs[i];
        if (hasAvatar) output.avatarPath = directory.filePath("avatar.png");
        if (output.wallpaperPath.isEmpty()) continue;
        const auto found = std::find_if(topology.value->outputs.cbegin(), topology.value->outputs.cend(),
            [&output](const auto &o) { return o.selector == output.connector; });
        const auto &o = *found;
        const QSize physical(o.transform % 2 ? o.height : o.width, o.transform % 2 ? o.width : o.height);
        const auto pair = snapshot->profile.outputs.value(output.connector, snapshot->profile.outputs.value(QString{}));
        // A cold image decoder may need longer than the monitor query. Let it
        // use the remaining existing budget without extending the total limit.
        const auto image = total < 48 * 1024 * 1024
            ? prepared(output.wallpaperPath, physical, pair.fit, o.scale, int(std::min(qint64(1000), deadline.remainingTime() - 30))) : QByteArray{};
        output.wallpaperPath.clear();
        if (!image.isEmpty()) {
            const auto path = directory.filePath(QStringLiteral("output-%1.png").arg(i));
            if (!write(path, image)) return failed("cannot save prepared image");
            total += image.size(); output.wallpaperPath = path;
            report("wallpaper prepared");
        } else {
            report("wallpaper omitted within preparation limits");
        }
    }
    QString error;
    auto config = LockLogin::renderNative(presentation, LockLogin::Target::Login,
        QStringLiteral(HYPRSHELLD_LOCK_CLOCK_EXECUTABLE), error);
    if (!config) return failed("native layout rejected");
    config->append("\ngeneral {\n    exit_command = /usr/bin/hyprctl eval 'hl.dispatch(hl.dsp.exit())'\n}\nsessions {\n    default_session = hyprshelld-login.desktop\n}\n");
    const auto path = directory.filePath("hyprlogin.conf");
    if (!write(path, *config)) return failed("cannot save native presentation");
    directory.setAutoRemove(false);
    QFile out;
    const auto result = path.toUtf8() + '\n';
    if (!out.open(STDOUT_FILENO, QIODevice::WriteOnly) || out.write(result) != result.size() || !out.flush())
        return failed("cannot return prepared presentation");
    report("ready");
    return 0;
}
