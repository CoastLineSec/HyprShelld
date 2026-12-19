#include "folder_requests.h"
#include "secret_paths.h"
#include <QDir>
#include <QUrl>

namespace HyprShelld {

QMap<QString, QStringList> FolderRequests::locations(const QStringList &uris, bool items)
{
    QMap<QString, QStringList> groups;
    if (uris.size() > 256)
        return {};
    for (const auto &uri : uris) {
        const QUrl url(uri, QUrl::StrictMode);
        if (uri.size() > 16384 || !url.isValid() || !url.isLocalFile() || !url.authority().isEmpty()
            || url.hasQuery() || url.hasFragment())
            return {};
        const auto path = QDir::cleanPath(url.toLocalFile());
        if (!path.startsWith('/') || path.contains(QChar::Null) || path.contains(QChar::ReplacementCharacter)
            || SecretPaths::protectedPath(path))
            return {};
        if (items && path != "/") {
            const QFileInfo file(path);
            groups[file.absolutePath()].append(file.fileName());
        } else {
            groups.insert(path, {});
        }
        if (groups.size() > 16)
            return {};
    }
    return groups;
}

void FolderRequests::show(const QStringList &uris, bool items, bool properties)
{
    const auto groups = locations(uris, items);
    if (!enabled_ || groups.isEmpty() || (properties && uris.size() != 1)) {
        if (calledFromDBus())
            sendErrorReply(QDBusError::InvalidArgs, tr("Choose a supported local location."));
        return;
    }
    for (auto it = groups.cbegin(); it != groups.cend(); ++it)
        emit requested(it.key(), it.value(), properties);
}

void FolderRequests::ShowFolders(const QStringList &uris, const QString &) { show(uris, false, false); }
void FolderRequests::ShowItems(const QStringList &uris, const QString &) { show(uris, true, false); }
void FolderRequests::ShowItemProperties(const QStringList &uris, const QString &) { show(uris, true, true); }
} // namespace HyprShelld
