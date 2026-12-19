#include "application/first_party_application_lifecycle.h"
#include "document_opener.h"
#include "file_model.h"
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
};
}

int main(int argc, char **argv)
{
    using namespace HyprShelld;
    constexpr auto app = FirstPartyApplication::Files;
    if (argc != 2 || QByteArrayView(argv[1]) != "--run-service") {
        int count = 1;
        QCoreApplication application(count, argv);
        if (argc != 1) {
            QTextStream(stdout) << "Usage: hyprshelld-files\n";
            return argc == 2 && QByteArrayView(argv[1]) == "--help" ? 0 : 2;
        }
        QString error;
        if (launchFirstPartyApplication(app, QDBusConnection::sessionBus(), error))
            return 0;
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
    DocumentOpener opener;
    FileActions actions;
    TransferQueue transfers;
    FileDetails details;
    FileRecovery recovery;
    transfers.setLauncher([bus] {
        auto start = QDBusMessage::createMethodCall("org.freedesktop.systemd1",
            "/org/freedesktop/systemd1", "org.freedesktop.systemd1.Manager", "StartUnit");
        start << QStringLiteral("hyprshelld-filesd.service") << QStringLiteral("fail");
        return QDBusReply<QDBusObjectPath>(bus.call(start, QDBus::Block, 1000)).isValid();
    });
    details.observe(&files, &recovery, &transfers);
    FilesLifecycle lifecycle(&authority);
    lifecycle.setBusyProbe([&] { return files.mutating() || opener.busy() || transfers.busy() || recovery.busy(); });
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
    QObject::connect(&authority, &ApplicationAvailabilityObserver::changed, &application, [&] {
        const auto &state = authority.state();
        if (!state.available)
            return;
        files.setEnabled(state.enabled);
        opener.setEnabled(state.enabled);
        actions.setEnabled(state.enabled);
        details.setEnabled(state.enabled);
        recovery.setEnabled(state.enabled);
        transfers.setEnabled(state.enabled);
        if (!engine.rootObjects().isEmpty())
            return;
        if (!state.enabled) {
            application.exit(1);
            return;
        }
        engine.setInitialProperties({{"files", QVariant::fromValue(&files)},
                                     {"opener", QVariant::fromValue(&opener)},
                                     {"actions", QVariant::fromValue(&actions)},
                                     {"details", QVariant::fromValue(&details)},
                                     {"recovery", QVariant::fromValue(&recovery)},
                                     {"transfers", QVariant::fromValue(&transfers)}});
        engine.loadFromModule("HyprShelld.Files", "Main");
        if (engine.rootObjects().isEmpty())
            application.exit(1);
        else
            lifecycle.setWindow(engine.rootObjects().first());
    });
    QTimer::singleShot(15000, &application, [&] {
        if (engine.rootObjects().isEmpty())
            application.exit(1);
    });
    authority.start();
    return application.exec();
}

#include "main.moc"
