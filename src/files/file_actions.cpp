#include "file_actions.h"
#include "transfer_engine.h"

#include <QClipboard>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMimeData>
#include <QProcess>
#include <QSet>
#include <QStandardPaths>
#include <QUrl>

#include <cstdlib>
#include <systemd/sd-login.h>

namespace HyprShelld {
namespace {
constexpr auto gnomeFiles = "x-special/gnome-copied-files";

bool localPath(const QString &path)
{
    return path.startsWith('/') && !path.contains(QChar::Null) && path.isValidUtf16()
        && QDir::cleanPath(path) == path && QFile::decodeName(QFile::encodeName(path)) == path;
}

QString pathFromUrl(const QVariant &value)
{
    const QUrl url = value.metaType().id() == QMetaType::QUrl
        ? value.toUrl() : QUrl(value.toString(), QUrl::StrictMode);
    if (!url.isValid() || !url.isLocalFile() || !url.authority().isEmpty()
        || url.hasQuery() || url.hasFragment())
        return {};
    const auto encoded = url.path(QUrl::FullyEncoded).toLatin1();
    QString path = url.toLocalFile();
    if (path.contains(QChar::Null) || encoded.contains("%2F")
        || QByteArray::fromPercentEncoding(encoded) != QFile::encodeName(path))
        return {};
    if (path.endsWith('/') && QFileInfo(path).isDir())
        path.chop(1);
    return path != "/" && localPath(path) ? path : QString();
}

QVariantList clipboardUrls(const QMimeData *data)
{
    QVariantList urls;
    if (data && data->hasUrls()) {
        for (const auto &url : data->urls())
            urls.append(url);
    } else if (data && data->hasFormat(gnomeFiles)) {
        auto lines = data->data(gnomeFiles).split('\n');
        const auto action = lines.takeFirst().trimmed();
        if (action != "copy" && action != "cut")
            return {};
        for (const auto &line : std::as_const(lines)) {
            if (!line.trimmed().isEmpty())
                urls.append(QUrl::fromEncoded(line.trimmed(), QUrl::StrictMode));
        }
    }
    return urls;
}
} // namespace

FileActions::FileActions(QObject *parent) : QObject(parent)
{
    connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, this, &FileActions::updateClipboard);
}

void FileActions::setEnabled(bool enabled)
{
    if (enabled_ == enabled)
        return;
    enabled_ = enabled;
    clearError();
    updateClipboard();
}

void FileActions::updateClipboard()
{
    if (!enabled_ || !owned_ || QGuiApplication::clipboard()->mimeData() != owned_) {
        owned_.clear();
        ownedCut_ = false;
        preparedCut_ = false;
        originalSources_.clear();
    }
    emit clipboardChanged();
}

bool FileActions::canPaste() const
{
    // Reading the formats alone avoids fetching other apps' clipboard contents.
    const auto *data = enabled_ ? QGuiApplication::clipboard()->mimeData() : nullptr;
    return data && (data->hasUrls() || data->hasFormat(gnomeFiles));
}

bool FileActions::cut() const
{
    return enabled_ && ownedCut_ && owned_ && owned_ == QGuiApplication::clipboard()->mimeData();
}

QStringList FileActions::checkedPaths(const QVariantList &sources, bool allowRoot)
{
    if (!enabled_ || sources.isEmpty())
        return {};
    if (sources.size() > Transfers::MaxItems) {
        setError(tr("Select at most %1 items at a time.").arg(Transfers::MaxItems));
        return {};
    }
    QSet<QString> seen;
    QStringList paths;
    for (const auto &value : sources) {
        const auto item = value.toMap();
        const auto path = item.value("path").toString();
        const auto identity = item.value("identity").toString();
        if (!localPath(path) || (!allowRoot && path == "/") || seen.contains(path) || identity.isEmpty()
            || Transfers::describe(path).value("identity").toString() != identity) {
            setError(tr("The selection changed. Select the items again."));
            return {};
        }
        seen.insert(path);
        paths.append(path);
    }
    clearError();
    return paths;
}

bool FileActions::copy(const QVariantList &sources, bool cut)
{
    const auto paths = checkedPaths(sources);
    if (paths.isEmpty())
        return false;
    QList<QUrl> urls;
    QByteArray payload(cut ? "cut" : "copy");
    for (const auto &path : paths) {
        const auto url = QUrl::fromLocalFile(path);
        urls.append(url);
        payload += '\n';
        payload += url.toEncoded();
    }
    auto *data = new QMimeData;
    data->setUrls(urls);
    data->setData(gnomeFiles, payload);
    data->setData("application/x-kde-cutselection", cut ? "1" : "0");
    originalSources_ = sources;
    owned_ = data;
    ownedCut_ = cut;
    preparedCut_ = false;
    QGuiApplication::clipboard()->setMimeData(data);
    return true;
}

