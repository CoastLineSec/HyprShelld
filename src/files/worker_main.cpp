#include "application/first_party_application_gate.h"
#include "application/session_bus_peer.h"
#include "drive_dispatch.h"
#include "drive_schedule.h"
#include "transfer_queue.h"

#include <QCoreApplication>
#include <QDBusConnectionInterface>
#include <QDBusContext>
#include <QFutureWatcher>
#include <QJsonDocument>
#include <QTimer>
#include <QtConcurrentRun>

namespace HyprShelld {
class TransferLifecycle final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.Files1")
public:
    explicit TransferLifecycle(QDBusConnection bus) : bus_(std::move(bus))
    {
        idle_.setSingleShot(true);
        connect(&idle_, &QTimer::timeout, this, [this] {
            if (!pending_ && !local_.isRunning() && !checking_)
                QCoreApplication::exit(local_.result());
        });
        connect(&local_, &QFutureWatcher<int>::finished, this, [this] {
            if (!pending_)
                idle_.start(1300);
        });
    }

    void checkSchedule()
    {
        if (!Drives::scheduled())
            return;
        checking_ = true;
        auto *conditions = new SyncConditionsMonitor(QDBusConnection::systemBus(), this);
        conditions->start();
        connect(conditions, &SyncConditionsMonitor::changed, this, [this, conditions] {
            if (background_ && !Drives::eligible(conditions->conditions()))
                *background_ = true;
        });
        QTimer::singleShot(2000, this, [this, conditions] {
            if (pending_ || !Drives::eligible(conditions->conditions())) {
                checking_ = false;
                idle_.start(1300);
                return;
            }
            auto *watch = new QFutureWatcher<void>(this);
            background_ = std::make_shared<std::atomic_bool>(false);
            connect(watch, &QFutureWatcher<void>::finished, this, [this, watch] {
                watch->deleteLater();
                checking_ = false;
                background_.reset();
                idle_.start(1300);
            });
            watch->setFuture(QtConcurrent::run([bus = bus_, stop = background_] {
                const auto state = readApplicationAvailability(FirstPartyApplication::Files, bus);
                if (state.available && state.enabled)
                    Drives::synchronize(*stop);
            }));
        });
    }

    void drain()
    {
        if (local_.isRunning())
            return;
        local_.setFuture(QtConcurrent::run([bus = bus_] {
            const auto state = readApplicationAvailability(FirstPartyApplication::Files, bus);
            if (!state.available)
                return 1;
            return state.enabled ? runTransferWorker() : 0;
        }));
    }

public slots:
    bool PrepareDisable() { return false; }
    void CancelDisable() {}
    void Wake() { if (allowed()) drain(); }
    void CancelDrive(const QString &id)
    {
        if (pending_ && allowed() && id == requestId_)
            *pending_ = true;
    }
    QByteArray Drive(const QString &id, const QByteArray &packet)
    {
        if (!allowed() || pending_ || id.isEmpty() || id.size() > 64 || packet.size() > 65536) {
            if (calledFromDBus())
                sendErrorReply(QDBusError::Failed, tr("Drive busy or unavailable."));
            return {};
        }
        const auto envelope = QJsonDocument::fromJson(packet).toVariant().toMap();
        const auto drive = envelope.value("drive").toMap();
        const auto request = envelope.value("request").toMap();
        const auto reply = message();
        setDelayedReply(true);
        pending_ = std::make_shared<std::atomic_bool>(false);
        requestId_ = id;
        idle_.stop();
        auto *task = new QFutureWatcher<QVariantMap>(this);
        connect(task, &QFutureWatcher<QVariantMap>::finished, this, [this, task, reply] {
            task->deleteLater();
            auto bytes = QJsonDocument::fromVariant(task->result()).toJson(QJsonDocument::Compact);
            if (bytes.size() > 16 * 1024 * 1024)
                bytes.clear();
            bus_.send(reply.createReply(QVariantList{bytes}));
            pending_.reset();
            drain();
        });
        task->setFuture(QtConcurrent::run([drive, request, stop = pending_, bus = bus_] {
            const auto state = readApplicationAvailability(FirstPartyApplication::Files, bus);
            if (!state.available || !state.enabled)
                return QVariantMap{};
            return Drives::dispatch(drive, request, *stop);
        }));
        return {};
    }
private:
    bool allowed() const
    {
        return calledFromDBus() && bus_.interface()
            && bus_.interface()->serviceOwner(filesBus).value() == message().service()
            && isSessionBusPeer(bus_, message().service(), "hyprshelld-files.service", HYPRSHELLD_FILES_PATH);
    }
    QDBusConnection bus_;
    QTimer idle_;
    QFutureWatcher<int> local_;
    QString requestId_;
    std::shared_ptr<std::atomic_bool> pending_, background_;
    bool checking_ = false;
};
}

int main(int argc, char **argv)
{
    using namespace HyprShelld;
    if (argc != 1)
        return 2;
    QCoreApplication app(argc, argv);
    auto bus = QDBusConnection::sessionBus();
    TransferLifecycle lifecycle(bus);
    if (!bus.registerObject(filesEnginePath, &lifecycle, QDBusConnection::ExportAllSlots)
        || !bus.registerService(filesEngineBus))
        return 1;
    lifecycle.checkSchedule();
    lifecycle.drain();
    return app.exec();
}

#include "worker_main.moc"
