#include "contact_exchange_client.h"
#include "component/strict_json.h"
#include "contactsd/protocol.h"
#include "vcard.h"
#include "mail_handoff.h"

#include <QFileInfo>
#include <QTemporaryFile>
#include <QtConcurrentRun>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace HyprShelld::Contacts {
namespace {
using Client = ContactExchangeClient;
constexpr qint64 maxBackup = 16 * 1024 * 1024;

QString local(const QUrl &url)
{
    if (!url.isLocalFile() || !url.host().isEmpty() || url.hasFragment() || url.hasQuery())
        return {};
    auto path = url.toLocalFile();
    return path.startsWith('/') && !path.contains(QChar::Null) ? path : QString();
}

QByteArray readFile(const QUrl &url, qint64 maximum)
{
    const auto name = QFile::encodeName(local(url));
    const int fd = open(name.constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
        return {};
    QFile file;
    if (!file.open(fd, QIODevice::ReadOnly, QFile::AutoCloseHandle)) {
        close(fd);
        return {};
    }
    struct stat info {};
    if (fstat(fd, &info) || !S_ISREG(info.st_mode) || info.st_size <= 0 || info.st_size > maximum)
        return {};
    auto data = file.read(maximum + 1);
    return data.size() == info.st_size && file.error() == QFile::NoError ? data : QByteArray();
}

QVariantMap save(const QUrl &url, bool backup, const QByteArray &data, bool replace, const QByteArray &expected)
{
    const auto path = local(url);
    const auto invalid = failure(Client::tr("Choose a local, writable file with the correct extension."));
    if (path.isEmpty() || !path.endsWith(backup ? ".json" : ".vcf", Qt::CaseInsensitive)
        || data.isEmpty() || data.size() > maxBackup)
        return invalid;
    const QByteArray name = QFile::encodeName(path);
    struct stat info {};
    const bool exists = lstat(name.constData(), &info) == 0;
    if ((!exists && errno != ENOENT) || (exists && (!S_ISREG(info.st_mode) || info.st_nlink != 1)))
        return invalid;
    if (exists) {
        const auto stamp = name + '\0' + QByteArray::number(qulonglong(info.st_dev)) + ':'
            + QByteArray::number(qulonglong(info.st_ino)) + ':' + QByteArray::number(info.st_ctim.tv_sec)
            + ':' + QByteArray::number(info.st_ctim.tv_nsec);
        if (!replace || stamp != expected)
            return {{"ok", false}, {"exists", true}, {"stamp", stamp},
                    {"error", Client::tr("This file already exists or has changed. Review before replacing it.")}};
    }
    const auto failed = failure(Client::tr("Could not save this file. Check the folder and available space."));
    QTemporaryFile temp(QFileInfo(path).absolutePath() + "/.contacts-XXXXXX");
    if (!temp.open() || temp.write(data) != data.size() || !temp.flush() || fsync(temp.handle()))
        return failed;
    const auto from = QFile::encodeName(temp.fileName());
    if (renameat2(AT_FDCWD, from.constData(), AT_FDCWD, name.constData(), exists ? 0 : RENAME_NOREPLACE))
        return failed;
    temp.setAutoRemove(false);
    return {{"ok", true}};
}
} // namespace

ContactExchangeClient::ContactExchangeClient(Transport send) : send_(std::move(send))
{
    connect(&watcher_, &QFutureWatcher<QVariantMap>::finished, this, [this] {
        auto result = watcher_.future().takeResult();
        const auto action = action_;
        reviewed_ = result.take("reviewed").toMap();
        conflict_ = result.take("stamp").toByteArray();
        busy_ = false;
        emit busyChanged();
        emit finished(action, result);
    });
}

void ContactExchangeClient::start(const QString &action, std::function<QVariantMap()> task)
{
    if (busy_)
        return;
    busy_ = true;
    action_ = action;
    emit busyChanged();
    watcher_.setFuture(QtConcurrent::run(std::move(task)));
}

void ContactExchangeClient::cancel()
{
    reviewed_.clear();
    conflict_.clear();
}

void ContactExchangeClient::sendCard(const QVariantMap &card, int version)
{
    start("email", [card, version] { return shareAttachment(VCard::write(card, version)); });
}

void ContactExchangeClient::previewMail(const QByteArray &bytes)
{
    preview({}, false, bytes);
}

void ContactExchangeClient::preview(const QUrl &url, bool restore, const QByteArray &attachment)
{
    const QString action = restore ? "previewRestore" : "previewImport";
    start(action, [send = send_, url, action, restore, attachment] {
        auto bytes = attachment.isEmpty() ? readFile(url, restore ? maxBackup : maxBackup / 2) : attachment;
        if (bytes.isEmpty())
            return failure(tr("Choose a nonempty local file up to 8 MiB for vCards or 16 MiB for a backup."));
        QVariantMap request{{"action", action}};
        QString warning;
        if (restore) {
            const auto parsed = Components::parseStrictJsonObject(bytes, {maxBackup, 10});
            if (!parsed)
                return failure(tr("Invalid Contacts backup."));
            request.insert("backup", parsed.value->toVariantMap());
        } else {
            auto parsed = VCard::parse(bytes);
            if (!parsed.value("ok").toBool())
                return parsed;
            warning = parsed.value("warning").toString();
            request.insert("cards", parsed.value("cards"));
        }
        auto reply = send(request);
        if (reply.value("ok").toBool()) {
            request["token"] = reply.take("token");
            request["action"] = restore ? "restoreBackup" : "import";
            reply["reviewed"] = request;
            if (!restore) {
                reply["cards"] = request.value("cards");
                reply["warning"] = warning;
            }
        }
        return reply;
    });
}

void ContactExchangeClient::apply(bool restore, bool skip)
{
    if (busy_)
        return;
    auto request = std::exchange(reviewed_, {});
    const QString action = restore ? "restoreBackup" : "import";
    if (!restore)
        request["skipDuplicates"] = skip;
    start(action, [request, action, send = send_] {
        if (request.value("action") != action || request.value("token").toString().isEmpty())
            return failure(tr("Review the file again before applying changes."));
        return send(request);
    });
}

void ContactExchangeClient::previewImport(const QUrl &url) { preview(url, false); }
void ContactExchangeClient::previewRestore(const QUrl &url) { preview(url, true); }
void ContactExchangeClient::applyImport(bool skipDuplicates) { apply(false, skipDuplicates); }
void ContactExchangeClient::applyRestore() { apply(true, false); }

void ContactExchangeClient::backup(const QUrl &url, bool replace)
{
    start("backup", [url, replace, send = send_, expected = conflict_] {
        auto reply = send({{"action", "backup"}});
        const auto document = reply.take("backup").toMap();
        if (!reply.value("ok").toBool())
            return reply;
        if (document.isEmpty())
            return failure(tr("No backup data was returned."));
        return save(url, true, encode(document), replace, expected);
    });
}

QVariantMap ContactExchangeClient::saveCard(const QUrl &url, const QVariantMap &card, int version, bool replace)
{
    if (busy_)
        return failure(tr("Wait for the current operation to finish."));
    auto result = save(url, false, VCard::write(card, version), replace, conflict_);
    conflict_ = result.take("stamp").toByteArray();
    return result;
}
} // namespace HyprShelld::Contacts