bool FileActions::copyPaths(const QVariantList &sources)
{
    const auto paths = checkedPaths(sources, true);
    if (paths.isEmpty())
        return false;
    QGuiApplication::clipboard()->setText(paths.join('\n'));
    return true;
}

QVariantList FileActions::pasteSources()
{
    preparedCut_ = false;
    if (!enabled_)
        return {};
    const auto *data = QGuiApplication::clipboard()->mimeData();
    // Move authority is confined to the clipboard object that this window wrote.
    // A restored or external selection always enters the queue as a copy.
    if (owned_ && data == owned_) {
        const auto paths = checkedPaths(originalSources_);
        if (paths.isEmpty())
            return {};
        QList<QUrl> expected;
        for (const auto &path : paths)
            expected.append(QUrl::fromLocalFile(path));
        if (data->urls() != expected) {
            setError(tr("The clipboard changed. Copy the items again."));
            return {};
        }
        preparedCut_ = cut();
        return originalSources_;
    }
    return dropSources(clipboardUrls(data));
}

void FileActions::consumeCut()
{
    if (!preparedCut_ || !cut())
        return;
    preparedCut_ = false;
    QGuiApplication::clipboard()->clear();
}

QVariantMap FileActions::dragData(const QVariantList &sources)
{
    QVariantList urls;
    for (const auto &path : checkedPaths(sources))
        urls.append(QUrl::fromLocalFile(path));
    return urls.isEmpty() ? QVariantMap{} : QVariantMap{{"text/uri-list", urls}};
}

QVariantList FileActions::dropSources(const QVariantList &urls)
{
    if (!enabled_)
        return {};
    if (urls.isEmpty() || urls.size() > Transfers::MaxItems) {
        setError(tr("Choose between 1 and %1 local items.").arg(Transfers::MaxItems));
        return {};
    }
    QSet<QString> seen;
    QVariantList result;
    for (const auto &value : urls) {
        const auto path = pathFromUrl(value);
        const auto item = path.isEmpty() ? QVariantMap{} : Transfers::describe(path);
        if (item.isEmpty() || seen.contains(path)) {
            setError(tr("Choose distinct local files and folders that are still available."));
            return {};
        }
        result.append(item);
        seen.insert(path);
    }
    clearError();
    return result;
}

void FileActions::openTerminal(const QString &location)
{
    if (!enabled_)
        return;
    if (!localPath(location) || !QFileInfo(location).isDir()) {
        setError(tr("Choose an existing local folder to open a terminal."));
        return;
    }
    // Never resolve a program from the folder being browsed or parse a shell command.
    QStringList search;
    for (const auto &dir : qEnvironmentVariable("PATH").split(':', Qt::SkipEmptyParts)) {
        if (dir.startsWith('/'))
            search.append(dir);
    }
    auto executable = [&search](const QString &name) -> QString {
        if (name.startsWith('/')) {
            const QFileInfo candidate(name);
            return candidate.isFile() && candidate.isExecutable() ? name : QString();
        }
        if (search.isEmpty() || name.isEmpty() || name.contains('/'))
            return {};
        return QStandardPaths::findExecutable(name, search);
    };
    QString program = executable("xdg-terminal-exec");
    QStringList arguments;
    if (!program.isEmpty()) {
        arguments.append("--dir=" + location);
    } else {
        const auto preferred = qEnvironmentVariable("TERMINAL");
        program = executable(preferred);
        if (preferred.isEmpty()) {
            program = executable("ghostty");
            if (program.isEmpty())
                program = executable("kitty");
        }
    }
    if (program.isEmpty()) {
        setError(tr("No terminal is available. Install xdg-terminal-exec or set TERMINAL to a terminal executable."));
        return;
    }
    // Detaching alone leaves a terminal in Files' cgroup, which stops on window close.
    char *unit = nullptr;
    if (sd_pid_get_user_unit(0, &unit) >= 0) {
        const bool managed = QByteArrayView(unit) == "hyprshelld-files.service";
        std::free(unit);
        if (managed) {
            arguments = QStringList{"--user", "--scope", "--quiet", "--collect", "--slice=app.slice",
                                    "--description=Terminal", "--expand-environment=no", "--", program}
                + arguments;
            program = "/usr/bin/systemd-run";
        }
    }
    QProcess terminal;
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("PATH", search.join(':'));
    env.insert("PWD", location);
    terminal.setProcessEnvironment(env);
    terminal.setProgram(program);
    terminal.setArguments(arguments);
    terminal.setWorkingDirectory(location);
    if (!terminal.startDetached())
        setError(tr("Could not open the terminal. Check the folder and terminal settings."));
    else
        clearError();
}

void FileActions::setError(const QString &message)
{
    if (error_ != message) {
        error_ = message;
        emit errorChanged();
    }
}

void FileActions::clearError()
{
    setError({});
}

} // namespace HyprShelld
