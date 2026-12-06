#include "presentation.h"
#include "avatar_image.h"
#include "config/color_config.h"
#include "config/wallpaper_config.h"
#include "hyprland/monitor_profile.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusReply>
#include <QDBusVariant>
#include <QDeadlineTimer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QImage>
#include <QJsonArray>
#include <QProcess>
#include <QTemporaryDir>
#include <QUuid>
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <fontconfig/fontconfig.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace HyprShelld;
namespace {
QString resolvedFont(const QString &requested)
{
    const auto fallback = QGuiApplication::font().family();
    if (requested.isEmpty()) return fallback;
    // Match Settings' system-installed family policy. User-private fonts are
    // deliberately not part of the shared lock/login presentation contract.
    auto *pattern = FcPatternCreate();
    auto *objects = FcObjectSetBuild(FC_FAMILY, FC_FILE, nullptr);
    auto *fonts = pattern && objects ? FcFontList(nullptr, pattern, objects) : nullptr;
    bool found = false;
    if (fonts) {
        for (int index = 0; index < fonts->nfont && !found; ++index) {
            FcChar8 *file = nullptr;
            if (FcPatternGetString(fonts->fonts[index], FC_FILE, 0, &file) != FcResultMatch) continue;
            const auto path = QFileInfo(QString::fromUtf8(reinterpret_cast<const char *>(file))).canonicalFilePath();
            if (!path.startsWith(QStringLiteral("/usr/share/fonts/"))
                && !path.startsWith(QStringLiteral("/usr/local/share/fonts/"))) continue;
            FcChar8 *family = nullptr;
            for (int name = 0; FcPatternGetString(fonts->fonts[index], FC_FAMILY, name, &family) == FcResultMatch; ++name)
                if (QString::fromUtf8(reinterpret_cast<const char *>(family)) == requested) { found = true; break; }
        }
        FcFontSetDestroy(fonts);
    }
    if (objects) FcObjectSetDestroy(objects);
    if (pattern) FcPatternDestroy(pattern);
    return found ? requested : fallback;
}

bool ownedDirectory(const QString &path, bool create)
{
    const auto bytes = QFile::encodeName(path);
    struct stat info{};
    if (::lstat(bytes.constData(), &info) != 0) {
        if (!create || ::mkdir(bytes.constData(), 0700) != 0) return false;
        if (::lstat(bytes.constData(), &info) != 0) return false;
    }
    return S_ISDIR(info.st_mode) && info.st_uid == ::geteuid() && (info.st_mode & 0077) == 0;
}

bool writePrivate(const QString &path, const QByteArray &bytes)
{
    const QFileInfo destination(path);
    const int directory = ::open(QFile::encodeName(destination.absolutePath()).constData(),
        O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (directory < 0) return false;
    struct stat info{};
    bool valid = ::fstat(directory, &info) == 0 && S_ISDIR(info.st_mode)
        && info.st_uid == ::geteuid() && (info.st_mode & 0077) == 0;
    const auto name = QFile::encodeName(destination.fileName());
    if (valid && ::fstatat(directory, name.constData(), &info, AT_SYMLINK_NOFOLLOW) == 0)
        valid = S_ISREG(info.st_mode) && info.st_uid == ::geteuid()
            && (info.st_mode & 0077) == 0 && info.st_nlink == 1;
    else if (valid && errno != ENOENT)
        valid = false;
    if (!valid) { ::close(directory); return false; }
    // QSaveFile follows an existing symbolic link. Replace only the anchored
    // directory entry, without opening or modifying any potential link target.
    const auto temporary = QByteArray(".prepare-") + QUuid::createUuid().toByteArray(QUuid::Id128);
    const int file = ::openat(directory, temporary.constData(),
        O_CREAT | O_EXCL | O_WRONLY | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (file < 0) { ::close(directory); return false; }
    valid = ::fchmod(file, 0600) == 0;
    qsizetype written = 0;
    while (valid && written < bytes.size()) {
        const auto count = ::write(file, bytes.constData() + written, static_cast<size_t>(bytes.size() - written));
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) valid = false;
        else written += count;
    }
    valid = valid && ::fsync(file) == 0
        && ::renameat(directory, temporary.constData(), directory, name.constData()) == 0;
    ::close(file);
    if (!valid) ::unlinkat(directory, temporary.constData(), 0);
    ::close(directory);
    return valid;
}

QByteArray run(const QString &program, const QStringList &args, int timeout, qsizetype maximum)
{
    if (timeout <= 0) return {};
    QProcess process;
    process.setProgram(program);
    process.setArguments(args);
    process.setStandardErrorFile(QProcess::nullDevice());
    process.setUnixProcessParameters(QProcess::UnixProcessFlag::CloseFileDescriptors);
    const auto parent = ::getpid();
    process.setChildProcessModifier([parent, &process] {
        if (::prctl(PR_SET_PDEATHSIG, SIGKILL) != 0 || ::getppid() != parent)
            process.failChildProcessModifier("lock preparation worker lifetime");
    });
    process.start();
    process.closeWriteChannel();
    QDeadlineTimer deadline(timeout);
    QByteArray result;
    while (process.state() != QProcess::NotRunning && !deadline.hasExpired()) {
        process.waitForReadyRead(int(std::min(qint64(10), deadline.remainingTime())));
        result += process.read(maximum + 1 - result.size());
        if (result.size() > maximum) break;
    }
    if (process.state() != QProcess::NotRunning) {
        process.kill();
        process.waitForFinished(100);
        return {};
    }
    result += process.read(maximum + 1 - result.size());
    return result.size() <= maximum && process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0
        ? result : QByteArray{};
}

QString owner(const QDBusConnection &bus, const QString &name)
{
    if (!bus.isConnected()) return {};
    auto request = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"),
        QStringLiteral("/org/freedesktop/DBus"), QStringLiteral("org.freedesktop.DBus"), QStringLiteral("GetNameOwner"));
    request << name;
    const QDBusReply<QString> reply = bus.call(request, QDBus::Block, 80);
    return reply.isValid() ? reply.value() : QString{};
}

QVariantMap properties(const QDBusConnection &bus, const QString &service)
{
    auto request = QDBusMessage::createMethodCall(service, QStringLiteral("/org/hyprshelld/Config1"),
        QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("GetAll"));
    request << QStringLiteral("org.hyprshelld.Config1");
    const QDBusReply<QVariantMap> reply = bus.call(request, QDBus::Block, 120);
    return reply.isValid() ? reply.value() : QVariantMap{};
}

QJsonObject jsonCall(const QDBusConnection &bus, const QString &service, const QString &path,
                    const QString &interface, const QString &method, const QVariantList &arguments = {})
{
    auto request = QDBusMessage::createMethodCall(service, path, interface, method);
    request.setArguments(arguments);
    const auto reply = bus.call(request, QDBus::Block, 100);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().size() != 1) return {};
    const auto value = reply.arguments().first();
    const auto json = value.metaType().id() == qMetaTypeId<QDBusVariant>()
        ? qvariant_cast<QDBusVariant>(value).variant().toString() : value.toString();
    const auto parsed = Components::parseStrictJsonObject(json.toUtf8(), {.maximumBytes = 2 * 1024 * 1024, .maximumDepth = 8});
    return parsed ? *parsed.value : QJsonObject{};
}

