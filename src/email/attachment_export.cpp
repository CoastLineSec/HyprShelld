#include "attachment_export.h"
#include "draft_message.h"
#include "email_attachment.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QScopeGuard>
#include <QSet>
#include <QUuid>

#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

namespace HyprShelld {
namespace {

using namespace Qt::StringLiterals;
using namespace EmailAttachment;

struct Entry {
    QString name;
    QByteArray data;
    struct stat original{};
    bool numbered = false;
};

bool sameFile(const struct stat &a, const struct stat &b)
{
    return a.st_dev == b.st_dev && a.st_ino == b.st_ino;
}

bool unchanged(int dir, const QByteArray &name, const struct stat &original, bool exchanged = false)
{
    struct stat current{};
    if (::fstatat(dir, name.constData(), &current, AT_SYMLINK_NOFOLLOW) != 0)
        return errno == ENOENT && !original.st_mode;
    // Exchanging names changes ctime. Identity, size and mtime must still match.
    return sameFile(original, current) && original.st_size == current.st_size
        && original.st_mtim.tv_sec == current.st_mtim.tv_sec
        && original.st_mtim.tv_nsec == current.st_mtim.tv_nsec
        && (exchanged || (original.st_ctim.tv_sec == current.st_ctim.tv_sec
                          && original.st_ctim.tv_nsec == current.st_ctim.tv_nsec));
}

QString availableName(int dir, const QString &name, const QSet<QString> &reserved)
{
    const auto dot = name.lastIndexOf(u'.');
    QString extension = dot > 0 ? name.mid(dot) : QString{};
    if (extension.toUtf8().size() > 240)
        extension.clear();
    auto stem = name.left(name.size() - extension.size());
    for (int i = 2; i <= 10000; ++i) {
        const auto suffix = u" (%1)"_s.arg(i) + extension;
        const auto budget = 255 - suffix.toUtf8().size();
        while (stem.toUtf8().size() > budget)
            stem.chop(stem.back().isLowSurrogate() ? 2 : 1);
        const auto candidate = stem + suffix;
        if (reserved.contains(candidate))
            continue;
        struct stat info{};
        if (::fstatat(dir, QFile::encodeName(candidate).constData(), &info, AT_SYMLINK_NOFOLLOW) != 0)
            return errno == ENOENT ? candidate : QString{};
    }
    return {};
}

QString destinationChanged()
{
    return QCoreApplication::translate("AttachmentExport", "The destination changed. Choose it again.");
}

QString publish(int dir, const QString &name, const QByteArray &data, const struct stat &expected,
                struct stat &written)
{
    const auto failed = QCoreApplication::translate("AttachmentExport",
        "Couldn’t save %1. Check folder permissions and free space.").arg(name);
    const auto temporary = ".email-"_ba + QUuid::createUuid().toByteArray(QUuid::WithoutBraces);
    const int fd = ::openat(dir, temporary.constData(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (fd < 0)
        return failed;
    auto cleanup = qScopeGuard([&] { ::unlinkat(dir, temporary.constData(), 0); });
    QFile file;
    if (!file.open(fd, QIODevice::WriteOnly, QFileDevice::AutoCloseHandle)) {
        ::close(fd);
        return failed;
    }
    if (file.write(data) != data.size() || !file.flush() || ::fsync(fd) != 0 || ::fstat(fd, &written) != 0)
        return failed;
    file.close();
    if (file.error() != QFileDevice::NoError || !unchanged(dir, temporary, written))
        return failed;

    const auto target = QFile::encodeName(name);
    if (!expected.st_mode) {
        if (::renameat2(dir, temporary.constData(), dir, target.constData(), RENAME_NOREPLACE) != 0)
            return errno == EEXIST ? destinationChanged() : failed;
        cleanup.dismiss();
        return {};
    }

    // Exchange preserves whatever actually occupied the name. Only discard it
    // after verifying it was the regular file the user agreed to replace.
    if (!unchanged(dir, target, expected))
        return destinationChanged();
    auto exchange = [&] { return ::renameat2(dir, temporary.constData(), dir, target.constData(), RENAME_EXCHANGE); };
    if (exchange() != 0)
        return failed;
    if (!unchanged(dir, temporary, expected, true)) {
        if (!unchanged(dir, target, written, true) || exchange() != 0) {
            cleanup.dismiss();
            return QCoreApplication::translate("AttachmentExport",
                "The destination changed. Check the folder for a recovery copy named %1.").arg(QString::fromLatin1(temporary));
        }
        return destinationChanged();
    }
    return {};
}

} // namespace

struct AttachmentExport::Data {
    QByteArray directory;
    int fd = -1;
    QList<Entry> entries;
    QSet<QString> reserved;

