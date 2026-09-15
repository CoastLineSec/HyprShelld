#include "system_store.h"
#include "profile.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <QUuid>
#include <limits>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace HyprShelld::Login {
namespace {
constexpr qsizetype maximumState = 512 * 1024;
constexpr qsizetype maximumAsset = 8 * 1024 * 1024;
constexpr qsizetype maximumAssetTotal = 64 * 1024 * 1024;
SystemResult fail(const char *name) { return {QString::fromLatin1(name)}; }
bool decimal(const QString &value) {
    if (value.isEmpty() || value.size() > 20 || (value.size() > 1 && value.startsWith(u'0'))) return false;
    for (const auto c : value) if (c < u'0' || c > u'9') return false;
    bool ok = false;
    value.toULongLong(&ok);
    return ok;
}
bool syncDirectory(const QString &path) {
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_CLOEXEC | O_DIRECTORY | O_NOFOLLOW);
    if (fd < 0) return false;
    const bool ok = ::fsync(fd) == 0;
    ::close(fd);
    return ok;
}
QByteArray readBounded(const QString &path, qsizetype maximum) {
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) return {};
    QFile file;
    if (!file.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) { ::close(fd); return {}; }
    struct stat st{};
    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 0 || st.st_size > maximum) return {};
    return file.read(maximum + 1);
}
}

SystemStore::SystemStore(SystemPaths paths, uint owner) : paths_(std::move(paths)), fileOwner_(owner) {}

bool SystemStore::trustedDirectory(const QString &path) const {
    struct stat st{};
    return ::lstat(QFile::encodeName(path).constData(), &st) == 0 && S_ISDIR(st.st_mode)
        && st.st_uid == fileOwner_ && !(st.st_mode & 0022);
}
bool SystemStore::trustedFile(const QString &path) const {
    struct stat st{};
    return ::lstat(QFile::encodeName(path).constData(), &st) == 0 && S_ISREG(st.st_mode)
        && st.st_uid == fileOwner_ && !(st.st_mode & 0022);
}
bool SystemStore::writeFile(const QString &path, const QByteArray &bytes, bool privateFile) const {
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly)) return false;
    if (!file.setPermissions(privateFile ? QFile::ReadOwner | QFile::WriteOwner
        : QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup | QFile::ReadOther)) return false;
    if (file.write(bytes) != bytes.size() || !file.flush() || ::fsync(file.handle()) != 0 || !file.commit()) return false;
    return syncDirectory(QFileInfo(path).absolutePath());
}

SystemStore::Alias SystemStore::alias() const {
    struct stat st{};
    const auto path = QFile::encodeName(paths_.displayManagerAlias);
    if (::lstat(path.constData(), &st) < 0) return {errno == ENOENT, false, {}};
    if (!S_ISLNK(st.st_mode) || st.st_uid != fileOwner_) return {};
    QByteArray bytes(4097, '\0');
    const auto size = ::readlink(path.constData(), bytes.data(), 4096);
    if (size <= 0 || size >= 4096) return {};
    bytes.resize(size);
    const auto target = QString::fromUtf8(bytes);
    if (target.toUtf8() != bytes) return {};
    return {true, true, target};
}
SystemStore::Alias SystemStore::priorAlias() const {
    return {true, state_.value(QStringLiteral("priorPresent")).toBool(), state_.value(QStringLiteral("priorTarget")).toString()};
}
bool SystemStore::aliasMatches(const Alias &a, const Alias &b) const {
    return a.valid && b.valid && a.present == b.present && (!a.present || a.target == b.target);
}
bool SystemStore::writeAlias(const Alias &value) {
    const auto destination = QFile::encodeName(paths_.displayManagerAlias);
    if (!value.present) {
        if (::unlink(destination.constData()) != 0 && errno != ENOENT) return false;
        return syncDirectory(QFileInfo(paths_.displayManagerAlias).absolutePath());
    }
    const QString temporary = paths_.displayManagerAlias + QStringLiteral(".hyprshelld-") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    const auto temp = QFile::encodeName(temporary);
    if (::symlink(QFile::encodeName(value.target).constData(), temp.constData()) != 0) return false;
    if (::rename(temp.constData(), destination.constData()) != 0) { ::unlink(temp.constData()); return false; }
    return syncDirectory(QFileInfo(paths_.displayManagerAlias).absolutePath());
}

