#include "publication.h"
#include "component/strict_json.h"
#include <QCryptographicHash>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDBusVariant>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <csignal>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

namespace HyprShelld::Login {
namespace {
const QString loginName = QStringLiteral("org.hyprshelld.Login1");
const QString loginPath = QStringLiteral("/org/hyprshelld/Login1");
const QString colorName = QStringLiteral("org.hyprshelld.Color1");
const QString colorPath = QStringLiteral("/org/hyprshelld/Color1");
const QString coordinatorName = QStringLiteral("org.hyprshelld.Coordinator1");
const QString wallpaperPath = QStringLiteral("/org/hyprshelld/Coordinator1/Wallpaper");
const QString wallpaperInterface = QStringLiteral("org.hyprshelld.Wallpaper1");
QJsonObject parse(const QString &json)
{
    const auto result = Components::parseStrictJsonObject(json.toUtf8(),
        {.maximumBytes = 2 * 1024 * 1024, .maximumDepth = 12});
    return result ? *result.value : QJsonObject{};
}
QString imageIdentity(const QString &path)
{
    struct stat info{};
    if (::stat(QFile::encodeName(path).constData(), &info) != 0 || !S_ISREG(info.st_mode)) return {};
    return QStringList{QString::number(info.st_dev), QString::number(info.st_ino), QString::number(info.st_size),
        QString::number(info.st_mtim.tv_sec), QString::number(info.st_mtim.tv_nsec),
        QString::number(info.st_ctim.tv_sec), QString::number(info.st_ctim.tv_nsec)}.join(':');
}
}

Publication::Publication(QDBusConnection session, QDBusConnection system, QString imageWorker, QObject *parent)
    : QObject(parent), session_(std::move(session)), system_(std::move(system)), imageWorker_(std::move(imageWorker))
{
    qDBusRegisterMetaType<QList<QByteArray>>();
    debounce_.setSingleShot(true); debounce_.setInterval(250);
    workerDeadline_.setSingleShot(true); workerDeadline_.setInterval(5000);
    jobDeadline_.setSingleShot(true); jobDeadline_.setInterval(45000);
    connect(&debounce_, &QTimer::timeout, this, &Publication::begin);
    connect(&workerDeadline_, &QTimer::timeout, this, [this] {
        worker_.kill(); finish(QStringLiteral("error"), QStringLiteral("The login image preparation timed out; the published appearance is unchanged."));
    });
    connect(&jobDeadline_, &QTimer::timeout, this, [this] {
        worker_.kill(); finish(QStringLiteral("error"), QStringLiteral("The login publication timed out; inspect its current status before retrying."));
    });
    worker_.setStandardErrorFile(QProcess::nullDevice());
    worker_.setUnixProcessParameters(QProcess::UnixProcessFlag::CloseFileDescriptors);
    const auto parentPid = ::getpid();
    worker_.setChildProcessModifier([this, parentPid] {
        if (::prctl(PR_SET_PDEATHSIG, SIGKILL) != 0 || ::getppid() != parentPid)
            worker_.failChildProcessModifier("login image worker lifetime");
    });
    connect(&worker_, &QProcess::readyReadStandardOutput, this, [this] {
        workerBytes_ += worker_.read(maximumAssetBytes + 1 - workerBytes_.size());
        if (workerBytes_.size() > maximumAssetBytes) {
            worker_.kill(); finish(QStringLiteral("error"), QStringLiteral("A login image exceeds the public image limit."));
        }
    });
    connect(&worker_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (busy_ && error == QProcess::FailedToStart)
            finish(QStringLiteral("error"), QStringLiteral("The login image preparation helper is unavailable."));
    });
    connect(&worker_, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
        [this](int code, QProcess::ExitStatus status) {
            workerDeadline_.stop();
            if (!busy_) { if (queued_) debounce_.start(); return; }
            if (jobSerial_ != serial_) { finish(QStringLiteral("pending")); return; }
            workerBytes_ += worker_.read(maximumAssetBytes + 1 - workerBytes_.size());
            if (code != 0 || status != QProcess::NormalExit || workerBytes_.isEmpty() || workerBytes_.size() > maximumAssetBytes) {
                finish(QStringLiteral("error"), QStringLiteral("A saved wallpaper could not be prepared; the published appearance is unchanged.")); return;
            }
            assets_.append(workerBytes_);
            nextAsset(jobSerial_);
        });
    auto *sessionOwners = new QDBusServiceWatcher({}, session_, QDBusServiceWatcher::WatchForOwnerChange, this);
    sessionOwners->addWatchedService(colorName); sessionOwners->addWatchedService(coordinatorName);
    connect(sessionOwners, &QDBusServiceWatcher::serviceOwnerChanged, this, &Publication::ownerChanged);
    auto *systemOwners = new QDBusServiceWatcher(loginName, system_, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(systemOwners, &QDBusServiceWatcher::serviceOwnerChanged, this, &Publication::ownerChanged);
    session_.connect(colorName, colorPath, colorName, QStringLiteral("SnapshotChanged"), this, SLOT(colorsChanged(QString,QDBusMessage)));
    session_.connect(coordinatorName, wallpaperPath, wallpaperInterface, QStringLiteral("SnapshotChanged"), this, SLOT(wallpaperChanged(QString,QDBusMessage)));
    system_.connect(loginName, loginPath, loginName, QStringLiteral("Changed"), this, SLOT(systemChanged(QString,QDBusMessage)));
    finish(QStringLiteral("disabled"));
}

Publication::~Publication() { worker_.kill(); worker_.waitForFinished(1000); }

void Publication::start() { if (!started_) { started_ = true; schedule(); } }

void Publication::setInputs(const ConfigState &inputs, const QString &mode)
{
    if (ready_ && inputs_ == inputs && mode_ == mode) return;
    inputs_ = inputs; mode_ = mode; ready_ = mode == "light" || mode == "dark";
    ++serial_;
    if (started_) schedule();
}

QString Publication::GetSnapshot() const { return snapshot_; }
void Publication::PublishNow() { schedule(true); }

void Publication::schedule(bool manual)
{
    manual_ |= manual;
    queued_ = true;
    if (!busy_ && started_) debounce_.start();
}

void Publication::finish(const QString &status, const QString &error)
{
    if (busy_ && jobManual_ && jobSerial_ != serial_) manual_ = true;
    jobDeadline_.stop(); workerDeadline_.stop();
    busy_ = false;
    updateStatus(status, error);
    if (queued_ && started_) debounce_.start();
}

void Publication::updateStatus(const QString &status, const QString &error)
{
    snapshot_ = QString::fromUtf8(QJsonDocument(QJsonObject{{"version", 1}, {"status", status},
        {"configRevision", QString::number(inputs_.revision)}, {"error", error}}).toJson(QJsonDocument::Compact));
    emit SnapshotChanged(snapshot_);
}

void Publication::callJson(const QDBusConnection &bus, const QString &service, const QString &path,
    const QString &interface, const QString &method, const QVariantList &arguments, bool autoStart,
    quint64 serial, std::function<void(quint64, const QJsonObject &)> done)
{
    auto request = QDBusMessage::createMethodCall(service, path, interface, method);
    request.setArguments(arguments); request.setAutoStartService(autoStart);
    auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(request, method == "Publish" ? 35000 : 3000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, serial, done = std::move(done)] {
        const auto reply = watcher->reply(); watcher->deleteLater();
        if (!busy_ || jobSerial_ != serial) return;
        if (serial != serial_) { finish(QStringLiteral("pending")); return; }
        QJsonObject object;
        if (reply.type() == QDBusMessage::ReplyMessage && reply.arguments().size() == 1) {
            const auto value = reply.arguments().first();
            const auto plain = value.metaType().id() == qMetaTypeId<QDBusVariant>()
                ? qvariant_cast<QDBusVariant>(value).variant() : value;
            if (plain.metaType().id() == QMetaType::QString) object = parse(plain.toString());
        }
        done(serial, object);
    });
}

