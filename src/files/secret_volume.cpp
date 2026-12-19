#include "secret_volume.h"
#include "secret_tpm.h"
#include "local_filesystem.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QObject>
#include <QScopeGuard>
#include <libcryptsetup.h>
#include <fcntl.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <unistd.h>

namespace HyprShelld::SecretVolume {
namespace {
constexpr qint64 MiB = 1024 * 1024;
constexpr int Recovery = 1;
constexpr auto Type = "hyprshelld-secret-folder";
Result failed(const char *message) { return {QObject::tr(message), {}, false}; }
Result invalid() { return failed("Cannot verify this Secret Folder. Check its permissions or use a backup."); }
Result unavailable() { return failed("This TPM could not unlock the folder. Use your recovery key."); }

QByteArray randomBytes()
{
    QByteArray data(32, Qt::Uninitialized);
    return ::getrandom(data.data(), data.size(), 0) == data.size() ? data : QByteArray{};
}

struct Image {
    int fd = -1;
    crypt_device *device = nullptr;
    QByteArray factor;
    int primary = 0;

    ~Image()
    {
        if (device)
            crypt_free(device);
        if (fd >= 0)
            ::close(fd);
    }

    bool open(const QString &path, bool create = false)
    {
        const QFileInfo info(path);
        if (!info.isAbsolute() || info.absoluteDir().canonicalPath() != info.absolutePath())
            return false;
        fd = ::open(QFile::encodeName(path).constData(),
                    O_CLOEXEC | O_RDWR | O_NOFOLLOW | O_NONBLOCK | (create ? O_CREAT | O_EXCL : 0), 0600);
        struct stat st{};
        if (fd < 0 || ::fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_nlink != 1 || st.st_uid != ::geteuid()
            || (st.st_mode & 0777) != 0600 || !localFilesystem(fd)
            || (!create && (st.st_size < 64 * MiB || st.st_size > 65536 * MiB)))
            return false;
        const auto file = QByteArray("/proc/self/fd/") + QByteArray::number(fd);
        if (crypt_init(&device, file.constData()) < 0)
            return false;
        crypt_set_log_callback(device, [](int, const char *, void *) {}, nullptr);
        return true;
    }