QString SystemStore::revision() const { return state_.value(QStringLiteral("revision")).toString(); }
SystemResult SystemStore::checkRevision(const QString &expected) const {
    if (!available_) return fail("Unavailable");
    if (!decimal(expected)) return fail("InvalidArgument");
    if (expected != revision()) return fail("Conflict");
    if (expected.toULongLong() == std::numeric_limits<qulonglong>::max()) return fail("Storage");
    return {};
}
bool SystemStore::persist(QJsonObject next) {
    next.insert(QStringLiteral("revision"), QString::number(revision().toULongLong() + 1));
    if (!writeFile(paths_.stateDirectory + QStringLiteral("/state.json"), QJsonDocument(next).toJson(QJsonDocument::Compact), true)) {
        available_ = false;
        return false;
    }
    state_ = std::move(next);
    return true;
}

SystemResult SystemStore::load() {
    available_ = false;
    // The containing installation creates these directories, never a caller.
    if (!trustedDirectory(paths_.stateDirectory) || !trustedDirectory(QFileInfo(paths_.displayManagerAlias).absolutePath())) return fail("Storage");
    const QString statePath = paths_.stateDirectory + QStringLiteral("/state.json");
    state_ = {{QStringLiteral("version"), 1}, {QStringLiteral("revision"), QStringLiteral("0")},
        {QStringLiteral("enrolledUid"), QString()}, {QStringLiteral("mode"), QStringLiteral("off")},
        {QStringLiteral("publicationSerial"), QStringLiteral("0")}, {QStringLiteral("profileJson"), QString()},
        {QStringLiteral("publishedAt"), QString()}, {QStringLiteral("profileDirectory"), QString()},
        {QStringLiteral("activation"), QStringLiteral("none")}, {QStringLiteral("priorPresent"), false},
        {QStringLiteral("priorTarget"), QString()}};
    if (QFileInfo::exists(statePath) || QFileInfo(statePath).isSymLink()) {
        if (!trustedFile(statePath)) return fail("Storage");
        const auto parsed = QJsonDocument::fromJson(readBounded(statePath, maximumState));
        if (!parsed.isObject()) return fail("Storage");
        const auto object = parsed.object();
        if (object.keys() != state_.keys() || object.value(QStringLiteral("version")) != 1
            || !decimal(object.value(QStringLiteral("revision")).toString())
            || !decimal(object.value(QStringLiteral("publicationSerial")).toString())) return fail("Storage");
        for (const auto &key : {QStringLiteral("enrolledUid"), QStringLiteral("mode"), QStringLiteral("profileJson"),
                 QStringLiteral("profileDirectory"), QStringLiteral("publishedAt"), QStringLiteral("activation"), QStringLiteral("priorTarget")})
            if (!object.value(key).isString()) return fail("Storage");
        const auto owner = object.value(QStringLiteral("enrolledUid")).toString();
        const auto mode = object.value(QStringLiteral("mode")).toString();
        const auto activation = object.value(QStringLiteral("activation")).toString();
        if ((!owner.isEmpty() && (!decimal(owner) || owner.toULongLong() > std::numeric_limits<uint>::max()))
            || (owner.isEmpty() ? mode != QStringLiteral("off") : mode != QStringLiteral("automatic") && mode != QStringLiteral("manual"))
            || !QStringList{QStringLiteral("none"), QStringLiteral("enabling"), QStringLiteral("enabled"), QStringLiteral("restoring")}.contains(activation)
            || !object.value(QStringLiteral("priorPresent")).isBool()
            || !object.value(QStringLiteral("priorTarget")).isString()) return fail("Storage");
        const auto priorTarget = object.value(QStringLiteral("priorTarget")).toString();
        if (priorTarget.toUtf8().size() >= 4096 || priorTarget.contains(QChar::Null)
            || (object.value(QStringLiteral("priorPresent")).toBool() ? priorTarget.isEmpty() : !priorTarget.isEmpty())) return fail("Storage");
        const QString directory = object.value(QStringLiteral("profileDirectory")).toString();
        if (!directory.isEmpty() && directory != QStringLiteral("profile-") + object.value(QStringLiteral("publicationSerial")).toString()) return fail("Storage");
        const auto profile = object.value(QStringLiteral("profileJson")).toString();
        QString error;
        if ((!profile.isEmpty() && !decodeProfile(profile.toUtf8(), error)) || profile.isEmpty() != directory.isEmpty()) return fail("Storage");
        state_ = object;
    }
    const auto directory = state_.value(QStringLiteral("profileDirectory")).toString();
    if (!directory.isEmpty()) {
        const auto full = paths_.stateDirectory + u'/' + directory;
        if (!trustedDirectory(full) || !trustedFile(full + QStringLiteral("/profile.json"))
            || readBounded(full + QStringLiteral("/profile.json"), maximumState)
                != state_.value(QStringLiteral("profileJson")).toString().toUtf8()) return fail("Storage");
        QString error;
        const auto profile = decodeProfile(state_.value(QStringLiteral("profileJson")).toString().toUtf8(), error);
        if (!profile) return fail("Storage");
        for (const auto &digest : profile->assetDigests) {
            const auto file = full + u'/' + digest + QStringLiteral(".png");
            if (!trustedFile(file) || QCryptographicHash::hash(readBounded(file, maximumAsset), QCryptographicHash::Sha256).toHex() != digest.toLatin1()) return fail("Storage");
        }
        const auto published = paths_.stateDirectory + QStringLiteral("/published");
        const auto temporary = paths_.stateDirectory + QStringLiteral("/.published-") + QUuid::createUuid().toString(QUuid::WithoutBraces);
        if (::symlink(QFile::encodeName(directory).constData(), QFile::encodeName(temporary).constData()) != 0) return fail("Storage");
        if (::rename(QFile::encodeName(temporary).constData(), QFile::encodeName(published).constData()) != 0 || !syncDirectory(paths_.stateDirectory)) {
            QFile::remove(temporary); return fail("Storage");
        }
    }
    available_ = true;
    return finishActivation();
}

