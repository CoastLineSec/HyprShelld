#include "lock_process.h"
#include "lock_request.h"

#include <QCoreApplication>
#include <QTextStream>

int main(int argc, char **argv)
{
    QCoreApplication application(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("hyprshelld-lock"));
    const auto arguments = application.arguments();
    if (arguments.size() == 2 && arguments[1] == u"--help") {
        QTextStream(stdout) << "Usage: hyprshelld-lock\n"
            "Request the HyprShelld lock screen through its fixed systemd user unit.\n"
            "A successful request is not confirmation that the session is locked.\n"
            "The --run entrypoint is reserved for that unit.\n";
        return EXIT_SUCCESS;
    }
    if (arguments.size() == 2 && arguments[1] == u"--run") {
        return HyprShelld::runLockProcess({QStringLiteral(HYPRSHELLD_HYPRLOCK_EXECUTABLE),
            QStringLiteral(HYPRSHELLD_LOCK_PREPARE_EXECUTABLE), QStringLiteral(HYPRSHELLD_LOCK_FALLBACK_CONFIG),
            QStringLiteral(HYPRSHELLD_NATIVE_HYPRLOCK_EXECUTABLE), QStringLiteral(HYPRSHELLD_LOCK_CONTROL_EXECUTABLE)});
    }
    if (arguments.size() != 1) {
        QTextStream(stderr) << "Usage: hyprshelld-lock [--help]\n";
        return EXIT_FAILURE;
    }
    HyprShelld::LockRequest request(QDBusConnection::sessionBus());
    QObject::connect(&request, &HyprShelld::LockRequest::requestFinished, &application,
        [&](bool accepted) {
            QTextStream(accepted ? stdout : stderr)
                << (accepted ? QStringLiteral("Lock request accepted; locking is not yet confirmed.") : request.errorText()) << '\n';
            application.exit(accepted ? EXIT_SUCCESS : EXIT_FAILURE);
        });
    request.requestLock();
    return application.exec();
}
