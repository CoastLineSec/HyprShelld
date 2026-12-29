#include "application/first_party_application_lifecycle.h"
#include "document_opener.h"
#include "file_model.h"
#include "file_preferences.h"
#include "file_session.h"
#include "secret_folder.h"
#include "share_pins.h"
#include "file_library.h"
#include "media_preview.h"
#include "folder_requests.h"
#include <QDir>
#include <QThread>
#include <QWindow>
#include <QDBusConnectionInterface>
#include "file_details.h"
#include "file_recovery.h"
#include "file_actions.h"
#include "transfer_queue.h"
#include <QDBusReply>

#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QTextStream>
#include <QTimer>

namespace HyprShelld {
class FilesLifecycle final : public FirstPartyApplicationLifecycle {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.FilesApp1")
public:
    explicit FilesLifecycle(ApplicationAvailabilityObserver *observer)
        : FirstPartyApplicationLifecycle(FirstPartyApplication::Files, observer) {}
    std::function<void(const QString &, const QStringList &, bool, bool)> open;
    QList<QStringList> pending;
    std::function<void()> showSecret;
    bool secretRequested = false;

public slots:
    void OpenSecretFolder()
    {
        if (showSecret)
            showSecret();
        else
            secretRequested = true;
    }

    void OpenLocations(const QStringList &uris)
    {
        if (uris.isEmpty() || FolderRequests::locations(uris, false).isEmpty() || pending.size() > 16) {
            if (calledFromDBus())
                sendErrorReply(QDBusError::InvalidArgs, tr("Choose a local folder."));
            return;
        }
        if (!open) {
            pending.append(uris);
            return;
        }
        const auto groups = FolderRequests::locations(uris, false);
        for (auto i = groups.cbegin(); i != groups.cend(); ++i)
            open(i.key(), {}, false, false);
    }

private slots:
    void newWindow(const QString &path)
    {
        if (open)
            open(path, {}, false, true);
    }
};
}