QByteArray preparedImage(const QString &path, QSize size, const QString &fit, double scale, int timeout)
{
    const auto bytes = run(QStringLiteral(HYPRSHELLD_WALLPAPER_IMAGE_EXECUTABLE),
        {QStringLiteral("--prepare"), path, QString::number(size.width()), QString::number(size.height()), fit, QString::number(scale, 'g', 17)},
        timeout, 24 * 1024 * 1024);
    const auto parsed = Components::parseStrictJsonObject(bytes, {.maximumBytes = 24 * 1024 * 1024, .maximumDepth = 2});
    if (!parsed) return {};
    const auto &o = *parsed.value;
    if (o.value("valid") != QJsonValue(true) || o.value("width") != size.width() || o.value("height") != size.height()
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

QByteArray avatar(const QString &theme, const Colors::Rgba &foreground, const Colors::Rgba &background)
{
    const QStringList roots{QStringLiteral("/usr/share/icons"), QStringLiteral("/usr/local/share/icons"),
                            QStringLiteral(HYPRSHELLD_SYSTEM_ICON_DIRECTORY)};
    QIcon::setThemeSearchPaths(roots);
    if (!theme.isEmpty() && !theme.contains(u'/')) {
        for (const auto &root : roots) {
            const auto path = QDir(root).filePath(theme);
            if (QFileInfo(path).canonicalFilePath().startsWith(root + u'/')
                && QFileInfo::exists(path + QStringLiteral("/index.theme"))) {
                QIcon::setThemeName(theme);
                break;
            }
        }
    }
    const auto image = LockLogin::renderAvatar(QColor(Colors::qtArgb(foreground)), QColor(Colors::qtArgb(background)));
    QByteArray bytes;
    QBuffer buffer(&bytes);
    if (!buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, "PNG")) return {};
    return bytes;
}
}

