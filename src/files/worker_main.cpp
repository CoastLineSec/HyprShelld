#include "application/first_party_application_gate.h"
#include "transfer_queue.h"

#include <QCoreApplication>
#include <QFutureWatcher>
#include <QtConcurrentRun>

namespace HyprShelld {
// The worker owns its name only while draining the journal. Configd can
// disable Files once the current operation has stopped and the name is gone.
class TransferLifecycle final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.Files1")

public slots:
    bool PrepareDisable() { return false; }
    void CancelDisable() {}
};
}

int main(int argc, char **argv)
{
    using namespace HyprShelld;
    if (argc != 1)
        return 2;
    QCoreApplication app(argc, argv);
    auto bus = QDBusConnection::sessionBus();
    TransferLifecycle lifecycle;
    if (!bus.registerObject(filesEnginePath, &lifecycle, QDBusConnection::ExportAllSlots)
        || !bus.registerService(filesEngineBus))
        return 1;

    QFutureWatcher<int> worker;
    QObject::connect(&worker, &QFutureWatcher<int>::finished, &app, [&] {
        app.exit(worker.result());
    });
    worker.setFuture(QtConcurrent::run([bus] {
        const auto state = readApplicationAvailability(FirstPartyApplication::Files, bus);
        if (!state.available)
            return 1;
        return state.enabled ? runTransferWorker() : 0;
    }));
    return app.exec();
}

#include "worker_main.moc"
