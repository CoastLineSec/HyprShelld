#include "idle_process.h"
#include <QCoreApplication>
#include <QTextStream>

int main(int argc, char **argv)
{
    QCoreApplication application(argc, argv);
    if (application.arguments().size() != 2 || application.arguments()[1] != u"--run") {
        QTextStream(stderr) << "This is the internal HyprShelld automatic-locking unit entrypoint. Use Settings → Lock & Login.\n";
        return EXIT_FAILURE;
    }
    return HyprShelld::runIdleProcess({QStringLiteral(HYPRSHELLD_HYPRIDLE_EXECUTABLE),
        QStringLiteral(HYPRSHELLD_LOCK_EXECUTABLE)}, QDBusConnection::sessionBus());
}