int main(int argc, char **argv)
{
    const bool nativeControls = argc == 2 && QByteArray(argv[1]) == "--native-controls";
    if ((argc != 1 && !nativeControls) || ::getuid() != ::geteuid()) return 1;
    ::umask(0077);
    ::alarm(2);
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    QDeadlineTimer deadline(1050);
    const auto runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (!QDir::isAbsolutePath(runtime) || QDir::cleanPath(runtime) != runtime
        || !LockLogin::safeNativeValue(runtime) || !ownedDirectory(runtime, false)) return 1;
    const auto base = runtime + QStringLiteral("/hyprshelld-lock");
    if (!ownedDirectory(base, true)) return 1;
    const auto bus = QDBusConnection::sessionBus();
    const auto configOwner = owner(bus, QStringLiteral("org.hyprshelld.Config1"));
    if (configOwner.isEmpty()) return 1;
    const auto props = properties(bus, configOwner);
    QString error;
    const auto layout = lockLoginConfigFromJson(props.value("LockLoginSettingsJson").toString(), error);
    const auto wallpaper = wallpaperConfigFromJson(props.value("WallpaperJson").toString(), error);
    const auto colors = colorConfigFromJson(props.value("ColorsJson").toString(), error);
    const auto mode = props.value("EffectiveAppearanceMode").toString();
    if (!layout || !wallpaper || !colors || (mode != "light" && mode != "dark")
        || props.value("Revision").metaType().id() != QMetaType::ULongLong) return 1;
    LockLogin::Presentation presentation;
    presentation.nativeControls = nativeControls;
    const auto hideNotifications = props.value(QStringLiteral("HideLockScreenNotifications"));
    if (hideNotifications.metaType().id() == QMetaType::Bool && !hideNotifications.toBool())
        presentation.notificationHelper = QStringLiteral(HYPRSHELLD_LOCK_NOTIFICATION_EXECUTABLE);
    presentation.layout = *layout;
    presentation.time = {props.value("TimeHourCycle").toString(), props.value("TimeLocale").toString(),
        props.value("TimeLeadingZero").toBool(), props.value("TimeShowPeriod").toBool(), props.value("TimeShowSeconds").toBool()};
    presentation.fontFamily = resolvedFont(props.value("FontFamily").toString());
    presentation.borderEnabled = props.value("ShellBorderEnabled").toBool();
    presentation.borderWidth = props.value("ShellBorderWidth").toInt();
    presentation.cornerRadius = props.value("ShellBorderRadius").toInt();
    const auto light = mode == "light";
    const auto generated = Colors::generate(light ? Colors::Mode::Light : Colors::Mode::Dark,
        colors->source == "custom" ? QString{} : colors->preset,
        colors->source == "custom" ? Colors::parseHex(light ? colors->custom.light : colors->custom.dark) : std::nullopt,
        {}, light ? colors->lightOverrides : colors->darkOverrides);
    presentation.palette = generated.value_or(light ? Colors::defaults().light : Colors::defaults().dark);
    const auto colorOwner = owner(bus, QStringLiteral("org.hyprshelld.Color1"));
    if (!colorOwner.isEmpty()) {
        const auto snapshot = jsonCall(bus, colorOwner, QStringLiteral("/org/hyprshelld/Color1"), QStringLiteral("org.hyprshelld.Color1"), QStringLiteral("GetSnapshot"));
        const auto pair = Colors::pairFromObject(snapshot.value("palettes").toObject());
        if (pair && snapshot.value("inputRevision").toString() == props.value("Revision").toString()
            && snapshot.value("mode").toString() == mode)
            presentation.palette = light ? pair->light : pair->dark;
    }
    QJsonObject wallpaperSnapshot;
    const auto coordinatorOwner = owner(bus, QStringLiteral("org.hyprshelld.Coordinator1"));
    if (!coordinatorOwner.isEmpty())
        wallpaperSnapshot = jsonCall(bus, coordinatorOwner, QStringLiteral("/org/hyprshelld/Coordinator1/Wallpaper"),
            QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"),
            {QStringLiteral("org.hyprshelld.Wallpaper1"), QStringLiteral("SnapshotJson")});

    const auto monitorBytes = run(QStringLiteral(HYPRCTL_EXECUTABLE), {QStringLiteral("-j"), QStringLiteral("monitors")},
        int(std::min(qint64(100), deadline.remainingTime())), 512 * 1024);
    const auto topology = Hyprland::parseConnectedDisplayTopology(monitorBytes);
    if (!topology || topology.value->outputs.isEmpty() || topology.value->outputs.size() > 32) return 1;
    QMap<QString, QByteArray> assets;
    qsizetype totalAssetBytes = 0;
    bool degraded = false;
    const auto putAsset = [&](const QByteArray &bytes) {
        const auto name = QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex()) + QStringLiteral(".png");
        if (!assets.contains(name)) { assets.insert(name, bytes); totalAssetBytes += bytes.size(); }
        return name;
    };
    auto canvas = presentation.palette.value("canvas"); canvas.alpha = 1;
    const auto avatarBytes = avatar(props.value("IconTheme").toString(), presentation.palette.value("primary"), canvas);
    const auto avatarName = avatarBytes.isEmpty() ? QString{} : putAsset(avatarBytes);
    for (const auto &output : topology.value->outputs) {
        if (!output.enabled || !output.mirrorOf.isEmpty()) continue;
        const QSize physical(output.transform % 2 ? output.height : output.width,
                             output.transform % 2 ? output.width : output.height);
        LockLogin::OutputPresentation rendered{output.selector,
            QSizeF(physical.width() / output.scale, physical.height() / output.scale), {}, avatarName, output.scale};
        const auto assignment = wallpaper->outputs.value(output.selector, wallpaper->defaultAssignment);
        auto path = wallpaperPathForAppearance(assignment, mode);
        if (assignment.mode == "rotation" && wallpaperSnapshot.value("revision").toString() == props.value("Revision").toString()) {
            const auto key = wallpaper->outputs.contains(output.selector) ? output.selector : QString{};
            for (const auto &entry : wallpaperSnapshot.value("rotations").toArray()) {
                const auto row = entry.toObject();
                if (row.value("name").toString() == key) path = row.value("path").toString();
            }
        }
        if (wallpaper->enabled && !path.isEmpty() && totalAssetBytes < 48 * 1024 * 1024 && deadline.remainingTime() > 30) {
            const auto image = preparedImage(path, physical, assignment.fit, output.scale,
                int(std::min(qint64(250), deadline.remainingTime() - 25)));
            if (!image.isEmpty()) rendered.wallpaperPath = putAsset(image);
            else degraded = true;
        } else if (wallpaper->enabled) degraded = true;
        presentation.outputs.append(rendered);
    }
    if (presentation.outputs.isEmpty()) return 1;
    // Recheck the source tuple before publishing; no running lock is restyled.
    const auto latest = properties(bus, configOwner);
    if (latest.value("Revision") != props.value("Revision") || latest.value("EffectiveAppearanceMode") != props.value("EffectiveAppearanceMode")) return 1;
    QTemporaryDir temporary(base + QStringLiteral("/presentation-XXXXXX"));
    if (!temporary.isValid() || !ownedDirectory(temporary.path(), false)) return 1;
    for (auto it = assets.cbegin(); it != assets.cend(); ++it)
        if (!writePrivate(temporary.path() + u'/' + it.key(), it.value())) return 1;
    for (auto &output : presentation.outputs) {
        if (!output.wallpaperPath.isEmpty()) output.wallpaperPath.prepend(temporary.path() + u'/');
        if (!output.avatarPath.isEmpty()) output.avatarPath.prepend(temporary.path() + u'/');
    }
    const auto config = LockLogin::renderNative(presentation, LockLogin::Target::Lock,
        QStringLiteral(HYPRSHELLD_LOCK_CLOCK_EXECUTABLE), error);
    const auto configPath = temporary.path() + QStringLiteral("/hyprlock.conf");
    if (!config || !writePrivate(configPath, *config)
        || !writePrivate(temporary.path() + QStringLiteral("/config.sha256"),
            QCryptographicHash::hash(*config, QCryptographicHash::Sha256).toHex() + '\n')
        || !writePrivate(temporary.path() + QStringLiteral("/status"), degraded ? "opaque-fallback\n" : "prepared\n")) return 1;
    // Mark the complete generation persistent before committing the pointer.
    temporary.setAutoRemove(false);
    if (!writePrivate(base + QStringLiteral("/last-good"), configPath.toUtf8() + '\n')) return 1;
    QFile output;
    const auto result = configPath.toUtf8() + '\n';
    return output.open(STDOUT_FILENO, QIODevice::WriteOnly) && output.write(result) == result.size() && output.flush() ? 0 : 1;
}
