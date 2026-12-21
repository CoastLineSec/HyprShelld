#include "editor_tabs.h"
#include "note_preview.h"
#include "note_accounts_client.h"
#include "application/first_party_application_lifecycle.h"
#include "application/session_bus_peer.h"

#include <QDBusConnectionInterface>
#include <QDBusReply>
#include <QDBusServiceWatcher>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QSocketNotifier>
#include <QTextStream>
#include <QTimer>

#include <csignal>
#include <sys/signalfd.h>
#include <unistd.h>

namespace HyprShelld {
namespace {

constexpr auto app = FirstPartyApplication::Notepadd;

bool validPath(const QString &path)
{
    const auto bytes = QFile::encodeName(path);
    return path.startsWith('/') && path.size() > 1 && !path.contains(QChar::Null)
        && bytes.size() < 4096 && QFile::decodeName(bytes) == path && path == QDir::cleanPath(path);
}

enum class Request { Window, File, ScratchPad, SaveScratchPad };

bool launch(Request request, const QString &file, QString &error)
{
    const auto bus = QDBusConnection::sessionBus();
    QDBusServiceWatcher watcher(notepaddBus, bus, QDBusServiceWatcher::WatchForRegistration);
    QEventLoop waiting;
    QObject::connect(&watcher, &QDBusServiceWatcher::serviceRegistered, &waiting, &QEventLoop::quit);
    if (!launchFirstPartyApplication(app, bus, error))
        return false;
    if (request == Request::Window)
        return true;

    auto owner = bus.interface()->serviceOwner(notepaddBus);
    if (!owner.isValid()) {
        QTimer::singleShot(10000, &waiting, &QEventLoop::quit);
        waiting.exec();
        owner = bus.interface()->serviceOwner(notepaddBus);
    }
    if (!owner.isValid() || !isSessionBusPeer(bus, owner.value(),
            firstPartyApplicationDescriptor(app).systemdUnit, HYPRSHELLD_NOTEPADD_INSTALL_PATH)) {
        error = QObject::tr("Could not verify the Notepadd window.");
        return false;
    }

    auto call = QDBusMessage::createMethodCall(owner.value(), notepaddPath, notepaddBus,
        request == Request::File ? "OpenFile" : "OpenScratchPad");
    if (request == Request::File)
        call << file;
    else
        call << (request == Request::SaveScratchPad);
    const QDBusReply<bool> reply = bus.call(call, QDBus::Block, 12000);
    if (reply.isValid() && reply.value())
        return true;
    error = QObject::tr("Notepadd could not open the document. Check the editor and try again.");
    return false;
}

int command(int argc, char **argv)
{
    int count = 1;
    QCoreApplication application(count, argv);
    const bool scratch = argc == 2 && QByteArrayView(argv[1]) == "--scratch-pad";
    const bool saveScratch = argc == 2 && QByteArrayView(argv[1]) == "--save-scratch-pad";
    const bool separator = argc > 1 && QByteArrayView(argv[1]) == "--";
    const int first = separator || scratch || saveScratch ? 2 : 1;
    if (argc > first + 1 || (first == 1 && argc > 1 && argv[1][0] == '-')) {
        QTextStream(stdout) << "Usage: hyprshelld-notepadd [--] [FILE] | --scratch-pad | --save-scratch-pad\n";
        return argc == 2 && QByteArrayView(argv[1]) == "--help" ? 0 : 2;
    }
    QString file;
    if (argc > first) {
        const auto name = QFile::decodeName(argv[first]);
        file = QDir::cleanPath(QDir::current().absoluteFilePath(name));
        if (name.isEmpty() || name.contains("://") || name.startsWith("//")
            || QFile::encodeName(name) != argv[first] || !validPath(file)) {
            QTextStream(stderr) << "Choose a local file.\n";
            return 2;
        }
    }
    QString error;
    const auto request = scratch ? Request::ScratchPad : saveScratch ? Request::SaveScratchPad
        : file.isEmpty() ? Request::Window : Request::File;
    if (launch(request, file, error))
        return 0;
    QTextStream(stderr) << error << Qt::endl;
    return 1;
}

} // namespace

class NotepaddLifecycle final : public FirstPartyApplicationLifecycle {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.Notepadd1")
public:
    explicit NotepaddLifecycle(ApplicationAvailabilityObserver *observer)
        : FirstPartyApplicationLifecycle(app, observer)
    {
        deadline_.setSingleShot(true);
        connect(&deadline_, &QTimer::timeout, this, [this] { finish(false); });
        connect(this, &FirstPartyApplicationLifecycle::activationReady, this, [this](QObject *window) {
            if (!deadline_.isActive())
                return;
            bool opened = false;
            const auto argument = pending_.arguments().first();
            const bool invoked = pending_.member() == "OpenScratchPad"
                ? QMetaObject::invokeMethod(window, "openScratchPad", Qt::DirectConnection,
                    Q_RETURN_ARG(bool, opened), Q_ARG(bool, argument.toBool()))
                : QMetaObject::invokeMethod(window, "openFile", Qt::DirectConnection,
                    Q_RETURN_ARG(bool, opened), Q_ARG(QUrl, QUrl::fromLocalFile(argument.toString())));
            finish(invoked && opened);
        });
        setBusyProbe([this] { return deadline_.isActive() || (window_ && window_->property("dialogOpen").toBool()); });
    }