void Publication::begin()
{
    if (busy_ || !ready_ || !queued_ || worker_.state() != QProcess::NotRunning) return;
    queued_ = false; busy_ = true; jobManual_ = std::exchange(manual_, false); jobSerial_ = ++serial_;
    updateStatus(QStringLiteral("preparing"));
    jobDeadline_.start();
    callJson(system_, loginName, loginPath, loginName, QStringLiteral("Inspect"), {}, true,
        jobSerial_, [this](quint64 serial, const QJsonObject &o) { inspectFinished(serial, o); });
}

void Publication::inspectFinished(quint64 serial, const QJsonObject &o)
{
    if (o.isEmpty()) { finish(QStringLiteral("error"), QStringLiteral("The optional login companion is unavailable.")); return; }
    bool revisionValid = false;
    const auto revisionNumber = o.value("revision").toString().toULongLong(&revisionValid);
    if (o.value("version") != 1 || !o.value("callerEnrolled").isBool()
        || !o.value("enrolledUid").isString() || !QStringList{"off", "automatic", "manual"}.contains(o.value("mode").toString())
        || !o.value("revision").isString() || !revisionValid || QString::number(revisionNumber) != o.value("revision").toString()
        || !o.value("published").isBool() || !o.value("profileJson").isString()
        || o.value("profileJson").toString().toUtf8().size() > maximumProfileBytes) {
        finish(QStringLiteral("error"), QStringLiteral("The login companion returned an unsupported status.")); return;
    }
    machinePolicy_ = o.value("enrolledUid").toString() + u':' + o.value("mode").toString();
    if (o.value("callerEnrolled").toBool() != true) {
        finish(QStringLiteral("disabled"), jobManual_ ? QStringLiteral("Enroll this account as the login appearance owner before publishing.") : QString{}); return;
    }
    if (!jobManual_ && o.value("mode").toString() != "automatic") { finish(QStringLiteral("disabled")); return; }
    systemRevision_ = o.value("revision").toString();
    lastPublishedKey_ = o.value("published").toBool()
        ? QString::fromLatin1(QCryptographicHash::hash(o.value("profileJson").toString().toUtf8(), QCryptographicHash::Sha256).toHex()) : QString{};
    if (systemRevision_.isEmpty()) { finish(QStringLiteral("error"), QStringLiteral("The login companion returned an unsupported status.")); return; }
    callJson(session_, colorName, colorPath, colorName, QStringLiteral("GetSnapshot"), {}, true, serial,
        [this](quint64 s, const QJsonObject &colors) { colorsFinished(s, colors); });
}