int main(int argc, char **argv)
{
    using namespace HyprShelld;
    constexpr auto app = FirstPartyApplication::Files;
    if (argc == 2 && QByteArrayView(argv[1]) == "--lock-secret") {
        QCoreApplication service(argc, argv);
        for (int i = 0; i < 5; ++i) {
            if (SecretFolder::shutdown())
                return 0;
            QThread::msleep(1500);
        }
        return 1;
    }
    if (argc != 2 || QByteArrayView(argv[1]) != "--run-service") {
        int count = 1;
        QCoreApplication application(count, argv);
        const bool secret = argc == 2 && QByteArrayView(argv[1]) == "--secret-folder";
        QStringList uris;
        for (int n = secret ? argc : 1; n < argc; ++n) {
            const auto arg = QFile::decodeName(argv[n]);
            if (arg.startsWith('-')) {
                QTextStream(stdout) << "Usage: hyprshelld-files [FOLDER… | --secret-folder]\n";
                return arg == "--help" ? 0 : 2;
            }
            const auto url = QUrl(arg, QUrl::StrictMode);
            uris.append(url.scheme().isEmpty() ? QUrl::fromLocalFile(QFileInfo(arg).absoluteFilePath()).toString(QUrl::FullyEncoded) : arg);
        }
        if (!uris.isEmpty() && FolderRequests::locations(uris, false).isEmpty()) {
            QTextStream(stderr) << "Choose local folders.\n";
            return 2;
        }
        QString error;
        auto session = QDBusConnection::sessionBus();
        if (launchFirstPartyApplication(app, session, error)) {
            if (uris.isEmpty() && !secret)
                return 0;
            for (int n = 0; n < 100; ++n) {
                const auto owner = session.interface()->serviceOwner(filesBus);
                if (owner.isValid() && !owner.value().isEmpty()) {
                    auto call = QDBusMessage::createMethodCall(owner.value(), filesPath, filesBus,
                                                               secret ? "OpenSecretFolder" : "OpenLocations");
                    if (!secret)
                        call << uris;
                    if (session.call(call, QDBus::Block, 3000).type() == QDBusMessage::ReplyMessage)
                        return 0;
                    break;
                }
                QThread::msleep(50);
            }
            error = "Files could not open the requested location.";
        }
        QTextStream(stderr) << error << Qt::endl;
        return 1;
    }

    QGuiApplication application(argc, argv);
    application.setApplicationName("io.github.CoastLineSec.HyprShelld.Files");
    application.setDesktopFileName(application.applicationName());
    application.setApplicationDisplayName("Files");
    application.setOrganizationName("CoastLineSec");
    QQuickStyle::setStyle("Basic");
    auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected())
        return 1;

    ApplicationAvailabilityObserver authority(app, bus);
    FileModel files;
    FilePreferences preferences;
    SecretFolder secret(&preferences);
    files.setPreferences(&preferences);
    FileSession session;
    SharePins pins(nullptr, false);
    DocumentOpener opener;
    FileActions actions;
    TransferQueue transfers;
    FileLibrary library;
    FileDetails details;
    FileRecovery recovery;
    transfers.setLauncher([bus] {
        auto start = QDBusMessage::createMethodCall("org.freedesktop.systemd1",
            "/org/freedesktop/systemd1", "org.freedesktop.systemd1.Manager", "StartUnit");
        start << QStringLiteral("hyprshelld-filesd.service") << QStringLiteral("fail");
        if (!QDBusReply<QDBusObjectPath>(bus.call(start, QDBus::Block, 1000)).isValid())
            return false;
        bus.asyncCall(QDBusMessage::createMethodCall(filesEngineBus, filesEnginePath, filesEngineBus, "Wake"));
        return true;
    });
    QObject::connect(&opener, &DocumentOpener::opened, &library, &FileLibrary::opened);
    details.observe(&files, &recovery, &transfers);
    FilesLifecycle lifecycle(&authority);
    FolderRequests requests;
    QList<QWindow *> windows;
    lifecycle.setBusyProbe([&] {
        return secret.busy() || secret.active() || opener.busy() || transfers.busy() || recovery.busy()
            || std::any_of(windows.cbegin(), windows.cend(), [](QWindow *win) { return win->property("writing").toBool(); });
    });
    QObject::connect(&secret, &SecretFolder::changed, &lifecycle,
                     &FilesLifecycle::reconcileWindow, Qt::QueuedConnection);
    QObject::connect(&recovery, &FileRecovery::changed, &lifecycle,
                     &FilesLifecycle::reconcileWindow, Qt::QueuedConnection);
    QObject::connect(&transfers, &TransferQueue::busyChanged, &lifecycle,
                     &FilesLifecycle::reconcileWindow, Qt::QueuedConnection);
    QObject::connect(&files, &FileModel::stateChanged, &lifecycle,
                     &FilesLifecycle::reconcileWindow, Qt::QueuedConnection);
    QObject::connect(&opener, &DocumentOpener::busyChanged, &lifecycle,
                     &FilesLifecycle::reconcileWindow, Qt::QueuedConnection);
    if (!bus.registerObject(filesPath, filesBus, &lifecycle, QDBusConnection::ExportAllSlots)
        || !bus.registerService(filesBus)) {
        QString error;
        return launchFirstPartyApplication(app, bus, error) ? 0 : 1;
    }

    QQmlApplicationEngine engine;
    MediaPreview::install(&engine);
    auto createWindow = [&](const QString &path) -> QWindow * {
        if (windows.size() >= 16)
            return nullptr;
        const int previous = engine.rootObjects().size();
        engine.setInitialProperties({{"files", QVariant::fromValue(&files)},
                                     {"preferences", QVariant::fromValue(&preferences)},
                                     {"secretFolder", QVariant::fromValue(&secret)},
                                     {"session", QVariant::fromValue(&session)},
                                     {"pins", QVariant::fromValue(&pins)},
                                     {"initialFolder", path},
                                     {"lastWindow", windows.isEmpty()},
                                     {"opener", QVariant::fromValue(&opener)},
                                     {"actions", QVariant::fromValue(&actions)},
                                     {"details", QVariant::fromValue(&details)},
                                     {"library", QVariant::fromValue(&library)},
                                     {"recovery", QVariant::fromValue(&recovery)},
                                     {"transfers", QVariant::fromValue(&transfers)}});
        engine.loadFromModule("HyprShelld.Files", "Main");
        if (engine.rootObjects().size() == previous)
            return nullptr;
        auto *win = qobject_cast<QWindow *>(engine.rootObjects().last());
        if (windows.size() == 1)
            windows.first()->setProperty("lastWindow", false);
        windows.append(win);
        lifecycle.setWindow(win);
        QObject::connect(win, SIGNAL(newWindow(QString)), &lifecycle, SLOT(newWindow(QString)));
        QObject::connect(win, &QWindow::activeChanged, win, [&, win] {
            if (win->isActive() && windows.removeOne(win)) {
                windows.append(win);
                lifecycle.setWindow(win);
            }
        });
        QObject::connect(win, &QWindow::visibleChanged, win, [&, win](bool visible) {
            if (visible || win->property("waitingForWorker").toBool())
                return;
            // A pending D-Bus Open can keep the process alive after the last
            // window closes. Leave that window available for reactivation.
            if (windows.size() == 1)
                return;
            windows.removeOne(win);
            if (windows.size() == 1)
                windows.first()->setProperty("lastWindow", true);
            if (!windows.isEmpty())
                lifecycle.setWindow(windows.last());
            win->deleteLater();
        });
        return win;
    };
    QObject::connect(&requests, &FolderRequests::requested, &application,
        [&](const QString &path, const QStringList &names, bool properties) {
            if (lifecycle.open && DocumentOpener::isDirectoryHandler())
                lifecycle.open(path, names, properties, false);
        });
    QObject::connect(&authority, &ApplicationAvailabilityObserver::changed, &application, [&] {
        const auto &state = authority.state();
        if (!state.available)
            return;
        if (!state.enabled)
            secret.lock();
        files.setEnabled(state.enabled);
        pins.setEnabled(state.enabled);
        opener.setEnabled(state.enabled);
        actions.setEnabled(state.enabled);
        library.setEnabled(state.enabled);
        details.setEnabled(state.enabled);
        recovery.setEnabled(state.enabled);
        transfers.setEnabled(state.enabled);
        requests.setEnabled(state.enabled);
        if (lifecycle.open)
            return;
        const auto initial = lifecycle.pending.isEmpty() ? QString{}
            : FolderRequests::locations(lifecycle.pending.constFirst(), false).firstKey();
        if (!state.enabled || !createWindow(initial)) {
            application.exit(1);
            return;
        }
        lifecycle.showSecret = [&] {
            if (!authority.state().enabled || !authority.state().available || windows.isEmpty())
                return;
            auto *win = windows.last();
            if (!win->property("lifecycleBlocked").toBool()) {
                win->show();
                win->requestActivate();
                QMetaObject::invokeMethod(win, "showSecretFolder", Qt::QueuedConnection);
            }
        };
        if (lifecycle.secretRequested)
            lifecycle.showSecret();
        lifecycle.open = [&](const QString &path, const QStringList &names, bool properties, bool fresh) {
            if (!authority.state().enabled || !authority.state().available || !path.startsWith('/'))
                return;
            const auto reveal = [&](QWindow *window) {
                QVariant accepted;
                return window && QMetaObject::invokeMethod(window, "reveal", Q_RETURN_ARG(QVariant, accepted),
                    Q_ARG(QVariant, path), Q_ARG(QVariant, names), Q_ARG(QVariant, properties)) && accepted.toBool();
            };
            auto *win = fresh || windows.isEmpty() ? nullptr : windows.last();
            if (win && win->property("lifecycleBlocked").toBool())
                return;
            // A busy or full workspace must keep its existing tabs intact.
            if (!reveal(win)) {
                win = createWindow(path);
                if (!reveal(win))
                    return;
            }
            win->show();
            win->requestActivate();
        };
        if (DocumentOpener::isDirectoryHandler()
            && bus.registerObject("/org/freedesktop/FileManager1", &requests, QDBusConnection::ExportAllSlots))
            bus.registerService("org.freedesktop.FileManager1");
        for (const auto &request : std::exchange(lifecycle.pending, {}))
            lifecycle.OpenLocations(request);
    });
    QTimer::singleShot(15000, &application, [&] {
        if (engine.rootObjects().isEmpty())
            application.exit(1);
    });
    authority.start();
    return application.exec();
}

#include "main.moc"
