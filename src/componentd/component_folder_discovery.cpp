#include "component_manager_service.h"

#include "component_folder_inbox.h"
#include "component_inspection_sessions.h"

#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <utility>

namespace HyprShelld {
namespace {

QString displayText(QString value)
{
    value.truncate(512);
    for (auto &ch : value) {
        if (ch.category() == QChar::Other_Control || ch.category() == QChar::Other_Format
            || ch.category() == QChar::Separator_Line || ch.category() == QChar::Separator_Paragraph) {
            ch = QChar::ReplacementCharacter;
        }
    }
    return value;
}

} // namespace

QByteArray ComponentManagerService::RefreshPluginFolders(bool includeHidden)
{
    if (!calledFromDBus() || !userPackageStore_ || !inspectionSessions_ || scan_) {
        reportError(managerErrorName(QStringLiteral("InspectionUnavailable")),
                    scan_ ? QStringLiteral("A plugin folder refresh is already in progress")
                          : QStringLiteral("Plugin folder inspection is unavailable"));
        return {};
    }
    const auto path = componentFolderInboxPath();
    QString error;
    auto folders = listComponentFolders(path, error);
    folderEntries_.clear();
    hiddenReviewOwner_.clear();
    if (!error.isEmpty()) {
        reportError(managerErrorName(QStringLiteral("FolderScanFailed")), error);
        return {};
    }

    setDelayedReply(true);
    scan_.emplace();
    scan_->call = message();
    scan_->path = path;
    scan_->includeHidden = includeHidden;
    scan_->pending = std::move(folders);
    scanTimeout_.start(60000);
    inspectNextFolder();
    return {};
}

void ComponentManagerService::inspectNextFolder()
{
    if (!scan_ || !scan_->token.isEmpty()) {
        return;
    }
    if (scan_->pending.isEmpty()) {
        finishFolderScan();
        return;
    }
    scan_->current = scan_->pending.takeFirst();
    auto &entry = scan_->entries[scan_->current];
    auto archive = snapshotComponentFolder(scan_->path, scan_->current, entry.archiveDigest,
                                           entry.detail, &scan_->remainingReadBytes);
    if (!archive && scan_->remainingReadBytes == 0) {
        stopFolderScan(QStringLiteral("The plugin inbox exceeds the refresh read limit. Move some folders out and refresh again."));
        return;
    }
    if (archive) {
        const auto result = inspectionSessions_->begin(connection_.baseService(), archive->handle());
        if (result.success) {
            scan_->token = result.token;
            return;
        }
        stopFolderScan(result.errorMessage.isEmpty() ? QStringLiteral("Folder inspection is unavailable")
                                                   : result.errorMessage);
        return;
    }
    QTimer::singleShot(0, this, &ComponentManagerService::inspectNextFolder);
}

void ComponentManagerService::folderInspectionFinished(const QString &token,
                                                       const QByteArray &report,
                                                       const QString &error)
{
    if (!scan_ || scan_->token != token) {
        return;
    }
    auto &entry = scan_->entries[scan_->current];
    if (!error.isEmpty()) {
        entry.detail = error;
        const auto diagnostic = QJsonDocument::fromJson(report).object();
        if (diagnostic.value(QStringLiteral("errorVersion")).toInt() == 1) {
            const auto errors = diagnostic.value(QStringLiteral("errors")).toArray();
            for (const auto &item : errors) {
                const auto reason = item.toObject();
                if (reason.value(QStringLiteral("code")).toString() == QStringLiteral("manifest.reserved-component-id")) {
                    entry.state = QStringLiteral("conflict");
                    entry.detail = QStringLiteral("This component ID is reserved for the shell");
                    break;
                }
                if (entry.detail == error && !reason.value(QStringLiteral("message")).toString().isEmpty()) {
                    entry.detail = displayText(reason.value(QStringLiteral("message")).toString());
                }
            }
        }
    } else {
        const auto parsed = Components::parsePackageInspectionReport(report);
        if (parsed && parsed.value->archiveSha256 == entry.archiveDigest) {
            const auto &manifest = parsed.value->manifest;
            entry.id = manifest.id;
            entry.name = displayText(manifest.name);
            entry.version = manifest.version;
            entry.digest = parsed.value->packageDigest;
        } else {
            entry.detail = QStringLiteral("Folder inspection did not validate the snapshot");
        }
    }
    const auto cancelled = inspectionSessions_->cancel(connection_.baseService(), token);
    Q_UNUSED(cancelled)
    scan_->token.clear();
    QTimer::singleShot(0, this, &ComponentManagerService::inspectNextFolder);
}

void ComponentManagerService::finishFolderScan()
{
    QHash<QString, int> idCounts;
    for (const auto &entry : std::as_const(scan_->entries)) {
        if (!entry.id.isEmpty()) {
            ++idCounts[entry.id];
        }
    }
    QJsonArray rows;
    int hiddenCount = 0;
    for (auto it = scan_->entries.begin(); it != scan_->entries.end(); ++it) {
        auto &entry = it.value();
        if (!entry.id.isEmpty()) {
            QString error;
            const auto *installed = catalog_.find(entry.id);
            entry.installedDigest = installed ? installed->packageDigest : QString();
            const bool same = installed && installed->packageDigest == entry.digest;
            const bool hidden = !same && userPackageStore_->folderIsDismissed(entry.digest, error);
            if (hidden) {
                ++hiddenCount;
                if (!scan_->includeHidden) {
                    continue;
                }
            }
            if (!error.isEmpty()) {
                stopFolderScan(error);
                return;
            }
            if (idCounts.value(entry.id) > 1) {
                entry.state = QStringLiteral("conflict");
                entry.detail = QStringLiteral("Multiple folders declare this component ID");
            } else if (installed && installed->manifest.origin != Components::ComponentOrigin::User) {
                entry.state = QStringLiteral("conflict");
                entry.detail = QStringLiteral("This component ID belongs to the shell");
            } else if (same) {
                entry.state = QStringLiteral("installed");
            } else if (installed && installed->manifest.version == entry.version) {
                entry.state = QStringLiteral("conflict");
                entry.detail = QStringLiteral("The installed version has different contents. Give the changed package a new version.");
            } else if (hidden) {
                entry.state = QStringLiteral("hidden");
            } else if (installed) {
                entry.state = QStringLiteral("update");
                entry.detail = QStringLiteral("Version %1 is installed.").arg(installed->manifest.version);
            } else {
                entry.state = QStringLiteral("available");
            }
        }
        rows.append(QJsonObject{
            {QStringLiteral("folder"), it.key()},
            {QStringLiteral("componentId"), entry.id},
            {QStringLiteral("name"), entry.name},
            {QStringLiteral("version"), entry.version},
            {QStringLiteral("packageDigest"), entry.digest},
            {QStringLiteral("state"), entry.state},
            {QStringLiteral("detail"), displayText(entry.detail)},
        });
    }
    const auto payload = QJsonDocument(QJsonObject{
        {QStringLiteral("path"), scan_->path}, {QStringLiteral("folders"), rows},
        {QStringLiteral("hiddenCount"), hiddenCount}
    }).toJson(QJsonDocument::Compact);
    folderEntries_ = std::move(scan_->entries);
    if (scan_->includeHidden) {
        hiddenReviewOwner_ = scan_->call.service();
    }
    const auto call = scan_->call;
    scan_.reset();
    scanTimeout_.stop();
    connection_.send(call.createReply(QVariant::fromValue(payload)));
}

void ComponentManagerService::stopFolderScan(const QString &error)
{
    auto cancelled = std::move(*scan_);
    scan_.reset();
    scanTimeout_.stop();
    if (!cancelled.token.isEmpty()) {
        const auto result = inspectionSessions_->cancel(connection_.baseService(), cancelled.token);
        Q_UNUSED(result)
    }
    connection_.send(cancelled.call.createErrorReply(
        managerErrorName(QStringLiteral("FolderScanFailed")), error));
}

const ComponentManagerService::FolderEntry *ComponentManagerService::reviewableFolder(
    const QString &folder, const QString &expectedPackageDigest, bool allowHidden
) const
{
    const auto it = folderEntries_.constFind(folder);
    if (!userPackageStore_ || it == folderEntries_.cend() || it->digest != expectedPackageDigest
        || (it->state != QStringLiteral("available") && it->state != QStringLiteral("update")
            && !(allowHidden && it->state == QStringLiteral("hidden") && hiddenReviewOwner_ == caller()))) {
        reportError(managerErrorName(QStringLiteral("StaleFolder")),
                    QStringLiteral("The selected folder is no longer available. Refresh the list."));
        return nullptr;
    }
    const auto *installed = catalog_.find(it->id);
    if (it->installedDigest != (installed ? installed->packageDigest : QString())) {
        reportError(managerErrorName(QStringLiteral("StaleFolder")),
                    QStringLiteral("The installed component changed. Refresh the folder list."));
        return nullptr;
    }
    QString error;
    const bool dismissed = userPackageStore_->folderIsDismissed(it->digest, error);
    if (dismissed != (it->state == QStringLiteral("hidden")) || !error.isEmpty()) {
        reportError(managerErrorName(QStringLiteral("StaleFolder")),
                    error.isEmpty() ? QStringLiteral("The folder was removed or dismissed") : error);
        return nullptr;
    }
    return &*it;
}

QString ComponentManagerService::BeginPluginFolderInspection(const QString &folder,
                                                            const QString &expectedPackageDigest)
{
    const auto *entry = reviewableFolder(folder, expectedPackageDigest, true);
    if (!entry) {
        return {};
    }
    QString digest;
    QString error;
    const auto archive = snapshotComponentFolder(componentFolderInboxPath(), folder, digest, error);
    if (!archive || digest != entry->archiveDigest) {
        reportError(managerErrorName(QStringLiteral("StaleFolder")),
                    QStringLiteral("The folder has changed or cannot be read. Refresh it before review."));
        return {};
    }
    return BeginPackageInspection(QDBusUnixFileDescriptor(archive->handle()));
}

void ComponentManagerService::DismissPluginFolder(const QString &folder,
                                                  const QString &expectedPackageDigest)
{
    const auto *entry = reviewableFolder(folder, expectedPackageDigest, false);
    if (!entry) {
        return;
    }
    QString error;
    if (!userPackageStore_->dismissFolder(entry->digest, error)) {
        reportError(managerErrorName(QStringLiteral("PackageTransactionFailed")), error);
        return;
    }
    if (hiddenReviewOwner_ == caller()) {
        folderEntries_[folder].state = QStringLiteral("hidden");
    } else {
        folderEntries_.remove(folder);
    }
}

} // namespace HyprShelld
