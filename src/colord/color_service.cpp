#include "color_service.h"

#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDBusVariant>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSet>
#include <cmath>
#include <sys/stat.h>

namespace HyprShelld {
namespace {
const QString configName = QStringLiteral("org.hyprshelld.Config1");
const QString configPath = QStringLiteral("/org/hyprshelld/Config1");
const QString colorPath = QStringLiteral("/org/hyprshelld/Color1");
const QString colorInterface = QStringLiteral("org.hyprshelld.Color1");
const QString savedId = QStringLiteral("saved");
const QString wallpaperName = QStringLiteral("org.hyprshelld.Coordinator1");
const QString wallpaperPath = QStringLiteral("/org/hyprshelld/Coordinator1/Wallpaper");
const QString wallpaperInterface = QStringLiteral("org.hyprshelld.Wallpaper1");
QString compact(const QJsonObject &object) { return QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact)); }
QString identity(const QString &path) {
    struct stat info{};
    if (::stat(QFile::encodeName(path).constData(), &info) != 0 || !S_ISREG(info.st_mode)) return {};
    return QStringList{QString::number(info.st_dev), QString::number(info.st_ino), QString::number(info.st_size),
        QString::number(info.st_mtim.tv_sec), QString::number(info.st_mtim.tv_nsec),
        QString::number(info.st_ctim.tv_sec), QString::number(info.st_ctim.tv_nsec)}.join(':');
}
QString assignmentKey(const ColorConfig &config, const WallpaperConfig &wallpaper) {
    return config.wallpaper.source == "connector" && wallpaper.outputs.contains(config.wallpaper.connector)
        ? config.wallpaper.connector : QString{};
}
WallpaperAssignment selectedAssignment(const ColorConfig &config, const WallpaperConfig &wallpaper) {
    return wallpaper.outputs.value(assignmentKey(config, wallpaper), wallpaper.defaultAssignment);
}
bool followsWallpaper(const ColorConfig &config) {
    return config.source == "wallpaper" && config.wallpaper.source != "images";
}
bool followsRotation(const ColorConfig &config, const WallpaperConfig &wallpaper) {
    return followsWallpaper(config) && selectedAssignment(config, wallpaper).mode == "rotation";
}
}

struct ColorService::Extraction {
    QString identity;
    QString digest;
    QJsonArray swatches;
    QVector<Colors::Rgba> accents;
};
struct ColorService::Request {
    QString owner;
    ColorConfig config;
    QString lightPath;
    QString darkPath;
    bool rotation = false;
    QMap<QString, QString> identities;
    QMap<QString, std::shared_ptr<Extraction>> results;
    QString error;
};
struct ColorService::Job {
    QProcess process;
    QTimer timer;
    QByteArray output;
    QString path;
    QString identity;
    bool retired = false;
};

ColorService::ColorService(QDBusConnection connection, QString helperExecutable, QObject *parent)
    : QObject(parent), connection_(std::move(connection)), helperExecutable_(std::move(helperExecutable)) {
    snapshot_ = compact(snapshot(palettes_, {}, QStringLiteral("unavailable"), QStringLiteral("Waiting for saved color preferences.")));
    configDebounce_.setSingleShot(true);
    connect(&configDebounce_, &QTimer::timeout, this, &ColorService::refreshConfig);
    fileDebounce_.setSingleShot(true);
    fileDebounce_.setInterval(200);
    connect(&fileDebounce_, &QTimer::timeout, this, [this] {
        if (!inputsReady_) return;
        const auto paths = sourcePaths(config_);
        if (identity(paths.first) != sources_.value("light").toObject().value("identity").toString()
            || identity(paths.second) != sources_.value("dark").toObject().value("identity").toString()) requestSaved();
        else watchSources();
    });
    connect(&files_, &QFileSystemWatcher::fileChanged, this, [this] { fileDebounce_.start(); });
    connect(&files_, &QFileSystemWatcher::directoryChanged, this, [this] { fileDebounce_.start(); });
    auto *watcher = new QDBusServiceWatcher({}, connection_, QDBusServiceWatcher::WatchForOwnerChange, this);
    watcher->addWatchedService(configName);
    watcher->addWatchedService(wallpaperName);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this, &ColorService::ownerChanged);
    // Preview owners are added to this watcher on admission.
    watcher->setObjectName(QStringLiteral("owners"));
    connect(this, &ColorService::previewFinished, this, [this](const QString &owner, const QString &id, const QString &json) {
        if (!owner.startsWith(':')) return;
        auto signal = QDBusMessage::createTargetedSignal(owner, colorPath, colorInterface, QStringLiteral("PreviewReady"));
        signal.setArguments({id, json});
        connection_.send(signal);
    });
}