    bool load(const QString &path)
    {
        if (!open(path) || crypt_load(device, CRYPT_LUKS2, nullptr) < 0
            || QByteArray(crypt_get_label(device)) != "HyprSecret")
            return false;
        const char *metadata = nullptr;
        if (crypt_token_json_get(device, 0, &metadata) != 0 || !metadata)
            return false;
        const auto token = QJsonDocument::fromJson(metadata).object();
        if (token.value("type") != Type || token.value("version").toInt() != 1
            || !token.value("tpm").isBool() || !token.value("sealed").isString())
            return false;
        factor = QByteArray::fromBase64(token.value("sealed").toString().toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
        if (factor.isEmpty() == token.value("tpm").toBool())
            return false;
        const auto active = [&](int id) { return crypt_keyslot_status(device, id) == CRYPT_SLOT_ACTIVE; };
        primary = active(0) ? 0 : 2;
        return active(Recovery) && active(primary);
    }

    bool policy()
    {
        const auto *defaults = crypt_get_pbkdf_type_params(CRYPT_KDF_ARGON2ID);
        if (!defaults)
            return false;
        auto params = *defaults;
        params.max_memory_kb = 256 * 1024;
        params.time_ms = 1000;
        return crypt_set_pbkdf_type(device, &params) == 0;
    }

    QByteArray bind(const QByteArray &password) const
    {
        if (factor.isEmpty())
            return password;
        auto bytes = SecretTpm::unseal(factor);
        if (bytes.size() != 32)
            return {};
        auto result = password + '\0' + bytes;
        explicit_bzero(bytes.data(), bytes.size());
        return result;
    }

    bool verify(int slot, const QByteArray &key)
    {
        return !key.isEmpty() && crypt_activate_by_passphrase(device, nullptr, slot, key.constData(), key.size(), 0) == slot;
    }
};

bool valid(const QByteArray &text)
{
    return text.size() <= 1024 && text.isValidUtf8() && validPassword(QString::fromUtf8(text));
}
}

bool validPassword(const QString &text)
{
    return text.size() >= 12 && text.toUtf8().size() <= 1024 && !text.trimmed().isEmpty()
        && !text.contains(QChar::Null) && text.isValidUtf16();
}

QString recoveryKey()
{
    const auto bytes = randomBytes().toHex().toUpper();
    QStringList groups;
    for (int i = 0; i < bytes.size(); i += 8)
        groups.append(QString::fromLatin1(bytes.mid(i, 8)));
    return groups.join('-');
}

Result create(const QString &path, int sizeMiB, const QByteArray &password, const QByteArray &recovery, bool hardware)
{
    if (sizeMiB < 64 || sizeMiB > 65536 || !valid(password) || recovery.size() != 71 || password == recovery)
        return failed("Check the size, password and recovery key.");
    Image image;
    if (hardware) {
        auto secret = randomBytes();
        if (secret.isEmpty())
            return unavailable();
        image.factor = SecretTpm::seal(secret);
        const bool verified = !image.factor.isEmpty() && SecretTpm::unseal(image.factor) == secret;
        explicit_bzero(secret.data(), secret.size());
        if (!verified)
            return unavailable();
    }
    auto key = image.bind(password);
    if (key.isEmpty())
        return unavailable();
    if (!image.open(path, true))
        return invalid();
    // Reserve the full space so an ordinary write cannot exhaust a sparse backing file.
    if (::posix_fallocate(image.fd, 0, qint64(sizeMiB) * MiB))
        return failed("Cannot reserve space for the encrypted folder. Check available storage.");
    crypt_params_luks2 params{};
    params.label = "HyprSecret";
    params.sector_size = 512;
    const auto token = QJsonDocument(QJsonObject{{"type", Type}, {"keyslots", QJsonArray{}}, {"version", 1},
        {"tpm", hardware}, {"sealed", QString::fromLatin1(image.factor.toBase64())}}).toJson(QJsonDocument::Compact);
    if (crypt_format(image.device, CRYPT_LUKS2, "aes", "xts-plain64", nullptr, nullptr, 64, &params) < 0
        || !image.policy()
        || crypt_keyslot_add_by_volume_key(image.device, 0, nullptr, 0, key.constData(), key.size()) != 0
        || crypt_keyslot_add_by_volume_key(image.device, Recovery, nullptr, 0, recovery.constData(), recovery.size()) != Recovery
        || crypt_token_json_set(image.device, 0, token.constData()) != 0 || ::fsync(image.fd)
        || !image.verify(Recovery, recovery) || !image.verify(0, key))
        return failed("Could not initialize and verify both LUKS2 keys.");
    return {{}, key, hardware};
}

Result inspect(const QString &path)
{
    Image image;
    if (!image.load(path))
        return invalid();
    return {{}, {}, !image.factor.isEmpty()};
}

Result unlock(const QString &path, const QByteArray &password, bool recovery)
{
    Image image;
    if (password.isEmpty() || password.size() > 1024 || !image.load(path))
        return invalid();
    auto key = recovery ? password : image.bind(password);
    if (key.isEmpty())
        return unavailable();
    if (!image.verify(recovery ? Recovery : image.primary, key))
        return failed("Unlock failed. Check the password or recovery key.");
    return {{}, key, !image.factor.isEmpty()};
}

Result changePassword(const QString &path, const QByteArray &current, const QByteArray &replacement, bool recovery)
{
    if (!valid(replacement) || replacement == current)
        return failed("Choose a different password of at least 12 characters.");
    Image image;
    if (!image.load(path))
        return invalid();
    const auto old = recovery ? current : image.bind(current);
    if (!image.verify(recovery ? Recovery : image.primary, old))
        return failed("Check the current password or recovery key.");
    if (replacement.size() == 71 && image.verify(Recovery, replacement))
        return failed("Choose a password different from your recovery key.");
    auto key = image.bind(replacement);
    if (key.isEmpty())
        return unavailable();
    // Confirm the new slot before removing its predecessor. The independent
    // recovery slot stays usable even if this process is interrupted.
    const int target = image.primary == 0 ? 2 : 0;
    if (crypt_keyslot_status(image.device, target) == CRYPT_SLOT_ACTIVE) {
        // Both password slots survived a previous interruption. Only the
        // verified recovery credential may resolve which one to retire.
        if (!recovery || crypt_keyslot_destroy(image.device, target) < 0)
            return failed("A password change was interrupted. Use your recovery key to set a new password.");
    }
    if (!image.policy() || crypt_keyslot_status(image.device, target) != CRYPT_SLOT_INACTIVE
        || crypt_keyslot_add_by_passphrase(image.device, target, old.constData(), old.size(), key.constData(), key.size()) != target
        || !image.verify(target, key) || crypt_keyslot_destroy(image.device, image.primary) < 0 || ::fsync(image.fd))
        return failed("Password change could not be confirmed. Keep your recovery key and check both passwords.");
    return {{}, {}, !image.factor.isEmpty()};
}
} // namespace HyprShelld::SecretVolume
