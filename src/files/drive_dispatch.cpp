#include "drive_dispatch.h"
#include "drive_authorization.h"
#include "dav_drive.h"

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
        if (adapter == "webdav")
            return dav(*access, task, valid);
        return error(QObject::tr("This drive does not support browsing."));
    };
    if (request.value("operation") == "upload" && request.value("localIdentity").toString().isEmpty())
        return error(QObject::tr("Select the local file again before uploading."));
    return invoke(request);
}

} // namespace HyprShelld::Drives