QJsonObject SystemStore::snapshot(qint64 caller) const {
    const auto current = alias();
    const bool enabled = aliasMatches(current, {true, true, paths_.loginUnit});
    const auto activation = state_.value(QStringLiteral("activation")).toString();
    const bool managed = activation != QStringLiteral("none");
    const bool conflict = !available_ || !current.valid || (managed && !enabled);
    QJsonObject object{{QStringLiteral("version"), 1}, {QStringLiteral("revision"), revision()},
        {QStringLiteral("enrolledUid"), state_.value(QStringLiteral("enrolledUid"))},
        {QStringLiteral("mode"), state_.value(QStringLiteral("mode"))},
        {QStringLiteral("enabled"), enabled}, {QStringLiteral("restoreAvailable"), managed && enabled && available_},
        {QStringLiteral("activationState"), conflict ? QStringLiteral("conflict") : enabled ? QStringLiteral("enabled") : QStringLiteral("disabled")},
        {QStringLiteral("published"), !state_.value(QStringLiteral("profileJson")).toString().isEmpty()},
        {QStringLiteral("profileJson"), state_.value(QStringLiteral("profileJson"))},
        {QStringLiteral("publicationSerial"), state_.value(QStringLiteral("publicationSerial"))},
        {QStringLiteral("publishedAt"), state_.value(QStringLiteral("publishedAt"))}};
    if (caller >= 0) object.insert(QStringLiteral("callerEnrolled"), QString::number(caller) == state_.value(QStringLiteral("enrolledUid")).toString());
    return object;
}

SystemResult SystemStore::enroll(uint caller, const QString &mode, const QString &expected) {
    if (const auto result = checkRevision(expected); !result) return result;
    if (mode != QStringLiteral("automatic") && mode != QStringLiteral("manual")) return fail("InvalidArgument");
    auto next = state_;
    next.insert(QStringLiteral("enrolledUid"), QString::number(caller));
    next.insert(QStringLiteral("mode"), mode);
    if (next == state_) return {};
    return persist(next) ? SystemResult{} : fail("Storage");
}
SystemResult SystemStore::revoke(const QString &expected) {
    if (const auto result = checkRevision(expected); !result) return result;
    if (state_.value(QStringLiteral("mode")) == QStringLiteral("off")) return {};
    auto next = state_;
    next.insert(QStringLiteral("enrolledUid"), QString());
    next.insert(QStringLiteral("mode"), QStringLiteral("off"));
    return persist(next) ? SystemResult{} : fail("Storage");
}

