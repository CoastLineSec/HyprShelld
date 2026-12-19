#include "drive_dispatch.h"
#include "drive_authorization.h"
#include "dav_drive.h"
#include "google_drive.h"
#include "dropbox_drive.h"
#include "graph_drive.h"
#include "drive_sync.h"
#include "drive_schedule.h"
#include <QDateTime>
#include <QStandardPaths>
#include <QFileInfo>
#include <QSaveFile>

#include <QObject>

namespace HyprShelld::Drives {
namespace {
QVariantMap error(const QString &reason)
{
    return {{"ok", false}, {"error", reason}};
}
}

QVariantMap dispatch(const QVariantMap &drive, const QVariantMap &request, const std::atomic_bool &cancelled)
{
    const auto valid = [&] { return !cancelled && current(drive); };
    const auto invoke = [&](const QVariantMap &task) -> QVariantMap {
        QString reason;
        if (!valid())
            return error(QObject::tr("Access changed or the operation was cancelled. Review the destination."));
        const auto op = task.value("operation").toString();
        auto access = acquire(drive, op, &reason);
        if (!access)
            return error(reason.isEmpty() ? QObject::tr("Reconnect this drive in Online Accounts.") : reason);
        const auto adapter = drive.value("adapter").toString();
        if (adapter == "microsoft-graph-files")
            return graph(*access, task, valid);
        if (adapter == "dropbox-files-api")
            return dropbox(*access, task, valid);
        if (adapter == "google-drive-api")
            return googleDrive(*access, task, valid);
        if (adapter == "webdav")
            return dav(*access, task, valid);
        return error(QObject::tr("This drive does not support browsing."));
    };
    static const QStringList syncOps{"recoveries", "offline", "estimate", "pin", "sync", "pause",
                                     "resume", "stop", "forget", "free", "keepBoth", "review", "resolve"};
    const auto operation = request.value("operation").toString();
    if (syncOps.contains(operation)) {
        if (operation != "recoveries" && !valid())
            return error(QObject::tr("Access changed. Check local recovery for saved copies."));
        return syncDrive(drive, request, invoke, valid);
    }
    if (request.value("operation") == "upload" && request.value("localIdentity").toString().isEmpty())
        return error(QObject::tr("Select the local file again before uploading."));
    auto result = invoke(request);
    result.remove("cursor");
    return result;
}

// A local transfer also activates this unit. Keep automatic checks at least
// fifteen minutes apart regardless of how often the worker starts.
void synchronize(const std::atomic_bool &stop)
{
    const auto path = QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation)
                    + "/hyprshelld/files/last-check";
    const auto now = QDateTime::currentDateTimeUtc();
    const auto last = QFileInfo(path).lastModified();
    if (!scheduled() || stop || (last.isValid() && last <= now && last.secsTo(now) < 900))
        return;
    QSaveFile stamp(path);
    if (!stamp.open(QIODevice::WriteOnly) || !stamp.commit())
        return;
    const auto drives = authorized();
    for (const auto &row : drives) {
        const auto drive = row.toMap();
        if (drive.value("adapter") != "webdav")
            continue;
        const auto items = syncDrive(drive, {{"operation", "offline"}}, {}, {}).value("items").toList();
        for (const auto &item : items) {
            if (stop || !scheduled())
                return;
            const auto pin = item.toMap();
            const auto status = pin.value("status").toString();
            if (status == "pending" || status == "offline")
                dispatch(drive, {{"operation", "sync"}, {"automatic", true}, {"path", pin.value("path")}}, stop);
        }
    }
}
} // namespace HyprShelld::Drives