ColorService::~ColorService() {
    for (auto *job : std::as_const(jobs_)) {
        job->process.disconnect(this);
        job->timer.stop();
        job->process.kill();
        job->process.waitForFinished(1000);
        delete job;
    }
}

QString ColorService::imageHelperExecutable() { return QStringLiteral(HYPRSHELLD_COLOR_IMAGE_EXECUTABLE); }

void ColorService::start() {
    connection_.connect(configName, configPath, QStringLiteral("org.freedesktop.DBus.Properties"),
        QStringLiteral("PropertiesChanged"), this, SLOT(configChanged(QString,QVariantMap,QStringList,QDBusMessage)));
    refreshConfig();
    connection_.connect(wallpaperName, wallpaperPath, wallpaperInterface, QStringLiteral("SnapshotChanged"),
        this, SLOT(wallpaperChanged(QString,QDBusMessage)));
    refreshWallpaper();
}

void ColorService::ownerChanged(const QString &name, const QString &, const QString &owner) {
    if (name == wallpaperName) {
        ++wallpaperObservation_;
        wallpaperOwner_ = owner;
        invalidateWallpaper();
        if (!owner.isEmpty()) refreshWallpaper();
        return;
    }
    if (name != configName) {
        if (owner.isEmpty()) {
            const auto ids = requests_.keys();
            for (const auto &id : ids) if (requests_.value(id)->owner == name) cancelRequest(id);
            findChild<QDBusServiceWatcher *>(QStringLiteral("owners"))->removeWatchedService(name);
        }
        return;
    }
    ++observation_;
    configOwner_ = owner;
    if (owner.isEmpty()) setUnavailable(QStringLiteral("Color preferences are unavailable; keeping the last palette."));
    else configDebounce_.start(0);
}

void ColorService::configChanged(const QString &interfaceName, const QVariantMap &, const QStringList &, const QDBusMessage &message) {
    if (interfaceName != configName || (!configOwner_.isEmpty() && message.service() != configOwner_)) return;
    ++observation_;
    const auto previous = sourcePaths(config_);
    configRefreshPending_ = true;
    reconcileWallpaperSources(previous);
    configDebounce_.start(0);
}

QPair<QString, QString> ColorService::sourcePaths(const ColorConfig &config) const {
    if (config.source != "wallpaper") return {};
    if (config.wallpaper.source == "images") return {config.wallpaper.lightPath, config.wallpaper.darkPath};
    const auto assignment = selectedAssignment(config, wallpaper_);
    if (assignment.mode != "rotation")
        return {wallpaperPathForAppearance(assignment, QStringLiteral("light")),
                wallpaperPathForAppearance(assignment, QStringLiteral("dark"))};
    if (!wallpaperReady_ || configRefreshPending_ || wallpaperRevision_ != revision_) return {};
    const auto path = rotationPaths_.value(assignmentKey(config, wallpaper_));
    // Runtime publishes an accepted ORIGINAL, never a folder or render-sized
    // transition image. Do not decode a path outside the configured album.
    if (!WallpaperSettings::isValidPath(path, false) || QDir::cleanPath(path) != path
        || !WallpaperSettings::isValidFolder(assignment.rotation.folder)
        || QFileInfo(path).absolutePath() != assignment.rotation.folder || QFileInfo(path).isSymLink()) return {};
    return {path, path};
}

void ColorService::reconcileWallpaperSources(const QPair<QString, QString> &previous) {
    const auto ids = requests_.keys();
    for (const auto &id : ids) {
        const auto request = requests_.value(id);
        if (!request->rotation || id == savedId) continue;
        if (sourcePaths(request->config) == QPair(request->lightPath, request->darkPath)) continue;
        cancelRequest(id);
        emit previewFinished(request->owner, id, compact(snapshot(palettes_, {}, QStringLiteral("unavailable"),
            QStringLiteral("The rotating wallpaper source changed. Preview its colors again."))));
    }
    if (inputsReady_ && followsRotation(config_, wallpaper_) && previous != sourcePaths(config_)) requestSaved();
}