    void attach(QObject *window)
    {
        window_ = window;
        connect(window, SIGNAL(unsavedChangesChanged()), this, SLOT(checkWindow()), Qt::QueuedConnection);
        connect(window, SIGNAL(dialogOpenChanged()), this, SLOT(checkWindow()), Qt::QueuedConnection);
        setWindow(window);
    }

public slots:
    bool OpenFile(const QString &path)
    {
        return validPath(path) && queueRequest();
    }

    bool OpenScratchPad(bool)
    {
        return queueRequest();
    }

private slots:
    void checkWindow() { reconcileWindow(); }

private:
    bool queueRequest()
    {
        if (!calledFromDBus() || !message().isReplyRequired() || deadline_.isActive()
            || !isSessionBusPeer(connection(), message().service(), nullptr, HYPRSHELLD_NOTEPADD_INSTALL_PATH))
            return false;
        setDelayedReply(true);
        pending_ = message();
        deadline_.start(10000);
        Activate();
        return true;
    }

    void finish(bool result)
    {
        deadline_.stop();
        QDBusConnection::sessionBus().send(pending_.createReply(QVariant(result)));
        pending_ = {};
        QTimer::singleShot(0, this, &NotepaddLifecycle::checkWindow);
    }

    QTimer deadline_;
    QDBusMessage pending_;
    QPointer<QObject> window_;
};
} // namespace HyprShelld

int main(int argc, char **argv)
{
    using namespace HyprShelld;
    if (argc != 2 || QByteArrayView(argv[1]) != "--run-service")
        return command(argc, argv);

    // Have the GUI thread flush pending edits on a normal session stop.
    // Mask the signal before Qt starts its worker threads.
    sigset_t stopSignals;
    sigemptyset(&stopSignals);
    sigaddset(&stopSignals, SIGTERM);
    if (::sigprocmask(SIG_BLOCK, &stopSignals, nullptr))
        return 1;
    const int stopFd = ::signalfd(-1, &stopSignals, SFD_CLOEXEC | SFD_NONBLOCK);
    if (stopFd < 0)
        return 1;
    QGuiApplication application(argc, argv);
    QSocketNotifier stop(stopFd, QSocketNotifier::Read);
    QObject::connect(&stop, &QSocketNotifier::activated, &application, [&] { application.exit(); });
    application.setApplicationName("io.github.CoastLineSec.HyprShelld.Notepadd");
    application.setDesktopFileName(application.applicationName());
    application.setApplicationDisplayName("Notepadd");
    application.setOrganizationName("CoastLineSec");
    QQuickStyle::setStyle("Basic");
    registerNotePreviewTypes();
    auto bus = QDBusConnection::sessionBus();
    ApplicationAvailabilityObserver authority(app, bus);
    NotepaddLifecycle lifecycle(&authority);
    if (!bus.isConnected() || !bus.registerObject(notepaddPath, &lifecycle, QDBusConnection::ExportAllSlots)
        || !bus.registerService(notepaddBus))
        return 1;

    EditorTabs tabs;
    NoteAccountsClient notes(*tabs.noteSync(), bus);
    QObject::connect(&application, &QCoreApplication::aboutToQuit, &tabs, &EditorTabs::flushRecovery);
    QObject::connect(&application, &QGuiApplication::applicationStateChanged, &tabs, [&](Qt::ApplicationState state) {
        if (state != Qt::ApplicationActive)
            tabs.flushRecovery();
    });
    QQmlApplicationEngine engine;
    QObject::connect(&authority, &ApplicationAvailabilityObserver::changed, &application, [&] {
        if (!engine.rootObjects().isEmpty() || !authority.state().available)
            return;
        if (!authority.state().enabled) {
            application.exit(1);
            return;
        }
        tabs.startRecovery();
        tabs.noteSync()->start();
        engine.setInitialProperties({{"tabs", QVariant::fromValue(&tabs)}});
        engine.loadFromModule("HyprShelld.Notepadd", "Main");
        if (engine.rootObjects().isEmpty())
            application.exit(1);
        else
            lifecycle.attach(engine.rootObjects().first());
    });
    QTimer::singleShot(15000, &application, [&] {
        if (engine.rootObjects().isEmpty())
            application.exit(1);
    });
    authority.start();
    const auto result = application.exec();
    stop.setEnabled(false);
    ::close(stopFd);
    return result;
}

#include "main.moc"