    ~Data()
    {
        if (fd >= 0)
            ::close(fd);
    }

    bool current() const
    {
        struct stat pinned{}, selected{};
        return ::fstat(fd, &pinned) == 0 && ::lstat(directory.constData(), &selected) == 0
            && sameFile(pinned, selected);
    }
};

AttachmentExport AttachmentExport::plan(const QVariantList &files, const QUrl &destination, bool folder)
{
    return prepare(files, destination, folder ? Target::Folder : Target::File);
}

AttachmentExport AttachmentExport::planMessage(const QByteArray &message, const QUrl &destination)
{
    if (message.isEmpty() || message.size() > DraftMessage::maxBytes) {
        AttachmentExport plan;
        plan.error_ = QCoreApplication::translate("AttachmentExport",
            "Couldn’t prepare the .eml file. Check the addresses, subject and attachments.");
        return plan;
    }
    return prepare({QVariantMap{{u"data"_s, message}}}, destination, Target::Message);
}

AttachmentExport AttachmentExport::prepare(const QVariantList &files, const QUrl &destination, Target target)
{
    const bool folder = target == Target::Folder;
    AttachmentExport plan;
    plan.error_ = QCoreApplication::translate("AttachmentExport", "Choose a local destination.");
    auto path = destination.toLocalFile();
    if (!destination.isValid() || !destination.isLocalFile() || !destination.authority().isEmpty()
        || destination.hasQuery() || destination.hasFragment() || !path.startsWith(u'/')
        || path.contains(QChar::Null) || files.isEmpty() || files.size() > maxFiles
        || (!folder && files.size() != 1))
        return plan;

    const auto slash = path.lastIndexOf(u'/');
    auto filename = path.mid(slash + 1);
    if (!folder) {
        if (!validName(filename))
            return plan;
        if (target == Target::Message && !filename.endsWith(u".eml", Qt::CaseInsensitive))
            filename += u".eml"_s;
        if (target == Target::Message && (!validName(filename) || filename.size() == 4)) {
            plan.error_ = QCoreApplication::translate("AttachmentExport", "Choose a valid name for the .eml file.");
            return plan;
        }
        path.truncate(slash + 1);
    }
    while (path.size() > 1 && path.endsWith(u'/'))
        path.chop(1);
    auto data = std::make_shared<Data>();
    data->directory = QFile::encodeName(path);
    data->fd = ::open(data->directory.constData(), O_PATH | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (data->fd < 0) {
        plan.error_ = QCoreApplication::translate("AttachmentExport", "Choose an accessible local folder.");
        return plan;
    }

    // A complete MIME message can exceed both attachment limits after encoding.
    const auto limit = target == Target::Message ? DraftMessage::maxBytes : maxFileBytes;
    auto remaining = target == Target::Message ? DraftMessage::maxBytes : maxTotalBytes;
    for (const auto &file : files) {
        const auto item = file.toMap();
        const auto bytes = item.value(u"data"_s);
        Entry entry{folder ? item.value(u"name"_s).toString() : filename, bytes.toByteArray()};
        if (!validName(entry.name) || bytes.metaType().id() != QMetaType::QByteArray
            || entry.data.size() > limit || entry.data.size() > remaining) {
            plan.error_ = QCoreApplication::translate("AttachmentExport", "This attachment can’t be saved.");
            return plan;
        }
        remaining -= entry.data.size();
        // Reserve all distinct originals before assigning numbers to duplicates.
        entry.numbered = data->reserved.contains(entry.name);
        if (entry.numbered) {
            ++plan.renamed_;
        } else {
            data->reserved.insert(entry.name);
            struct stat current{};
            const auto name = QFile::encodeName(entry.name);
            if (::fstatat(data->fd, name.constData(), &current, AT_SYMLINK_NOFOLLOW) == 0) {
                entry.original = current;
                plan.conflicts_.append(entry.name);
                plan.replaceable_ &= S_ISREG(current.st_mode);
            } else if (errno != ENOENT) {
                plan.error_ = QCoreApplication::translate("AttachmentExport", "Couldn’t check the destination folder.");
                return plan;
            }
        }
        data->entries.append(std::move(entry));
    }
    plan.error_.clear();
    plan.data_ = std::move(data);
    return plan;
}

// Keep only destination identities for the current save, never the payload or
// an open directory handle. File names reflect the user's conflict choices.
struct AttachmentExport::Result::Receipt {
    QString directory;
    struct stat parent{};
    QList<std::pair<QString, struct stat>> files;
};

QStringList AttachmentExport::Result::savedUris() const
{
    if (!receipt)
        return {};
    struct stat parent{};
    const auto directory = QFile::encodeName(receipt->directory);
    if (::lstat(directory.constData(), &parent) != 0 || !sameFile(parent, receipt->parent))
        return {};
    QStringList uris;
    for (const auto &[name, identity] : receipt->files) {
        const auto path = QDir(receipt->directory).filePath(name);
        if (!unchanged(AT_FDCWD, QFile::encodeName(path), identity))
            return {};
        uris.append(QString::fromLatin1(QUrl::fromLocalFile(path).toEncoded()));
    }
    return uris;
}

AttachmentExport::Result AttachmentExport::write(Choice choice) const
{
    Result result;
    if (!data_ || (choice == Choice::Replace && !replaceable_)) {
        result.error = error_.isEmpty() ? QCoreApplication::translate("AttachmentExport",
            "Choose another destination or keep both copies.") : error_;
        return result;
    }

    auto entries = data_->entries;
    auto reserved = data_->reserved;
    for (auto &entry : entries) {
        if (entry.numbered || (entry.original.st_mode && choice == Choice::KeepBoth)) {
            entry.name = availableName(data_->fd, entry.name, reserved);
            if (entry.name.isEmpty()) {
                result.error = QCoreApplication::translate("AttachmentExport", "Couldn’t find an unused filename.");
                return result;
            }
            reserved.insert(entry.name);
            entry.original = {};
            entry.numbered = true;
        } else if (!unchanged(data_->fd, QFile::encodeName(entry.name), entry.original)) {
            result.error = destinationChanged();
            return result;
        }
    }
    auto receipt = std::make_shared<Result::Receipt>();
    receipt->directory = QFile::decodeName(data_->directory);
    for (const auto &entry : std::as_const(entries)) {
        struct stat written{};
        result.error = data_->current()
            ? publish(data_->fd, entry.name, entry.data, entry.original, written) : destinationChanged();
        if (!result.error.isEmpty())
            break;
        struct stat published{};
        const auto name = QFile::encodeName(entry.name);
        if (::fstatat(data_->fd, name.constData(), &published, AT_SYMLINK_NOFOLLOW) == 0
            && sameFile(written, published) && unchanged(data_->fd, name, written, true))
            receipt->files.emplaceBack(entry.name, published);
        ++result.saved;
        if (entry.numbered)
            ++result.renamed;
    }
    if (result.error.isEmpty() && receipt->files.size() == entries.size()
        && QDir::cleanPath(receipt->directory) == receipt->directory
        && ::fstat(data_->fd, &receipt->parent) == 0 && data_->current())
        result.receipt = std::move(receipt);
    return result;
}

} // namespace HyprShelld
