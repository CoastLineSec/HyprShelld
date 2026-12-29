#include <gio/gdesktopappinfo.h>
#include "secret_paths.h"

#include "document_opener.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QEventLoopLocker>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <QtConcurrentRun>

#include <algorithm>
#include <sys/stat.h>
#include <unistd.h>

namespace HyprShelld {
bool DocumentOpener::isDirectoryHandler()
{
    g_autoptr(GAppInfo) app = g_app_info_get_default_for_type("inode/directory", false);
    return app && g_strcmp0(g_app_info_get_id(app), "io.github.CoastLineSec.HyprShelld.Files.desktop") == 0;
}

namespace {
struct Result {
    QString error;
    QVariantList applications;
    QList<quint64> identity;
    QDBusMessage activation;
};

QList<quint64> documentIdentity(const QByteArray &path)
{
    struct stat folder {}, file {};
    const auto parent = path.left(path.lastIndexOf('/') + 1);
    if (stat(parent.constData(), &folder) != 0 || stat(path.constData(), &file) != 0
        || !S_ISREG(file.st_mode) || access(path.constData(), R_OK) != 0)
        return {};
    return {folder.st_dev, folder.st_ino, file.st_dev, file.st_ino,
            quint64(file.st_ctim.tv_sec), quint64(file.st_ctim.tv_nsec)};
}

bool launchViewer(GAppInfo *app, GFile *file, const QString &path, const DocumentScope &scope,
                  QDBusMessage &activation)
{
    if (!G_IS_DESKTOP_APP_INFO(app))
        return false;
    auto *info = G_DESKTOP_APP_INFO(app);
    const char *desktop = g_desktop_app_info_get_filename(info);
    if (!desktop || *desktop != '/')
        return false;

    // GIO uses Exec for malformed activation IDs. Keep those launches in a
    // separate scope too, so they can never inherit the Files service.
    const QFileInfo entry(QFile::decodeName(desktop));
    const auto name = entry.completeBaseName();
    if (!g_desktop_app_info_get_boolean(info, G_KEY_FILE_DESKTOP_KEY_DBUS_ACTIVATABLE)
        || entry.suffix() != "desktop" || !g_application_id_is_valid(name.toUtf8().constData()))
        return scope.launch(path, entry.filePath());

    // The Desktop Entry specification maps the application ID to its
    // object path by replacing dots with slashes and dashes with underscores.
    const auto object = "/" + QString(name).replace('.', '/').replace('-', '_');
    activation = QDBusMessage::createMethodCall(name, object, "org.freedesktop.Application", "Open");
    g_autofree char *uri = g_file_get_uri(file);
    activation << QStringList{QString::fromUtf8(uri)} << QVariantMap{};
    return true;
}

Result handleDocument(const QString &path, bool choosing, const QString &selected,
                      const QList<quint64> &expected, const std::atomic_bool &cancelled,
                      const DocumentScope &scope)
{
    using Opener = DocumentOpener;
    const auto bytes = QFile::encodeName(path);
    if (!path.startsWith('/') || path.contains(QChar::Null) || QFile::decodeName(bytes) != path
        || SecretPaths::protectedPath(path))
        return {Opener::tr("Choose a local file.")};
    const auto identity = documentIdentity(bytes);
    if (identity.isEmpty())
        return {Opener::tr("Cannot read this file. Check its location and permissions.")};
    if (!expected.isEmpty() && expected != identity)
        return {Opener::tr("The file changed. Select it again.")};

    g_autoptr(GFile) file = g_file_new_for_path(bytes.constData());
    g_autoptr(GFileInfo) info = g_file_query_info(file, G_FILE_ATTRIBUTE_STANDARD_CONTENT_TYPE,
                                                  G_FILE_QUERY_INFO_NONE, nullptr, nullptr);
    const char *type = info ? g_file_info_get_content_type(info) : nullptr;
    if (!type)
        return {Opener::tr("Could not determine the file type.")};
    const bool program = g_content_type_is_a(type, "application/x-executable")
        || g_content_type_is_a(type, "application/x-pie-executable")
        || g_content_type_is_a(type, "application/x-sharedlib");
    if (path.endsWith(".desktop", Qt::CaseInsensitive) || g_content_type_is_a(type, "application/x-desktop")
        || (program && !g_content_type_is_a(type, "text/plain")))
        return {Opener::tr("Files does not run programs or desktop launchers.")};
    // Hand scripts to a text editor even if a script interpreter is registered.
    if (program || (g_content_type_is_a(type, "text/plain") && access(bytes.constData(), X_OK) == 0))
        type = "text/plain";

    g_autoptr(GAppInfo) preferred = g_app_info_get_default_for_type(type, false);
    g_autoptr(GAppInfo) handler = nullptr;
    Result result;
    QSet<QString> seen;
    auto include = [&](GAppInfo *app, bool isDefault) {
        if (!app || (!isDefault && !g_app_info_should_show(app))
            || (!g_app_info_supports_files(app) && !g_app_info_supports_uris(app)))
            return;
        const auto id = QString::fromUtf8(g_app_info_get_id(app));
        const auto name = QString::fromUtf8(g_app_info_get_display_name(app));
        if (id.isEmpty() || name.isEmpty() || seen.contains(id))
            return;
        seen.insert(id);
        if (choosing)
            result.applications.append(QVariantMap{{"id", id}, {"name", name}, {"isDefault", isDefault}});
        else if (selected.isEmpty() ? isDefault : id == selected)
            handler = G_APP_INFO(g_object_ref(app));
    };
    include(preferred, true);
    if (choosing || !selected.isEmpty()) {
        auto *apps = g_app_info_get_all_for_type(type);
        for (auto *node = apps; node; node = node->next)
            include(G_APP_INFO(node->data), false);
        g_list_free_full(apps, g_object_unref);
    }
    if (choosing) {
        if (result.applications.isEmpty())
            return {Opener::tr("No installed application supports this file type.")};
        result.identity = identity;
        return result;
    }
    if (!handler)
        return {selected.isEmpty() ? Opener::tr("No default application is available. Try Open With.")
                                   : Opener::tr("That application is no longer available. Try Open With again.")};
    if (documentIdentity(bytes) != identity)
        return {Opener::tr("The file changed. Select it again.")};
    if (cancelled)
        return {};
    if (!launchViewer(handler, file, path, scope, result.activation))
        return {Opener::tr("Could not open this file. Try another application.")};
    return result;
}
} // namespace

DocumentOpener::DocumentOpener(QObject *parent, DocumentScope scope)
    : QObject(parent), scope_(std::move(scope)) {}

DocumentOpener::~DocumentOpener()
{
    if (cancelled_)
        *cancelled_ = true;
}

void DocumentOpener::setEnabled(bool enabled)
{
    if (enabled_ == enabled)
        return;
    enabled_ = enabled;
    if (!enabled_)
        cancel();
    emit enabledChanged(enabled);
}

QObject *DocumentOpener::createPane(QObject *owner)
{
    // Each pane owns its file choice. Only activity and successful opens
    // are shared with the application lifecycle and recent documents.
    auto *pane = new DocumentOpener(owner, scope_);
    pane->sharedOpener_ = this;
    pane->setEnabled(enabled_);
    connect(this, &DocumentOpener::enabledChanged, pane, &DocumentOpener::setEnabled);
    connect(pane, &DocumentOpener::opened, this, &DocumentOpener::opened);
    connect(pane, &DocumentOpener::busyChanged, this, [this, pane] {
        if (pane->busy())
            pendingPanes_.insert(pane);
        else
            pendingPanes_.remove(pane);
        emit busyChanged();
    });
    connect(pane, &QObject::destroyed, this, [this, pane] {
        if (pendingPanes_.remove(pane))
            emit busyChanged();
    });
    return pane;
}

void DocumentOpener::open(const QString &path) { start(Action::Open, path); }
void DocumentOpener::choose(const QString &path) { start(Action::Choose, path); }
void DocumentOpener::launch(const QString &id) { start(Action::Launch, path_, id); }

void DocumentOpener::start(Action action, QString path, QString id)
{
    if (!enabled_ || busy())
        return;
    if (action == Action::Launch && !std::ranges::any_of(applications_, [&id](const QVariant &entry) {
            return entry.toMap().value("id").toString() == id;
        })) {
        error_ = tr("Select an application from Open With.");
        emit errorChanged();
        emit launchFinished(false);
        return;
    }
    const bool choosing = action == Action::Choose;
    const auto expected = action == Action::Launch ? identity_ : QList<quint64>{};
    cancelled_ = std::make_shared<std::atomic_bool>(false);
    resetChoice();
    clearError();
    emit busyChanged();
    auto *watcher = new QFutureWatcher<Result>(this);
    connect(watcher, &QFutureWatcher<Result>::finished, this, [this, watcher, path, choosing] {
        const auto result = watcher->future().takeResult();
        watcher->deleteLater();
        const bool cancelled = *cancelled_;
        cancelled_.reset();
        if (!cancelled) {
            if (!result.error.isEmpty()) {
                error_ = result.error;
                emit errorChanged();
            } else if (choosing) {
                path_ = path;
                identity_ = result.identity;
                applications_ = result.applications;
                emit applicationsChanged();
            }
        }
        if (!cancelled && enabled_ && result.activation.type() == QDBusMessage::MethodCallMessage) {
            activateViewer(result.activation, path);
            emit busyChanged();
            return;
        }
        emit busyChanged();
        if (cancelled || !enabled_)
            return;
        if (!choosing && result.error.isEmpty())
            emit opened(path);
        if (!choosing)
            emit launchFinished(result.error.isEmpty());
        else if (result.error.isEmpty())
            emit choicesReady();
    });
    watcher->setFuture(QtConcurrent::run([path, choosing, id, expected, cancelled = cancelled_, scope = scope_] {
        return handleDocument(path, choosing, id, expected, *cancelled, scope);
    }));
}

void DocumentOpener::activateViewer(const QDBusMessage &message, const QString &path)
{
    // Keep the sender connected through cold activation even if its
    // window closes. Waiting for a viewer must never occupy a pane.
    // The bus reports both a disconnected viewer and its own timeout as
    // NoReply. Own the shorter deadline so these cannot be confused, even
    // when a coarse bus timer fires early. Never retry an ambiguous open.
    constexpr int deadlineMs = 25000;
    auto *reply = new QDBusPendingCallWatcher(
        QDBusConnection::sessionBus().asyncCall(message, deadlineMs + 5000), QCoreApplication::instance());
    QTimer::singleShot(deadlineMs, Qt::PreciseTimer, reply, [reply, pane = QPointer(this)] {
        if (reply->isFinished())
            return;
        reply->disconnect();
        reply->deleteLater();
        if (pane && pane->enabled_)
            emit pane->launchFinished(true);
    });
    connect(reply, &QDBusPendingCallWatcher::finished, reply,
            [pane = QPointer(this), shared = sharedOpener_, path, hold = QEventLoopLocker()](QDBusPendingCallWatcher *call) {
        call->deleteLater();
        if (!pane || !pane->enabled_) {
            // Successful opens normally reach Recent through the pane. Its
            // tab may have closed while the application was starting.
            if (shared && shared->enabled_ && !call->isError())
                emit shared->opened(path);
            return;
        }
        const auto error = call->error().type();
        const bool uncertain = error == QDBusError::TimedOut || error == QDBusError::Timeout;
        if (!call->isError())
            emit pane->opened(path);
        else if (!uncertain) {
            pane->error_ = tr("Could not open %1. Try another application.").arg(QFileInfo(path).fileName());
            emit pane->errorChanged();
        }
        emit pane->launchFinished(!call->isError() || uncertain);
    });
}

void DocumentOpener::resetChoice()
{
    if (applications_.isEmpty())
        return;
    applications_.clear();
    path_.clear();
    identity_.clear();
    emit applicationsChanged();
}

void DocumentOpener::cancel()
{
    if (cancelled_)
        *cancelled_ = true;
    resetChoice();
    clearError();
}

void DocumentOpener::clearError()
{
    if (error_.isEmpty())
        return;
    error_.clear();
    emit errorChanged();
}
} // namespace HyprShelld