void ColorService::invalidateWallpaper() {
    const auto previous = sourcePaths(config_);
    wallpaperReady_ = false;
    wallpaperRevision_.clear();
    rotationPaths_.clear();
    reconcileWallpaperSources(previous);
}

void ColorService::wallpaperChanged(const QString &json, const QDBusMessage &message) {
    if (wallpaperOwner_.isEmpty() || message.service() != wallpaperOwner_) return;
    ++wallpaperObservation_;
    acceptWallpaper(json);
}

void ColorService::refreshWallpaper() {
    const auto serial = ++wallpaperObservation_;
    if (wallpaperOwner_.isEmpty()) {
        auto request = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"),
            QStringLiteral("/org/freedesktop/DBus"), QStringLiteral("org.freedesktop.DBus"), QStringLiteral("GetNameOwner"));
        request.setArguments({wallpaperName});
        request.setAutoStartService(false);
        auto *pending = new QDBusPendingCallWatcher(connection_.asyncCall(request, 3000), this);
        connect(pending, &QDBusPendingCallWatcher::finished, this, [this, serial](QDBusPendingCallWatcher *call) {
            const QDBusPendingReply<QString> reply = *call;
            call->deleteLater();
            if (serial != wallpaperObservation_) return;
            if (reply.isError() || !reply.value().startsWith(':')) { invalidateWallpaper(); return; }
            wallpaperOwner_ = reply.value();
            refreshWallpaper();
        });
        return;
    }
    const auto owner = wallpaperOwner_;
    auto request = QDBusMessage::createMethodCall(owner, wallpaperPath,
        QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
    request.setArguments({wallpaperInterface, QStringLiteral("SnapshotJson")});
    request.setAutoStartService(false);
    auto *pending = new QDBusPendingCallWatcher(connection_.asyncCall(request, 3000), this);
    connect(pending, &QDBusPendingCallWatcher::finished, this, [this, serial, owner](QDBusPendingCallWatcher *call) {
        const QDBusPendingReply<QDBusVariant> reply = *call;
        call->deleteLater();
        if (serial != wallpaperObservation_ || owner != wallpaperOwner_) return;
        // The unique-destination request and observation bind this reply to
        // its owner. Qt omits the sender for optimized same-process replies.
        const auto sender = reply.reply().service();
        if (reply.isError() || (!sender.isEmpty() && sender != owner)
            || reply.value().variant().metaType().id() != QMetaType::QString) {
            invalidateWallpaper(); return;
        }
        acceptWallpaper(reply.value().variant().toString());
    });
}

void ColorService::acceptWallpaper(const QString &json) {
    if (json.size() > 2 * 1024 * 1024) { invalidateWallpaper(); return; }
    const auto bytes = json.toUtf8();
    if (QString::fromUtf8(bytes) != json) { invalidateWallpaper(); return; }
    const auto parsed = Components::parseStrictJsonObject(bytes, {.maximumBytes = 2 * 1024 * 1024, .maximumDepth = 8});
    if (!parsed) { invalidateWallpaper(); return; }
    const auto object = *parsed.value;
    const auto revision = object.value("revision").toString();
    const bool transitions = object.contains("transitionStatus") || object.contains("transitionMessage");
    bool validRevision = false;
    const auto number = revision.toULongLong(&validRevision);
    if (object.size() != 5 + (transitions ? 2 : 0) + (object.contains("rotations") ? 1 : 0)
        || !object.value("message").isString() || object.value("message").toString().size() > 4096
        || !object.value("displays").isArray() || object.value("displays").toArray().size() > 128
        || !object.value("outputs").isArray() || object.value("outputs").toArray().size() > 128
        || (transitions && (!QStringList{"idle", "static", "preparing", "running", "complete"}.contains(object.value("transitionStatus").toString())
            || !object.value("transitionMessage").isString() || object.value("transitionMessage").toString().size() > 4096))
        || !validRevision || QString::number(number) != revision
        || !QStringList{"off", "starting", "ready", "applying", "partial", "missing-image", "external-owner", "failed"}
                .contains(object.value("status").toString())
        || (object.contains("rotations") && !object.value("rotations").isArray())) { invalidateWallpaper(); return; }
    const auto rows = object.value("rotations").toArray();
    if (rows.size() > WallpaperSettings::maximumOutputs + 1) { invalidateWallpaper(); return; }
    QMap<QString, QString> paths;
    for (const auto &entry : rows) {
        const auto row = entry.toObject();
        const auto name = row.value("name").toString();
        const auto path = row.value("path").toString();
        if (!entry.isObject() || row.size() != 6 || !row.value("name").isString()
            || (!name.isEmpty() && !WallpaperSettings::isValidConnector(name)) || paths.contains(name)
            || !row.value("path").isString() || !WallpaperSettings::isValidPath(path, true)
            || !row.value("paused").isBool() || !row.value("message").isString() || row.value("message").toString().size() > 4096
            || !row.value("nextChange").isString() || row.value("nextChange").toString().size() > 128
            || !QStringList{"inactive", "loading", "ready", "paused", "empty", "failed"}.contains(row.value("status").toString())) {
            invalidateWallpaper(); return;
        }
        paths.insert(name, path);
    }
    const auto previous = sourcePaths(config_);
    wallpaperReady_ = true;
    wallpaperRevision_ = revision;
    rotationPaths_ = paths;
    reconcileWallpaperSources(previous);
}