void Publication::colorsFinished(quint64 serial, const QJsonObject &o)
{
    const auto pair = Colors::pairFromObject(o.value("palettes").toObject());
    if (!pair || o.value("inputRevision").toString() != QString::number(inputs_.revision)
        || o.value("mode").toString() != mode_ || o.value("status").toString() != "ready") {
        finish(QStringLiteral("pending"), QStringLiteral("Waiting for Colors to resolve the current saved appearance; the published profile is unchanged.")); return;
    }
    profile_ = Profile{};
    profile_.configRevision = QString::number(inputs_.revision);
    profile_.layout = inputs_.lockLogin;
    profile_.time = {inputs_.timeHourCycle, inputs_.timeLocale, inputs_.timeLeadingZero,
        inputs_.timeShowPeriod, inputs_.timeShowSeconds};
    profile_.palettes = *pair; profile_.fontFamily = inputs_.fontFamily; profile_.iconTheme = inputs_.iconTheme;
    colorSources_ = o.value("sources").toObject();
    profile_.borderEnabled = inputs_.shellBorderEnabled; profile_.borderWidth = int(inputs_.shellBorderWidth);
    profile_.cornerRadius = int(inputs_.shellBorderRadius); profile_.lastPublishedMode = mode_;
    if (inputs_.appearanceMode == "automatic" && inputs_.appearanceAutomation.source == "schedule"
        && inputs_.appearanceAutomation.schedule.mode == "time") profile_.modePolicy = QStringLiteral("fixed");
    profile_.darkStartMinute = int(inputs_.appearanceAutomation.schedule.darkStartMinute);
    profile_.lightStartMinute = int(inputs_.appearanceAutomation.schedule.lightStartMinute);
    bool rotation = inputs_.wallpaper.defaultAssignment.mode == "rotation";
    for (const auto &assignment : inputs_.wallpaper.outputs) rotation |= assignment.mode == "rotation";
    if (inputs_.wallpaper.enabled && rotation) {
        callJson(session_, coordinatorName, wallpaperPath, QStringLiteral("org.freedesktop.DBus.Properties"),
            QStringLiteral("Get"), {wallpaperInterface, QStringLiteral("SnapshotJson")}, false, serial,
            [this](quint64 s, const QJsonObject &wallpaper) { prepare(s, wallpaper); });
    } else prepare(serial);
}

