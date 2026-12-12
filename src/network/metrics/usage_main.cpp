#include "network_usage_store.h"
#include <QCoreApplication>
#include <QDebug>
#include <QSocketNotifier>
#include <csignal>
#include <sys/signalfd.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const bool pruneOnly = app.arguments().size() == 2 && app.arguments().at(1) == u"--prune";
    if (app.arguments().size() != 1 && !pruneOnly)
        return 2;
    HyprShelld::NetworkUsageStore store;
    if (!store.prune()) {
        qWarning() << store.error();
        return 1;
    }
    if (pruneOnly)
        return 0;

    sigset_t signalsToWatch;
    sigemptyset(&signalsToWatch);
    sigaddset(&signalsToWatch, SIGTERM);
    sigaddset(&signalsToWatch, SIGINT);
    if (sigprocmask(SIG_BLOCK, &signalsToWatch, nullptr) < 0)
        return 1;
    int fd = signalfd(-1, &signalsToWatch, SFD_CLOEXEC | SFD_NONBLOCK);
    if (fd < 0)
        return 1;
    QSocketNotifier stop(fd, QSocketNotifier::Read);
    QObject::connect(&stop, &QSocketNotifier::activated, &app, &QCoreApplication::quit);
    HyprShelld::NetworkSampleSource source;
    QObject::connect(&source, &HyprShelld::NetworkSampleSource::sample, &app,
        [&](qint64 time, int interval, const HyprShelld::NetworkCountersByName &rows) {
            if (!store.observe(time, interval, rows)) {
                qWarning() << store.error();
                app.exit(1);
            }
        });
    QObject::connect(
        &source, &HyprShelld::NetworkSampleSource::interrupted, &app, [&] { store.interrupt(); });
    QTimer flush;
    QObject::connect(&flush, &QTimer::timeout, &app, [&] {
        if (!store.flush()) {
            qWarning() << store.error();
            app.exit(1);
        }
    });
    flush.start(10000);
    source.setDemand(true);
    const int code = app.exec();
    close(fd);
    return store.flush() ? code : 1;
}