void ColorService::refreshConfig() {
    const auto serial = ++observation_;
    auto request = QDBusMessage::createMethodCall(configOwner_.isEmpty() ? configName : configOwner_, configPath,
        QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("GetAll"));
    request.setArguments({configName});
    auto *pending = new QDBusPendingCallWatcher(connection_.asyncCall(request, 3000), this);
    connect(pending, &QDBusPendingCallWatcher::finished, this, [this, serial](QDBusPendingCallWatcher *call) {
        const QDBusPendingReply<QVariantMap> reply = *call;
        call->deleteLater();
        if (serial != observation_) return;
        if (reply.isError()) { setUnavailable(QStringLiteral("Color preferences could not be read; keeping the last palette.")); return; }
        const auto props = reply.value();
        QString error;
        const auto config = colorConfigFromJson(props.value("ColorsJson").toString(), error);
        const auto wallpaper = wallpaperConfigFromJson(props.value("WallpaperJson").toString(), error);
        if (!config || !wallpaper || props.value("Revision").metaType().id() != QMetaType::ULongLong
            || (props.value("EffectiveAppearanceMode").toString() != "light" && props.value("EffectiveAppearanceMode").toString() != "dark")) {
            setUnavailable(QStringLiteral("The saved color or wallpaper settings are incompatible.")); return;
        }
        configOwner_ = reply.reply().service();
        setInputs(*config, *wallpaper, QString::number(props.value("Revision").toULongLong()), props.value("EffectiveAppearanceMode").toString());
    });
}

void ColorService::setInputs(const ColorConfig &config, const WallpaperConfig &wallpaper, const QString &revision, const QString &mode) {
    const auto previous = sourcePaths(config_);
    const bool changed = !inputsReady_ || config_ != config;
    const bool modeChanged = mode_ != mode;
    const bool revisionChanged = revision_ != revision;
    if (wallpaper_ != wallpaper || revisionChanged) {
        const auto ids = requests_.keys();
        for (const auto &id : ids) {
            const auto request = requests_.value(id);
            if (id == savedId || !followsWallpaper(request->config)
                || (wallpaper_ == wallpaper && !request->rotation)) continue;
            cancelRequest(id);
            emit previewFinished(request->owner, id, compact(snapshot(palettes_, {}, QStringLiteral("unavailable"),
                QStringLiteral("Wallpaper preferences changed. Preview its colors again."))));
        }
    }
    config_ = config;
    wallpaper_ = wallpaper;
    revision_ = revision;
    mode_ = mode == "light" ? QStringLiteral("light") : QStringLiteral("dark");
    inputsReady_ = true;
    configRefreshPending_ = false;
    if (changed || previous != sourcePaths(config_)) requestSaved();
    else if (modeChanged || revisionChanged) {
        const auto current = QJsonDocument::fromJson(snapshot_.toUtf8()).object();
        publish(current.value("status").toString(), current.value("error").toString());
    }
}

void ColorService::setUnavailable(const QString &error) {
    inputsReady_ = false;
    const auto ids = requests_.keys();
    for (const auto &id : ids) {
        const auto owner = requests_.value(id)->owner;
        cancelRequest(id);
        if (id != savedId) emit previewFinished(owner, id, compact(snapshot(palettes_, {}, QStringLiteral("unavailable"), error)));
    }
    publish(QStringLiteral("unavailable"), error);
}

