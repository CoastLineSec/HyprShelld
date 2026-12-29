#include "secret_folder.h"
#include "file_preferences.h"
#include "secret_disk.h"
#include "secret_documents.h"
#include "secret_paths.h"
#include "secret_tpm.h"
#include "secret_volume.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QEvent>
#include <QSaveFile>
#include <QScopeGuard>
#include <QThread>
#include <QUuid>
#include <QtConcurrentRun>

namespace HyprShelld {
namespace {
QString location()
{
    const auto data = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    return data.startsWith('/') ? data + "/hyprshelld/secret-folder" : QString{};
}

bool privateDirectory(const QString &dir)
{
    struct stat st{};
    return !dir.isEmpty() && QFileInfo(dir).canonicalFilePath() == dir
        && !::lstat(QFile::encodeName(dir).constData(), &st) && S_ISDIR(st.st_mode)
        && st.st_uid == ::geteuid() && !(st.st_mode & 0077);
}

bool rememberMount(const QString &path)
{
    if (path.isEmpty() || SecretPaths::mountRecord().isEmpty())
        return false;
    const auto data = path.toUtf8();
    QSaveFile file(SecretPaths::mountRecord());
    file.setDirectWriteFallback(false);
    return file.open(QFile::WriteOnly) && file.setPermissions(QFile::ReadOwner | QFile::WriteOwner)
        && file.write(data) == data.size() && file.commit();
}

bool publish(const QString &source, const QString &target)
{
    const auto dir = QFile::encodeName(location());
    const int fd = ::open(dir.constData(), O_DIRECTORY | O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0)
        return false;
    const auto guard = qScopeGuard([fd] { ::close(fd); });
    return ::renameat2(fd, QFile::encodeName(source).constData(), fd, QFile::encodeName(target).constData(),
                       RENAME_NOREPLACE) == 0 && !::fsync(fd);
}

void forgetMount()
{
    const auto record = SecretPaths::mountRecord();
    if (!record.isEmpty())
        QFile::remove(record);
}

void wipe(QByteArray &data)
{
    if (!data.isEmpty())
        explicit_bzero(data.data(), data.size());
    data.clear();
}
}

SecretFolder::SecretFolder(FilePreferences *preferences, QObject *parent, DocumentScope scope)
    : QObject(parent), preferences_(preferences), scope_(std::move(scope))
{
    activity_.start();
    timer_.setInterval(3000);
    connect(&timer_, &QTimer::timeout, this, &SecretFolder::tick);
    const auto update = [this] {
        const bool enabled = preferences_->values().value("secretEnabled").toBool();
        if (enabled == enabled_)
            return;
        enabled_ = enabled;
        if (!enabled)
            lock();
        else
            refresh();
    };
    connect(preferences_, &FilePreferences::changed, this, update);
    QCoreApplication::instance()->installEventFilter(this);
    auto bus = QDBusConnection::systemBus();
    for (const auto *signal : {"PrepareForSleep", "PrepareForShutdown"})
        bus.connect("org.freedesktop.login1", "/org/freedesktop/login1",
            "org.freedesktop.login1.Manager", signal, this, SLOT(preparing(bool)));
    update();
    if (!enabled_ && !SecretPaths::activeMount().isEmpty())
        start({"lock"});
}

SecretFolder::~SecretFolder()
{
    forgetRecovery();
    job_.waitForFinished();
    if (active() || busy_ || !SecretPaths::activeMount().isEmpty())
        shutdown();
}

bool SecretFolder::shutdown()
{
    const auto dir = location();
    if (dir.isEmpty() || !QFileInfo::exists(dir))
        return SecretPaths::activeMount().isEmpty();
    if (!privateDirectory(dir) || (!SecretPaths::activeMount().isEmpty()
        && !QFileInfo::exists(dir + "/documents.luks")))
        return false;
    for (const auto *name : {"/setup.luks", "/documents.luks"}) {
        const auto path = dir + name;
        if (QFileInfo::exists(path) && SecretDisk::close(path).state != "locked")
            return false;
    }
    forgetMount();
    return true;
}

bool SecretFolder::eventFilter(QObject *, QEvent *event)
{
    if (event->spontaneous() && (event->type() == QEvent::KeyPress || event->type() == QEvent::MouseButtonPress
        || event->type() == QEvent::MouseMove || event->type() == QEvent::Wheel || event->type() == QEvent::TouchBegin))
        activity_.restart();
    return false;
}

void SecretFolder::preparing(bool starting)
{
    if (starting)
        lock();
}

void SecretFolder::setDesktopVisible(bool visible)
{
    visible_ = visible;
    if (!visible)
        lock();
}

void SecretFolder::tick()
{
    if (state() == "pending" || (active() && activity_.hasExpired(preferences_->values()["secretIdle"].toInt() * 60000)))
        lock();
}

void SecretFolder::fail(const QString &message)
{
    view_.error = message;
    emit changed();
}

void SecretFolder::lock()
{
    forgetRecovery();
    emit clearSensitiveFields();
    if (!active() && !busy_)
        return;
    locking_ = true;
    view_.items.clear();
    if (!busy_)
        start({"lock"});
    else
        emit changed();
}

void SecretFolder::refresh()
{
    if (!busy_ && enabled_ && !locking_)
        start({"refresh"});
}

QString SecretFolder::generateRecovery()
{
    forgetRecovery();
    if (!enabled_ || busy_ || !visible_ || state() != "absent" || !available())
        return {};
    recovery_ = SecretVolume::recoveryKey().toLatin1();
    return QString::fromLatin1(recovery_);
}

void SecretFolder::forgetRecovery() { wipe(recovery_); }

void SecretFolder::create(const QString &password, const QString &recovery, bool hardware)
{
    if (recovery_.isEmpty() || recovery.toUtf8() != recovery_ || !SecretVolume::validPassword(password)) {
        fail(tr("Check your recovery key and enter a password of at least 12 characters."));
        return;
    }
    auto verified = std::exchange(recovery_, {});
    start({"create", password.toUtf8(), std::move(verified), hardware});
}

void SecretFolder::unlock(const QString &password, bool recovery) { start({"unlock", password.toUtf8(), {}, recovery}); }
void SecretFolder::changePassword(const QString &password, const QString &replacement, bool recovery)
{
    start({"change", password.toUtf8(), replacement.toUtf8(), recovery});
}

void SecretFolder::removeVault(const QString &password, bool recovery, const QString &confirmation)
{
    if (confirmation != "DELETE") {
        fail(tr("Type DELETE to confirm permanent removal."));
        return;
    }
    start({"remove", password.toUtf8(), {}, recovery});
}

void SecretFolder::backup(const QUrl &destination) { start({"backup", {}, {}, false, destination}); }
void SecretFolder::restoreBackup(const QUrl &source, const QString &recovery)
{
    start({"restore", recovery.toUtf8(), {}, false, source});
}
void SecretFolder::importFile(const QUrl &source) { start({"import", {}, {}, false, source}); }
void SecretFolder::exportFile(const QString &name, const QUrl &destination)
{
    start({"export", {}, {}, false, destination, name});
}
void SecretFolder::removeFile(const QString &name, const QString &version)
{
    start({"delete", {}, {}, false, {}, name, version});
}
void SecretFolder::openFile(const QString &name) { start({"open", {}, {}, false, {}, name}); }

void SecretFolder::start(Request request)
{
    if (busy_)
        return;
    const auto op = request.op;
    const bool control = op == "lock" || op == "refresh";
    if (!control) {
        const bool setup = op == "create" || op == "restore";
        const bool locked = op == "unlock" || op == "backup" || op == "remove" || op == "change";
        if (!enabled_ || !visible_ || state() != (setup ? "absent" : locked ? "locked" : "open")
            || (op == "create" && (!available() || (request.option && !tpmAvailable())))) {
            fail(tr("Secret Folder is unavailable. Check the session and refresh."));
            return;
        }
    }
    busy_ = true;
    view_.error.clear();
    emit changed();
    const auto name = request.name;
    const auto finish = [this, op] {
        view_ = job_.result();
        busy_ = false;
        if (op == "lock")
            locking_ = false;
        if (locking_ && op != "lock") {
            start({"lock"});
            return;
        }
        if (active()) {
            timer_.start();
            if (op == "unlock")
                activity_.restart();
        } else {
            timer_.stop();
        }
        emit changed();
        if (view_.error.isEmpty())
            emit completed(op);
    };
    connect(&job_, &QFutureWatcher<View>::finished, this, [this, op, name, finish] {
        // A lock requested while validating the file takes priority. Keep
        // the mount busy until the asynchronous viewer handoff completes.
        auto view = job_.result();
        if (op != "open" || locking_ || view.state != "open" || !view.error.isEmpty()) {
            finish();
            return;
        }
        connect(&job_, &QFutureWatcher<View>::finished, this, finish, Qt::SingleShotConnection);
        job_.setFuture(QtConcurrent::run([view, name, scope = scope_]() mutable {
            if (!scope.launch(QDir(view.mount).filePath(name)))
                view.error = tr("No application could open this document.");
            return view;
        }));
    }, Qt::SingleShotConnection);
    job_.setFuture(QtConcurrent::run(&SecretFolder::run, view_, std::move(request)));
}

SecretFolder::View SecretFolder::run(View view, Request request)
{
    const auto dir = location();
    const auto image = dir + "/documents.luks";
    const auto setup = dir + "/setup.luks";
    const auto op = request.op;
    const auto erase = qScopeGuard([&] { wipe(request.password); wipe(request.other); });
    auto fail = [&](const QString &error) {
        view.error = error;
        return view;
    };
    const auto pending = [&] {
        view.state = "pending";
        view.mount.clear();
        view.items.clear();
        return fail(tr("Lock pending. Close open documents. Files will retry automatically."));
    };
    const auto unavailable = tr("Check the storage service, folder permissions and available space.");
    if (dir.isEmpty())
        return fail(unavailable);

    if (op == "lock" || (op == "refresh" && view.state != "open")) {
        if (op == "refresh") {
            view.available = SecretDisk::available() && !SecretPaths::mountRecord().isEmpty();
            view.tpm = view.available && SecretTpm::available();
        }
        view.mount.clear();
        view.items.clear();
        view.hardware = false;
        if (!QFileInfo::exists(dir)) {
            if (!SecretPaths::activeMount().isEmpty())
                return pending();
            view.state = "absent";
            return view;
        }
        if (!privateDirectory(dir) || (op == "refresh" && !view.available)) {
            if (!SecretPaths::activeMount().isEmpty() || view.state == "pending" || view.state == "open")
                return pending();
            view.state = "unavailable";
            return fail(unavailable);
        }
        if (!shutdown()) {
            if (op == "refresh" && view.state != "pending" && SecretPaths::activeMount().isEmpty()
                && QFileInfo::exists(image) && !SecretVolume::inspect(image).ok()) {
                view.state = "unavailable";
                return fail(tr("Cannot verify the encrypted container. Check permissions and your backup."));
            }
            return pending();
        }
        for (const QString stage : {"setup.luks", "restore.luks"}) {
            // Never resume formatting or publish an unverified image after interruption.
            if (QFileInfo::exists(dir + '/' + stage) &&
                !publish(stage, "interrupted-" + QUuid::createUuid().toString(QUuid::WithoutBraces) + ".luks"))
                return fail(unavailable);
        }
        if (!QFileInfo::exists(image)) {
            view.state = "absent";
            return view;
        }
        const auto info = SecretVolume::inspect(image);
        view.state = info.ok() ? "locked" : "unavailable";
        view.hardware = info.hardware;
        return info.ok() ? view : fail(info.error);
    }

    if (op == "create" || op == "restore") {
        if (!QDir().mkpath(dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner)
            || !privateDirectory(dir) || QFileInfo::exists(image))
            return fail(unavailable);
        const bool create = op == "create";
        const auto stage = create ? setup : dir + "/restore.luks";
        if (QFileInfo::exists(stage) || QFileInfo(stage).isSymLink())
            return fail(tr("An unfinished setup exists. Refresh before trying again."));
        if (create) {
            auto prepared = SecretVolume::create(stage, request.password, request.other, request.option);
            if (!prepared.ok()) {
                QFile::remove(stage);
                return fail(prepared.error);
            }
            const auto opened = SecretDisk::open(stage, prepared.key, true);
            wipe(prepared.key);
            if (opened.state == "pending")
                return pending();
            if (opened.state != "open") {
                QFile::remove(stage);
                return fail(opened.error);
            }
            if (SecretDisk::close(stage).state != "locked")
                return pending();
            view.hardware = request.option;
        } else {
            const auto error = SecretDocuments::stageBackup(request.url, stage);
            if (!error.isEmpty())
                return fail(error);
            auto auth = SecretVolume::unlock(stage, request.password, true);
            wipe(auth.key);
            if (!auth.ok()) {
                QFile::remove(stage);
                return fail(auth.error);
            }
            view.hardware = auth.hardware;
        }
        if (!publish(create ? "setup.luks" : "restore.luks", "documents.luks"))
            return fail(unavailable);
        view.state = "locked";
        return view;
    }

    if (!privateDirectory(dir))
        return fail(unavailable);
    const auto inspection = SecretDisk::inspect(image);
    if (view.state == "locked") {
        if (inspection.state != "locked")
            return pending();
        if (op == "backup")
            return fail(SecretDocuments::backup(image, request.url));
        if (op == "change")
            return fail(SecretVolume::changePassword(image, request.password, request.other, request.option).error);
        auto result = SecretVolume::unlock(image, request.password, request.option);
        if (!result.ok())
            return fail(result.error);
        if (op == "remove") {
            wipe(result.key);
            if (!QFile::remove(image))
                return fail(unavailable);
            view.state = "absent";
            view.hardware = false;
            return view;
        }
        const auto opened = SecretDisk::open(image, result.key, false);
        wipe(result.key);
        if (opened.state == "pending")
            return pending();
        if (opened.state != "open")
            return fail(opened.error);
        if (!rememberMount(opened.mount)) {
            if (SecretDisk::close(image).state != "locked")
                return pending();
            return fail(unavailable);
        }
        view.mount = opened.mount;
        view.state = "open";
    } else if (inspection.state != "open" || inspection.mount != view.mount || SecretPaths::activeMount() != view.mount) {
        return pending();
    }

    if (op == "import") {
        view.error = SecretDocuments::importFile(view.mount, request.url, [&](qint64 bytes) {
            return SecretDisk::ensureSpace(image, view.mount, bytes);
        });
        if (!view.error.isEmpty()) {
            const auto check = SecretDisk::inspect(image);
            if (check.state != "open" || check.mount != view.mount || SecretPaths::activeMount() != view.mount)
                return pending();
        }
    } else if (op == "export")
        view.error = SecretDocuments::exportFile(view.mount, request.name, request.url);
    else if (op == "delete")
        view.error = SecretDocuments::remove(view.mount, request.name, request.version);
    else if (op == "open" && !SecretDocuments::canOpen(view.mount, request.name))
        return fail(tr("This item cannot be opened directly. Export a copy if needed."));
    auto documents = SecretDocuments::list(view.mount);
    view.items = documents.items;
    if (view.error.isEmpty())
        view.error = documents.error;
    return view;
}
} // namespace HyprShelld