SystemResult SystemStore::validatePublication(uint caller, const QByteArray &bytes, const LoginAssets &assets,
                                             bool automatic, const QString &expected) const {
    if (const auto result = checkRevision(expected); !result) return result;
    if (state_.value(QStringLiteral("enrolledUid")).toString() != QString::number(caller)
        || (automatic && state_.value(QStringLiteral("mode")) != QStringLiteral("automatic"))) return fail("Denied");
    if (bytes.size() > maximumState || assets.size() > 66) return fail("InvalidArgument");
    QString error;
    auto profile = decodeProfile(bytes, error);
    if (!profile || !validateAssets(*profile, assets, error)) return fail("InvalidArgument");
    return {};
}
SystemResult SystemStore::publish(uint caller, const QByteArray &bytes, const LoginAssets &assets,
                                  bool automatic, const QString &expected, const Sanitizer &sanitize) {
    if (const auto result = validatePublication(caller, bytes, assets, automatic, expected); !result) return result;
    QString error;
    auto profile = decodeProfile(bytes, error);
    LoginAssets clean;
    qsizetype total = 0;
    for (const auto &asset : assets) {
        QByteArray output;
        if (!sanitize(asset, output) || output.isEmpty() || output.size() > maximumAsset) return fail("Unavailable");
        total += output.size();
        if (total > maximumAssetTotal) return fail("InvalidArgument");
        clean.push_back(std::move(output));
    }
    canonicalizeAssets(*profile, clean);
    const QByteArray canonical = encodeProfile(*profile);
    if (canonical == state_.value(QStringLiteral("profileJson")).toString().toUtf8()) return {};
    const auto serial = state_.value(QStringLiteral("publicationSerial")).toString().toULongLong();
    if (serial == std::numeric_limits<qulonglong>::max()) return fail("Storage");
    const auto name = QStringLiteral("profile-") + QString::number(serial + 1);
    const auto directory = paths_.stateDirectory + u'/' + name;
    // An interrupted, uncommitted publication may have left this next serial.
    // Only its protected fixed-name files are replaced; no caller paths enter it.
    if ((!QDir().mkdir(directory) && !QFileInfo::exists(directory)) || !trustedDirectory(directory)) return fail("Storage");
    for (const auto &file : QDir(directory).entryList(QDir::Files | QDir::NoDotAndDotDot)) {
        if (file != QStringLiteral("profile.json") && !(file.endsWith(QStringLiteral(".png")) && file.size() == 68)) return fail("Storage");
        if (!QFile::remove(directory + u'/' + file)) return fail("Storage");
    }
    QFile::setPermissions(directory, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner | QFile::ReadGroup | QFile::ExeGroup | QFile::ReadOther | QFile::ExeOther);
    for (qsizetype i = 0; i < clean.size(); ++i)
        if (!writeFile(directory + u'/' + profile->assetDigests[i] + QStringLiteral(".png"), clean[i])) return fail("Storage");
    if (!writeFile(directory + QStringLiteral("/profile.json"), canonical)) return fail("Storage");
    const QString temp = paths_.stateDirectory + QStringLiteral("/.published-") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (::symlink(QFile::encodeName(name).constData(), QFile::encodeName(temp).constData()) != 0) return fail("Storage");
    auto next = state_;
    next.insert(QStringLiteral("profileJson"), QString::fromUtf8(canonical));
    next.insert(QStringLiteral("profileDirectory"), name);
    next.insert(QStringLiteral("publicationSerial"), QString::number(serial + 1));
    next.insert(QStringLiteral("publishedAt"), QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    if (!persist(next)) { QFile::remove(temp); return fail("Storage"); }
    if (::rename(QFile::encodeName(temp).constData(), QFile::encodeName(paths_.stateDirectory + QStringLiteral("/published")).constData()) != 0
        || !syncDirectory(paths_.stateDirectory)) { available_ = false; return fail("Storage"); }
    collectProfiles();
    return {};
}

void SystemStore::collectProfiles() const {
    const auto serial = state_.value(QStringLiteral("publicationSerial")).toString().toULongLong();
    for (const auto &entry : QDir(paths_.stateDirectory).entryList({QStringLiteral("profile-*")}, QDir::Dirs | QDir::NoDotAndDotDot)) {
        const auto value = entry.mid(8);
        if (!decimal(value) || value.toULongLong() >= serial || serial - value.toULongLong() < 2) continue;
        const auto directory = paths_.stateDirectory + u'/' + entry;
        if (!trustedDirectory(directory)) continue;
        for (const auto &file : QDir(directory).entryList(QDir::Files | QDir::NoDotAndDotDot))
            if (file == QStringLiteral("profile.json") || (file.endsWith(QStringLiteral(".png")) && file.size() == 68)) QFile::remove(directory + u'/' + file);
        QDir().rmdir(directory);
    }
}

SystemResult SystemStore::finishActivation() {
    const auto phase = state_.value(QStringLiteral("activation")).toString();
    if (phase == QStringLiteral("none") || phase == QStringLiteral("enabled")) return {};
    const Alias owned{true, true, paths_.loginUnit};
    const auto current = alias();
    const auto prior = priorAlias();
    if (!aliasMatches(current, owned) && !aliasMatches(current, prior)) return fail("Conflict");
    const bool restoring = phase == QStringLiteral("restoring");
    const auto target = restoring ? prior : owned;
    if (!aliasMatches(current, target) && !writeAlias(target)) return fail("Storage");
    auto next = state_;
    next.insert(QStringLiteral("activation"), restoring ? QStringLiteral("none") : QStringLiteral("enabled"));
    if (restoring) {
        next.insert(QStringLiteral("priorPresent"), false);
        next.insert(QStringLiteral("priorTarget"), QString());
    }
    return persist(next) ? SystemResult{} : fail("Storage");
}
SystemResult SystemStore::enable(const QString &expected) {
    if (const auto result = checkRevision(expected); !result) return result;
    if (state_.value(QStringLiteral("activation")) == QStringLiteral("enabled"))
        return aliasMatches(alias(), {true, true, paths_.loginUnit}) ? SystemResult{} : fail("Conflict");
    if (state_.value(QStringLiteral("activation")) != QStringLiteral("none")) return fail("Conflict");
    if (expected.toULongLong() >= std::numeric_limits<qulonglong>::max() - 1) return fail("Storage");
    if (!trustedFile(paths_.loginUnit)) return fail("Unavailable");
    for (const auto &file : paths_.requiredFiles) if (!trustedFile(file)) return fail("Unavailable");
    for (const auto &file : paths_.requiredExecutables)
        if (!trustedFile(file) || !QFileInfo(file).isExecutable()) return fail("Unavailable");
    const auto current = alias();
    if (!current.valid || aliasMatches(current, {true, true, paths_.loginUnit})) return fail("Conflict");
    auto next = state_;
    next.insert(QStringLiteral("activation"), QStringLiteral("enabling"));
    next.insert(QStringLiteral("priorPresent"), current.present);
    next.insert(QStringLiteral("priorTarget"), current.target);
    if (!persist(next)) return fail("Storage");
    return finishActivation();
}
SystemResult SystemStore::restore(const QString &expected) {
    if (const auto result = checkRevision(expected); !result) return result;
    if (state_.value(QStringLiteral("activation")) == QStringLiteral("none")) return {};
    if (expected.toULongLong() >= std::numeric_limits<qulonglong>::max() - 1) return fail("Storage");
    if (!aliasMatches(alias(), {true, true, paths_.loginUnit})) return fail("Conflict");
    auto next = state_;
    next.insert(QStringLiteral("activation"), QStringLiteral("restoring"));
    if (!persist(next)) return fail("Storage");
    return finishActivation();
}

} // namespace HyprShelld::Login