QString ColorService::caller() const { return calledFromDBus() ? message().service() : QStringLiteral("local"); }
QString ColorService::GetSnapshot() const { return snapshot_; }

QString ColorService::Preview(const QString &json) {
    QString error;
    const auto config = colorConfigFromJson(json, error);
    if (!config || !inputsReady_) {
        if (calledFromDBus()) sendErrorReply(colorInterface + ".InvalidRequest", config ? QStringLiteral("Color preferences are unavailable.") : error);
        return {};
    }
    const auto owner = caller();
    bool replacing = false;
    for (const auto &existing : std::as_const(requests_)) replacing |= existing->owner == owner;
    if (!replacing && requests_.size() >= 9) {
        if (calledFromDBus()) sendErrorReply(colorInterface + ".Busy", QStringLiteral("Too many color previews are running."));
        return {};
    }
    const auto ids = requests_.keys();
    for (const auto &id : ids) if (requests_.value(id)->owner == owner) cancelRequest(id);
    const auto id = QString::number(++requestSerial_);
    if (owner.startsWith(':')) findChild<QDBusServiceWatcher *>(QStringLiteral("owners"))->addWatchedService(owner);
    enqueue(id, owner, *config);
    return id;
}

bool ColorService::Cancel(const QString &id) {
    if (id == savedId || !requests_.contains(id) || requests_.value(id)->owner != caller()) return false;
    cancelRequest(id);
    return true;
}

void ColorService::RetrySavedSource() {
    if (!inputsReady_) { refreshConfig(); return; }
    cache_.clear(); cacheOrder_.clear();
    if (followsRotation(config_, wallpaper_)) refreshWallpaper();
    requestSaved();
}

void ColorService::requestSaved() {
    ++generation_;
    cancelRequest(savedId);
    watchSources();
    publish(QStringLiteral("updating"));
    enqueue(savedId, {}, config_);
}

void ColorService::watchSources() {
    if (!files_.files().isEmpty()) files_.removePaths(files_.files());
    if (!files_.directories().isEmpty()) files_.removePaths(files_.directories());
    const auto paths = sourcePaths(config_);
    QSet<QString> selected{paths.first, paths.second}; selected.remove({});
    QSet<QString> parents;
    for (const auto &path : selected) {
        if (QFileInfo::exists(path)) files_.addPath(path);
        parents.insert(QFileInfo(path).absolutePath());
    }
    for (const auto &parent : parents) if (QFileInfo(parent).isDir()) files_.addPath(parent);
}

void ColorService::enqueue(const QString &id, const QString &owner, const ColorConfig &config) {
    auto request = std::make_shared<Request>();
    request->owner = owner;
    request->config = config;
    const auto paths = sourcePaths(config);
    request->lightPath = paths.first;
    request->darkPath = paths.second;
    request->rotation = followsRotation(config, wallpaper_);
    request->identities.insert(paths.first, identity(paths.first));
    request->identities.insert(paths.second, identity(paths.second));
    if (config.source == "wallpaper" && (paths.first.isEmpty() || paths.second.isEmpty()))
        request->error = request->rotation
            ? QStringLiteral("Waiting for the saved rotation's accepted wallpaper; keeping the last palette.")
            : QStringLiteral("Choose an original image for both light and dark colors.");
    requests_.insert(id, request);
    QTimer::singleShot(0, this, &ColorService::pump);
}

void ColorService::cancelRequest(const QString &id) {
    requests_.remove(id);
    for (auto *job : std::as_const(jobs_)) {
        bool needed = false;
        for (const auto &request : std::as_const(requests_))
            needed |= request->identities.contains(job->path) && request->identities.value(job->path) == job->identity;
        if (!needed && !job->retired) {
            job->retired = true;
            job->timer.stop();
            job->process.kill();
        }
    }
}

