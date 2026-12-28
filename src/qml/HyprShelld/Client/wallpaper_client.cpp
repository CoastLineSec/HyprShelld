#include "wallpaper_client.h"
#include "config/wallpaper_config.h"
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusServiceWatcher>
#include <QDBusVariant>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <dlfcn.h>

namespace HyprShelld {
namespace {
const QString service = QStringLiteral("org.hyprshelld.Coordinator1");
const QString path = QStringLiteral("/org/hyprshelld/Coordinator1/Wallpaper");
const QString interface = QStringLiteral("org.hyprshelld.Wallpaper1");
QString builtInWallpaperDirectory() {
    // Resolve beside the loaded module so a staged/relocated install never
    // borrows wallpapers from another install or from the development tree.
    Dl_info module{};
    if (!::dladdr(reinterpret_cast<const void *>(&builtInWallpaperDirectory), &module)
        || !module.dli_fname) return {};
    const auto library = QFileInfo(QString::fromLocal8Bit(module.dli_fname)).canonicalFilePath();
    if (library.isEmpty()) return {};
    const auto directory = QFileInfo(library).absolutePath();
    if (directory == QFileInfo(QStringLiteral(HYPRSHELLD_CLIENT_BUILD_DIRECTORY)).canonicalFilePath())
        return QStringLiteral(HYPRSHELLD_BUILTIN_WALLPAPER_SOURCE_DIRECTORY);
    return QDir(directory).absoluteFilePath(QStringLiteral(HYPRSHELLD_BUILTIN_WALLPAPER_RELATIVE_DIRECTORY));
}
QString builtInWallpaperPath(const QString &name) {
    const auto directory = builtInWallpaperDirectory();
    if (directory.isEmpty()) return {};
    const QFileInfo file(QDir(directory).filePath(name));
    return file.isFile() && file.isReadable() ? file.canonicalFilePath() : QString{};
}
bool text(const QJsonValue &value, qsizetype maximum, bool empty = true) {
    if (!value.isString()) return false;
    const auto string = value.toString();
    return string.size() <= maximum && (empty || !string.isEmpty())
        && !string.contains(QChar::Null) && QString::fromUtf8(string.toUtf8()) == string;
}
bool timestamp(const QJsonValue &value) {
    if (!text(value, 64)) return false;
    const auto time = value.toString();
    if (time.isEmpty()) return true;
    static const QRegularExpression isoPattern(QStringLiteral(
        "\\A[0-9]{4}-[0-9]{2}-[0-9]{2}T(?:[01][0-9]|2[0-3]):[0-5][0-9]:[0-5][0-9]"
        "(?:\\.[0-9]{1,3})?(?:Z|[+-](?:[01][0-9]|2[0-3]):[0-5][0-9])\\z"));
    return isoPattern.match(time).hasMatch() && QDateTime::fromString(time, Qt::ISODateWithMs).isValid();
}
bool validSnapshot(const QJsonObject &object) {
    static const QStringList states{QStringLiteral("off"), QStringLiteral("shell-stopped"), QStringLiteral("starting"),
        QStringLiteral("ready"), QStringLiteral("applying"), QStringLiteral("partial"), QStringLiteral("missing-image"),
        QStringLiteral("external-owner"), QStringLiteral("failed"), QStringLiteral("unavailable")};
    const bool transitions = object.contains("transitionStatus") || object.contains("transitionMessage");
    const bool rotations = object.contains("rotations");
    if (object.size() != 5 + (transitions ? 2 : 0) + (rotations ? 1 : 0) || !states.contains(object.value("status").toString())
        || !text(object.value("message"), 4096) || !text(object.value("revision"), 20)
        || !object.value("displays").isArray() || !object.value("outputs").isArray()
        || object.value("displays").toArray().size() > 128 || object.value("outputs").toArray().size() > 128)
        return false;
    if (transitions && (!QStringList{"idle", "static", "preparing", "running", "complete"}.contains(object.value("transitionStatus").toString())
        || !text(object.value("transitionMessage"), 4096))) return false;
    if (rotations) {
        if (!object.value("rotations").isArray() || object.value("rotations").toArray().size() > 33) return false;
        QSet<QString> assignments;
        for (const auto &value : object.value("rotations").toArray()) {
            const auto row = value.toObject();
            const auto name = row.value("name").toString();
            if (!value.isObject() || row.size() != 6 || !text(row.value("name"), 128)
                || (!name.isEmpty() && !WallpaperSettings::isValidConnector(name)) || assignments.contains(name)
                || !text(row.value("path"), 4096) || !WallpaperSettings::isValidPath(row.value("path").toString(), true)
                || !row.value("paused").isBool() || !text(row.value("message"), 4096)
                || !timestamp(row.value("nextChange"))
                || !QStringList{"inactive", "loading", "ready", "paused", "empty", "failed"}.contains(row.value("status").toString())) return false;
            assignments.insert(name);
        }
    }
    const auto revision = object.value("revision").toString();
    bool revisionValid = false;
    const auto number = revision.toULongLong(&revisionValid);
    if (!revision.isEmpty() && (!revisionValid || QString::number(number) != revision)) return false;
    QSet<QString> names;
    for (const auto &value : object.value("displays").toArray()) {
        const auto display = value.toObject();
        if (!value.isObject() || display.size() != 4 || !text(display.value("name"), 128, false)
            || !text(display.value("description"), 4096) || display.value("width").toInt() <= 0
            || display.value("height").toInt() <= 0 || names.contains(display.value("name").toString())) return false;
        names.insert(display.value("name").toString());
    }
    names.clear();
    const QStringList outputStates{QStringLiteral("pending"), QStringLiteral("accepted"), QStringLiteral("fallback"),
        QStringLiteral("failed"), QStringLiteral("missing-image")};
    const QStringList fits{QStringLiteral("cover"), QStringLiteral("contain"), QStringLiteral("tile")};
    for (const auto &value : object.value("outputs").toArray()) {
        const auto output = value.toObject();
        if (!value.isObject() || output.size() != 6 || !text(output.value("name"), 128, false)
            || !text(output.value("path"), 4096) || !text(output.value("reportedPath"), 4096)
            || !text(output.value("message"), 4096) || !fits.contains(output.value("fit").toString())
            || !outputStates.contains(output.value("status").toString())
            || names.contains(output.value("name").toString())) return false;
        names.insert(output.value("name").toString());
    }
    return true;
}
}
WallpaperThumbnail::WallpaperThumbnail(QObject *parent) : QObject(parent) {
    load_.setSingleShot(true);
    connect(&load_, &QTimer::timeout, this, [this] { probe_.validate(path_); });
    connect(&probe_, &WallpaperMediaProbe::finished, this, [this](uint, const QString &name, bool valid) {
        if (valid && name == path_) emit changed();
    });
}

void WallpaperThumbnail::setPath(const QString &name) {
    if (name == path_) return;
    load_.stop();
    probe_.cancel();
    probe_.discardPreview();
    path_ = name;
    // Coalesce changes from the saved revision, output and draft bindings.
    if (WallpaperSettings::isValidPath(name, false)) load_.start(0);
    emit pathChanged();
    emit changed();
}

WallpaperClient::WallpaperClient(QObject *parent) : WallpaperClient(QDBusConnection::sessionBus(), parent) {}
WallpaperClient::WallpaperClient(QDBusConnection connection, QObject *parent)
    : QObject(parent), connection_(std::move(connection)),
      builtInLightPath_(builtInWallpaperPath(QStringLiteral("quiet-peaks-light.png"))),
      builtInDarkPath_(builtInWallpaperPath(QStringLiteral("quiet-peaks-dark.png"))) {
    connect(&media_, &WallpaperMediaProbe::finished, this, &WallpaperClient::validationFinished);
    connect(&discovery_, &WallpaperDisplayDiscovery::finished, this, [this](const QVariantList &displays, const QString &error) {
        if (!available_) { displays_ = displays; if (!error.isEmpty()) message_ = error; emit changed(); }
    });
    auto *watcher = new QDBusServiceWatcher(service, connection_, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this, [this](const QString &, const QString &, const QString &owner) {
        ++generation_; ++refreshSerial_;
        available_ = false; outputs_.clear(); displays_.clear(); rotations_.clear(); rotationSupported_ = false; revision_.clear();
        transitionStatus_ = QStringLiteral("idle"); transitionMessage_.clear();
        status_ = QStringLiteral("shell-stopped");
        message_ = QStringLiteral("The shell is stopped. Choices can be saved without starting wallpaper.");
        emit changed();
        if (!owner.isEmpty()) refresh();
    });
    connection_.connect(service, path, interface, QStringLiteral("SnapshotChanged"), this, SLOT(snapshotChanged(QString)));
    refresh();
}
void WallpaperClient::refresh() {
    const auto generation = generation_;
    const auto serial = ++refreshSerial_;
    auto message = QDBusMessage::createMethodCall(service, path, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
    message.setArguments({interface, QStringLiteral("SnapshotJson")});
    message.setAutoStartService(false);
    auto *watcher = new QDBusPendingCallWatcher(connection_.asyncCall(message, 3000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, generation, serial] {
        const auto reply = watcher->reply(); watcher->deleteLater();
        if (generation != generation_ || serial != refreshSerial_) return;
        if (reply.type() == QDBusMessage::ErrorMessage || reply.arguments().size() != 1) {
            if (reply.errorName() != QStringLiteral("org.freedesktop.DBus.Error.ServiceUnknown")
                && reply.errorName() != QStringLiteral("org.freedesktop.DBus.Error.NameHasNoOwner"))
                snapshotChanged({});
            return;
        }
        snapshotChanged(qvariant_cast<QDBusVariant>(reply.arguments().first()).variant().toString());
    });
}
void WallpaperClient::snapshotChanged(const QString &json) {
    ++refreshSerial_;
    // Bound the entire wire payload, including escaped paths, before parsing;
    // reject duplicate object keys instead of letting Qt silently collapse them.
    const auto bytes = json.size() <= 2 * 1024 * 1024 ? json.toUtf8() : QByteArray{};
    const auto parsed = Components::parseStrictJsonObject(bytes,
        {.maximumBytes = 2 * 1024 * 1024, .maximumDepth = 5});
    const auto object = parsed ? *parsed.value : QJsonObject{};
    if (QString::fromUtf8(bytes) != json || !parsed || !validSnapshot(object)) {
        available_ = true;
        status_ = QStringLiteral("unavailable");
        message_ = QStringLiteral("Wallpaper runtime status is unavailable. Retry to refresh the saved plan.");
        displays_.clear(); outputs_.clear(); rotations_.clear(); rotationSupported_ = false; revision_.clear();
        transitionStatus_ = QStringLiteral("idle"); transitionMessage_.clear();
        emit changed();
        return;
    }
    available_ = true;
    status_ = object.value("status").toString(); message_ = object.value("message").toString();
    transitionStatus_ = object.value("transitionStatus").toString("idle");
    transitionMessage_ = object.value("transitionMessage").toString();
    displays_ = object.value("displays").toArray().toVariantList(); outputs_ = object.value("outputs").toArray().toVariantList();
    rotations_ = object.value("rotations").toArray().toVariantList();
    rotationSupported_ = object.contains("rotations");
    revision_ = object.value("revision").toString();
    emit changed();
}
void WallpaperClient::invoke(const QString &method) {
    if (!available_) return;
    auto message = QDBusMessage::createMethodCall(service, path, interface, method);
    message.setAutoStartService(false);
    auto *watcher = new QDBusPendingCallWatcher(connection_.asyncCall(message, 3000), this);
    const auto generation = generation_;
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, generation] {
        const auto reply = watcher->reply(); watcher->deleteLater();
        if (generation != generation_) return;
        if (reply.type() == QDBusMessage::ErrorMessage) {
            message_ = QStringLiteral("Wallpaper request failed. Your saved choices are unchanged."); emit changed();
        }
    });
}
void WallpaperClient::retry() { invoke(QStringLiteral("Retry")); }
void WallpaperClient::refreshDisplays() {
    if (available_) invoke(QStringLiteral("RefreshDisplays")); else discovery_.refresh();
}
void WallpaperClient::stepRotation(const QString &assignment, int direction, const QString &expectedRevision) {
    if (!available_ || !rotationSupported_ || busy() || expectedRevision.isEmpty() || expectedRevision != revision_
        || QStringList{"off", "shell-stopped", "unavailable", "external-owner"}.contains(status_)
        || (direction != -1 && direction != 1) || (!assignment.isEmpty() && !WallpaperSettings::isValidConnector(assignment))) return;
    bool eligible = false;
    for (const auto &value : rotations_) {
        const auto row = value.toMap();
        if (row.value("name").toString() == assignment &&
            QStringList{"ready", "paused"}.contains(row.value("status").toString())) {
            eligible = true;
            break;
        }
    }
    if (!eligible) return;
    auto message = QDBusMessage::createMethodCall(service, path, interface, QStringLiteral("StepRotation"));
    message.setArguments({assignment, direction, expectedRevision});
    message.setAutoStartService(false);
    auto *watcher = new QDBusPendingCallWatcher(connection_.asyncCall(message, 3000), this);
    const auto generation = generation_;
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, generation] {
        const auto reply = watcher->reply(); watcher->deleteLater();
        if (generation != generation_) return;
        if (reply.type() == QDBusMessage::ErrorMessage || reply.arguments().size() != 1
            || reply.arguments().first().metaType().id() != QMetaType::Bool || !reply.arguments().first().toBool()) {
            message_ = QStringLiteral("Rotation could not advance. Refresh the saved runtime status and try again.");
            emit changed();
        }
    });
}
uint WallpaperClient::validateImage(const QString &path) { return media_.validate(path); }
QUrl WallpaperClient::fileUrl(const QString &path) const { return path.startsWith('/') ? QUrl::fromLocalFile(path) : QUrl{}; }
QUrl WallpaperClient::previewUrl(const QString &path) const { return media_.previewUrl(path); }
QString WallpaperClient::localFilePath(const QUrl &url) const {
    return url.isLocalFile() && url.host().isEmpty() && url.toLocalFile().startsWith('/') ? url.toLocalFile() : QString{};
}
}