void Publication::prepare(quint64 serial, const QJsonObject &wallpaper)
{
    assets_.clear(); paths_.clear(); pathIndexes_.clear(); profile_.outputs.clear();
    QMap<QString, WallpaperAssignment> assignments = inputs_.wallpaper.outputs;
    assignments.insert(QString{}, inputs_.wallpaper.defaultAssignment);
    for (auto it = assignments.cbegin(); it != assignments.cend(); ++it) {
        ImagePair pair; pair.fit = it->fit;
        QString light = wallpaperPathForAppearance(*it, QStringLiteral("light"));
        QString dark = wallpaperPathForAppearance(*it, QStringLiteral("dark"));
        if (inputs_.wallpaper.enabled && it->mode == "rotation") {
            if (wallpaper.value("revision").toString() != profile_.configRevision) {
                finish(QStringLiteral("pending"), QStringLiteral("A saved rotation has no current accepted image. Start it deliberately in the desktop before publishing.")); return;
            }
            QString accepted;
            const auto rows = wallpaper.value("rotations").toArray();
            if (rows.size() <= 33) for (const auto &value : rows) {
                const auto row = value.toObject();
                if (row.value("name").toString() == it.key() && row.value("name").isString()) accepted = row.value("path").toString();
            }
            if (accepted.isEmpty() || !WallpaperSettings::isValidPath(accepted, false)
                || QFileInfo(accepted).absolutePath() != it->rotation.folder || QFileInfo(accepted).isSymLink()) {
                finish(QStringLiteral("pending"), QStringLiteral("A saved rotation has no current accepted image; the published profile is unchanged.")); return;
            }
            light = dark = accepted;
        }
        const auto add = [this](const QString &path) {
            if (!inputs_.wallpaper.enabled || path.isEmpty()) return -1;
            const auto found = pathIndexes_.constFind(path);
            if (found != pathIndexes_.cend()) return found.value();
            const int index = int(paths_.size()); paths_.append(path); pathIndexes_.insert(path, index); return index;
        };
        pair.lightAsset = add(light); pair.darkAsset = add(dark); profile_.outputs.insert(it.key(), pair);
    }
    nextAsset(serial);
}

void Publication::nextAsset(quint64 serial)
{
    if (serial != serial_) { finish(QStringLiteral("pending")); return; }
    if (assets_.size() == paths_.size()) { publish(serial); return; }
    qsizetype total = 0;
    for (const auto &bytes : assets_) total += bytes.size();
    if (total > maximumTotalAssetBytes) { finish(QStringLiteral("error"), QStringLiteral("The public login images exceed the 64 MiB total limit.")); return; }
    workerBytes_.clear();
    worker_.setProgram(imageWorker_);
    worker_.setArguments({QStringLiteral("--login-export"), paths_.at(assets_.size())});
    workerDeadline_.start(); worker_.start(); worker_.closeWriteChannel();
}

void Publication::publish(quint64 serial)
{
    // Colors records each accepted original's stat identity. Checking again
    // after image work prevents a new wallpaper from using an older palette.
    if (inputs_.colors.source == "wallpaper") {
        if (colorSources_.size() != 2) { finish(QStringLiteral("pending"), QStringLiteral("Waiting for current wallpaper colors.")); return; }
        for (const auto &variant : {QStringLiteral("light"), QStringLiteral("dark")}) {
            const auto source = colorSources_.value(variant).toObject();
            if (source.value("identity").toString().isEmpty()
                || imageIdentity(source.value("path").toString()) != source.value("identity").toString()) {
                finish(QStringLiteral("pending"), QStringLiteral("The wallpaper changed while its colors were resolving; the published profile is unchanged.")); return;
            }
        }
    }
    canonicalizeAssets(profile_, assets_);
    QString error;
    const auto encoded = encodeProfile(profile_);
    if (!decodeProfile(encoded, error) || !validateAssets(profile_, assets_, error)) {
        finish(QStringLiteral("error"), error); return;
    }
    const auto key = QString::fromLatin1(QCryptographicHash::hash(encoded, QCryptographicHash::Sha256).toHex());
    if (!jobManual_ && key == lastPublishedKey_) { finish(QStringLiteral("published")); return; }
    updateStatus(QStringLiteral("publishing"));
    callJson(system_, loginName, loginPath, loginName, QStringLiteral("Publish"),
        {QString::fromUtf8(encoded), QVariant::fromValue(assets_), !jobManual_, systemRevision_}, true, serial,
        [this, key](quint64, const QJsonObject &o) {
            QString error;
            const auto accepted = decodeProfile(o.value("profileJson").toString().toUtf8(), error);
            if (o.value("version") != 1 || o.value("published") != true || !accepted
                || accepted->configRevision != profile_.configRevision) {
                finish(QStringLiteral("error"), QStringLiteral("Login publication was not confirmed. Inspect the published profile and retry if needed.")); return;
            }
            lastPublishedKey_ = key; finish(QStringLiteral("published"));
        });
}

void Publication::colorsChanged(const QString &, const QDBusMessage &) { ++serial_; schedule(); }
void Publication::wallpaperChanged(const QString &, const QDBusMessage &) { ++serial_; schedule(); }
void Publication::systemChanged(const QString &json, const QDBusMessage &)
{
    const auto o = parse(json);
    const auto policy = o.value("enrolledUid").toString() + u':' + o.value("mode").toString();
    if (policy == machinePolicy_) return;
    machinePolicy_ = policy;
    ++serial_; schedule();
}
void Publication::ownerChanged(const QString &name, const QString &, const QString &next)
{
    if (name == loginName) return; // On-demand exit is normal, not a retry loop.
    ++serial_;
    if (!next.isEmpty()) schedule();
}
}