void ColorService::pump() {
    auto ids = requests_.keys();
    if (ids.removeOne(savedId)) ids.prepend(savedId);
    for (const auto &id : ids) {
        if (!requests_.contains(id)) continue;
        auto request = requests_.value(id);
        if (!request->error.isEmpty() || request->config.source != "wallpaper") { finishRequest(id); continue; }
        const QSet<QString> paths{request->lightPath, request->darkPath};
        for (const auto &path : paths) {
            if (request->results.contains(path)) continue;
            const auto sourceIdentity = request->identities.value(path);
            const auto key = path + '\n' + sourceIdentity;
            if (sourceIdentity.isEmpty()) { request->error = QStringLiteral("A selected source image is missing or cannot be read."); break; }
            if (identity(path) != sourceIdentity) { request->error = QStringLiteral("A source image changed during extraction. Regenerate its colors."); break; }
            if (cache_.contains(key)) {
                request->results.insert(path, cache_.value(key));
                cacheOrder_.removeAll(key); cacheOrder_.append(key);
                continue;
            }
            bool running = false;
            for (auto *job : std::as_const(jobs_)) running |= !job->retired && job->path == path && job->identity == sourceIdentity;
            if (running || jobs_.size() >= 2) continue;
            auto *job = new Job;
            job->path = path;
            job->identity = sourceIdentity;
            jobs_.append(job);
            job->timer.setSingleShot(true);
            job->timer.setInterval(6500);
            connect(&job->timer, &QTimer::timeout, this, [this, job] { finishJob(job, QStringLiteral("Image color extraction timed out.")); });
            connect(&job->process, &QProcess::readyReadStandardOutput, this, [this, job] {
                job->output += job->process.readAllStandardOutput();
                if (job->output.size() > 64 * 1024) finishJob(job, QStringLiteral("Image color extraction exceeded its response limit."));
            });
            QProcessEnvironment environment;
            environment.insert(QStringLiteral("LANG"), QStringLiteral("C.UTF-8"));
            job->process.setProcessEnvironment(environment);
            job->process.setUnixProcessParameters(QProcess::UnixProcessFlag::CloseFileDescriptors);
            job->process.setWorkingDirectory(QStringLiteral("/"));
            job->process.setStandardInputFile(QProcess::nullDevice());
            job->process.setStandardErrorFile(QProcess::nullDevice());
            connect(&job->process, &QProcess::errorOccurred, this, [this, job](QProcess::ProcessError error) {
                if (error == QProcess::FailedToStart) finishJob(job, QStringLiteral("The color image helper could not start."));
            });
            connect(&job->process, qOverload<int,QProcess::ExitStatus>(&QProcess::finished), this,
                [this, job](int, QProcess::ExitStatus) { finishJob(job); });
            job->process.start(helperExecutable_, {QStringLiteral("--colors"), path});
            job->timer.start();
        }
        if (!request->error.isEmpty() || (request->results.contains(request->lightPath) && request->results.contains(request->darkPath))) finishRequest(id);
    }
}

void ColorService::finishJob(Job *job, const QString &failure) {
    job->timer.stop();
    if (!failure.isEmpty() && job->process.state() != QProcess::NotRunning) {
        // Keep the physical slot until the killed helper actually retires.
        job->retired = true;
        for (const auto &request : std::as_const(requests_))
            if (request->identities.contains(job->path) && request->identities.value(job->path) == job->identity) request->error = failure;
        job->process.kill();
        QTimer::singleShot(0, this, &ColorService::pump);
        return;
    }
    job->output += job->process.readAllStandardOutput();
    QString error = failure;
    std::shared_ptr<Extraction> extracted;
    if (!job->retired && error.isEmpty()) {
        const auto result = QJsonDocument::fromJson(job->output).object();
        const auto swatches = result.value("swatches").toArray();
        if (job->output.size() > 64 * 1024 || job->process.exitStatus() != QProcess::NormalExit || job->process.exitCode() != 0
            || !result.value("valid").toBool() || result.value("algorithmVersion").toInt() != Colors::AlgorithmVersion
            || result.value("identity").toString() != job->identity || identity(job->path) != job->identity
            || result.value("sha256").toString().size() != 64 || swatches.isEmpty() || swatches.size() > Colors::MaximumSwatches) {
            error = QStringLiteral("The source could not be analyzed. Check that it is an unchanged PNG/JPEG within the image limits.");
        } else {
            QVector<Colors::HistogramColor> histogram;
            double totalPopulation = 0;
            for (const auto &entry : swatches) {
                const auto object = entry.toObject();
                const auto color = Colors::colorFromJson(object.value("color").toObject(), false);
                const auto population = object.value("population").toDouble(-1);
                totalPopulation += population;
                if (!entry.isObject() || object.size() != 2 || !object.value("color").isObject()
                    || !object.value("population").isDouble() || !color || !std::isfinite(population)
                    || population <= 0 || totalPopulation > Colors::MaximumSamples) {
                    error = QStringLiteral("The color image helper returned invalid swatches."); break;
                }
                histogram.append({*color, population});
            }
            if (error.isEmpty()) {
                extracted = std::make_shared<Extraction>(Extraction{job->identity, result.value("sha256").toString(), swatches, Colors::selectAccents(histogram)});
                const auto key = job->path + '\n' + job->identity;
                cache_.insert(key, extracted); cacheOrder_.removeAll(key); cacheOrder_.append(key);
                while (cacheOrder_.size() > 16) cache_.remove(cacheOrder_.takeFirst());
            }
        }
    }
    if (!job->retired) {
        for (const auto &request : std::as_const(requests_)) {
            if (!request->identities.contains(job->path) || request->identities.value(job->path) != job->identity) continue;
            if (extracted) request->results.insert(job->path, extracted);
            else request->error = error;
        }
    }
    jobs_.removeOne(job);
    job->process.disconnect(this);
    // The signal emitter must survive its finished callback.
    QTimer::singleShot(0, this, [job] { delete job; });
    QTimer::singleShot(0, this, &ColorService::pump);
}

void ColorService::finishRequest(const QString &id) {
    const auto request = requests_.take(id);
    if (!request) return;
    Colors::PalettePair pair;
    QJsonObject sources;
    QString error = request->error;
    if (error.isEmpty() && request->config.source == "wallpaper") {
        for (const auto &path : QSet<QString>{request->lightPath, request->darkPath}) {
            const auto extracted = request->results.value(path);
            if (!extracted || extracted->identity != identity(path)) {
                error = QStringLiteral("A source image changed before its paired palette was ready. Regenerate the colors.");
                break;
            }
        }
    }
    if (error.isEmpty()) {
        const auto resolve = [&](Colors::Mode mode) -> std::optional<Colors::Palette> {
            const auto light = mode == Colors::Mode::Light;
            const auto &config = request->config;
            const auto path = light ? request->lightPath : request->darkPath;
            const auto extracted = request->results.value(path);
            std::optional<Colors::Rgba> seed;
            if (config.source == "custom") seed = Colors::parseHex(light ? config.custom.light : config.custom.dark);
            if (extracted) sources.insert(light ? "light" : "dark", QJsonObject{{"path", path}, {"identity", extracted->identity}, {"sha256", extracted->digest}, {"swatches", extracted->swatches}});
            return Colors::generate(mode, config.source == "preset" ? config.preset : QString{}, seed,
                extracted ? extracted->accents : QVector<Colors::Rgba>{}, light ? config.lightOverrides : config.darkOverrides, &error);
        };
        const auto light = resolve(Colors::Mode::Light);
        const auto dark = resolve(Colors::Mode::Dark);
        if (light && dark) pair = {*light, *dark};
        else if (error.isEmpty()) error = QStringLiteral("The requested colors could not be generated.");
    }
    if (id == savedId) {
        if (error.isEmpty()) { palettes_ = pair; sources_ = sources; }
        publish(error.isEmpty() ? QStringLiteral("ready") : QStringLiteral("degraded"), error);
    } else {
        emit previewFinished(request->owner, id, compact(snapshot(error.isEmpty() ? pair : palettes_, sources,
            error.isEmpty() ? QStringLiteral("ready") : QStringLiteral("degraded"), error)));
    }
}

QJsonObject ColorService::snapshot(const Colors::PalettePair &pair, const QJsonObject &sources, const QString &status, const QString &error) const {
    return {{"schemaVersion", 1}, {"algorithmVersion", Colors::AlgorithmVersion}, {"generation", QString::number(generation_)},
        {"inputRevision", revision_}, {"mode", mode_}, {"status", status}, {"error", error},
        {"palettes", Colors::pairToObject(pair)}, {"sources", sources},
        {"data", Colors::exportData(pair, mode_ == "light" ? Colors::Mode::Light : Colors::Mode::Dark)}};
}

void ColorService::publish(const QString &status, const QString &error) {
    snapshot_ = compact(snapshot(palettes_, sources_, status, error));
    emit SnapshotChanged(snapshot_);
}

} // namespace HyprShelld
