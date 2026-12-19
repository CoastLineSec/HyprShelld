#include "contact_store.h"
#include "sync_schedule.h"
#include <QFileInfo>
#include <QSet>
#include "protocol.h"
#include "application/first_party_application_gate.h"
#include "application/session_bus_peer.h"
#include "component/strict_json.h"

#include <QCoreApplication>
#include <QDBusConnectionInterface>
#include <QDBusContext>
#include <QDBusServiceWatcher>
#include <QStandardPaths>
#include <QFutureWatcher>
#include <QtConcurrentRun>
#include <QTimer>
#include <sys/stat.h>

namespace HyprShelld::Contacts {

namespace {
constexpr auto accountsBus = "org.hyprshelld.Accounts1";
constexpr auto addressPath = "/org/hyprshelld/Accounts1/Contacts";
constexpr auto addressInterface = "org.hyprshelld.Accounts.Contacts1";

QVariantMap accountOperation(const QVariantMap &request)
{
    auto bus = QDBusConnection::sessionBus();
    auto *registry = bus.interface();
    const auto unavailable = failure(QObject::tr("Online Accounts did not confirm the result. Sync again to check the server."));
    if (!registry || !registry->startService(accountsBus).isValid())
        return unavailable;
    const auto owner = registry->serviceOwner(accountsBus).value();
    if (!isSessionBusPeer(bus,owner,"hyprshelld-accountsd.service",HYPRSHELLD_ACCOUNTSD_PATH))
        return unavailable;
    auto call = QDBusMessage::createMethodCall(owner,addressPath,addressInterface,"Transfer");
    call.setAutoStartService(false);
    call << encode(request);
    const auto reply = bus.call(call,QDBus::Block,60000);
    if (reply.type()!=QDBusMessage::ReplyMessage || reply.signature()!="ay" ||
        reply.service()!=owner || registry->serviceOwner(accountsBus).value()!=owner)
        return unavailable;
    const auto result = Components::parseStrictJsonObject(reply.arguments().first().toByteArray(),{responseLimit,24});
    if (!result || !result.value->value("ok").isBool()) return unavailable;
    return result.value->toVariantMap();
}
} // namespace

class Engine final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.Contacts1")

public:
    explicit Engine(ApplicationAvailabilityObserver &authority, const QString &directory)
        : authority_(authority), store_(directory), directory_(directory),
          monitor_(QDBusConnection::systemBus())
    {
        disableTimeout_.setSingleShot(true);
        connect(&disableTimeout_, &QTimer::timeout, &authority_,
                &ApplicationAvailabilityObserver::refresh);
        timer_.setInterval(30000);
        connect(&timer_, &QTimer::timeout, this, &Engine::checkSchedule);
        connect(&monitor_, &SyncConditionsMonitor::changed, this, &Engine::checkSchedule);
        idle_.setInterval(120000);
        connect(&idle_, &QTimer::timeout, this, [this] {
            if (!sharing_ && !working_ && !timer_.isActive())
                qApp->quit();
        });
        auto *mail = new QDBusServiceWatcher(emaildBus, QDBusConnection::sessionBus(),
                                            QDBusServiceWatcher::WatchForOwnerChange, this);
        connect(mail, &QDBusServiceWatcher::serviceOwnerChanged, this,
                [this](const QString &, const QString &oldOwner) {
            if (oldOwner == subscriber_) {
                subscriber_.clear();
                sharing_ = false;
            }
        });
        connect(&authority_, &ApplicationAvailabilityObserver::changed, this, &Engine::invalidate);
        auto bus=QDBusConnection::sessionBus();
        bus.connect(accountsBus,addressPath,addressInterface,"Changed",this,SLOT(accountsChanged()));
        auto *accounts = new QDBusServiceWatcher(accountsBus,bus,QDBusServiceWatcher::WatchForOwnerChange,this);
        connect(accounts,&QDBusServiceWatcher::serviceOwnerChanged,this,
                [this](const QString &,const QString &old,const QString &current) {
            if (!old.isEmpty()) {
                store_.setOnlineReady(false);
                invalidate();
            }
            if (!current.isEmpty()) accountsChanged();
        });
        connect(&authority_, &ApplicationAvailabilityObserver::changed, this, [this] {
            if (!started_ && authority_.state().enabled && authority_.state().available) {
                started_=true;
                QTimer::singleShot(0,this,&Engine::accountsChanged);
            }
        });
        idle_.start();
    }

public slots:
    QByteArray Request(const QByteArray &operation)
    {
        if (!calledFromDBus() || !connection().interface()
            || connection().interface()->serviceOwner(contactsdBus).value() != message().service()
            || !isSessionBusPeer(connection(), message().service(), "hyprshelld-contacts.service",
                                 HYPRSHELLD_CONTACTS_PATH))
            return {};
        if (disableTimeout_.isActive() || !authority_.state().available || !authority_.state().enabled)
            return encode(failure(tr("Contacts is unavailable. Check Shell Applications and try again.")));
        idle_.start();
        const auto parsed = Components::parseStrictJsonObject(operation, {requestLimit, 12});
        if (!parsed)
            return encode(failure(tr("Invalid contact request.")));
        const auto action = parsed.value->value("action").toString();
        if (action=="books" || action=="createGroup" || action=="sync" || action.endsWith("Online") || action=="onlineGrants") {
            if (working_) {
                if (action=="books" && background_ && !scheduledTransfer_ && waiting_.isEmpty()) {
                    setDelayedReply(true);
                    waiting_.append(message());
                    return {};
                }
                return encode(failure(tr("An address book is updating. Try again shortly.")));
            }
            setDelayedReply(true);
            waiting_.append(message());
            runOnline(parsed.value->toVariantMap(),false);
            return {};
        }
        const auto result = store_.request(parsed.value->toVariantMap());
        if (result.value("ok").toBool() && (action == "save" || action == "trash" || action == "restore"
            || action == "shareEmail" || action == "restoreBackup" || action == "import"))
            invalidate();
        const auto reply = encode(result);
        return reply.size() <= responseLimit ? reply : encode(failure(tr("Contact result is too large.")));
    }

    QByteArray EmailSuggestions(const QString &profile, bool revoke)
    {
        if (!calledFromDBus() || !connection().interface()
            || connection().interface()->serviceOwner(emaildBus).value() != message().service()
            || !isSessionBusPeer(connection(), message().service(), "hyprshelld-email.service",
                                 HYPRSHELLD_EMAIL_PATH)
            || disableTimeout_.isActive() || !authority_.state().available || !authority_.state().enabled)
            return {};
        idle_.start();
        subscriber_ = message().service();
        const auto result = store_.emailSuggestions(profile, revoke);
        sharing_ = result.value("granted").toBool();
        if (revoke && result.value("ok").toBool())
            invalidate();
        return encode(result);
    }

    bool PrepareDisable()
    {
        if (!configCaller() || working_)
            return false;
        // A failed configuration transaction may never send CancelDisable.
        disableTimeout_.start(15000);
        invalidate();
        return true;
    }

    void CancelDisable()
    {
        if (configCaller()) {
            disableTimeout_.stop();
            invalidate();
        }
    }

private slots:
    void accountsChanged()
    {
        store_.setOnlineReady(false);
        invalidate();
        if (!authority_.state().enabled || disableTimeout_.isActive())
            return;
        if (working_) {
            refreshPending_=true;
            return;
        }
        runOnline({{"action","books"}},true);
    }

private:
    void checkSchedule()
    {
        if (working_ || !timer_.isActive() || disableTimeout_.isActive() ||
            !authority_.state().available || !authority_.state().enabled)
            return;
        if (retryStatus_) {
            accountsChanged();
            return;
        }
        const auto now = QDateTime::currentMSecsSinceEpoch();
        const auto key = nextRefresh(books_, monitor_.conditions(), retryAfter_, now);
        if (key.isEmpty())
            return;
        // A provider outage must not wake a tight retry loop or starve a
        // second book. Device changes can trigger checks between timer ticks.
        retryAfter_[key] = now + 15 * 60000;
        runOnline({{"action","sync"},{"key",key},{"automatic",true}},true);
    }

    void updateSchedule(const QVariantMap &result)
    {
        retryStatus_ = !result.value("ok").toBool();
        books_ = result.value("books").toList();
        bool needed = retryStatus_ && QFileInfo::exists(directory_ + "/background");
        QSet<QString> live;
        for (const auto &entry: std::as_const(books_)) {
            const auto book = entry.toMap();
            if (book.value("intervalMinutes").toInt()>0 && !book.value("removed").toBool()) {
                needed = true;
                live.insert(book.value("key").toString());
            }
        }
        if (!retryStatus_)
            retryAfter_.removeIf([&live](QHash<QString,qint64>::iterator it){
                return !live.contains(it.key());
            });
        if (!needed) {
            timer_.stop();
            return;
        }
        timer_.start();
        monitor_.start();
        if (!retryStatus_)
            QTimer::singleShot(0, this, &Engine::checkSchedule);
    }

    void runOnline(const QVariantMap &request, bool background)
    {
        working_=true;
        background_=background;
        scheduledTransfer_=background && request.value("action")=="sync";
        auto *job=new QFutureWatcher<QVariantMap>(this);
        connect(job,&QFutureWatcher<QVariantMap>::finished,this,[this,job,request] {
            auto result=job->future().takeResult();
            job->deleteLater();
            const auto action=request.value("action").toString();
            if (action=="books" && !refreshPending_) {
                store_.setOnlineReady(result.value("ok").toBool());
                updateSchedule(result);
            }
            if (action=="sync" || action=="preferencesOnline")
                refreshPending_=true;
            auto bus=QDBusConnection::sessionBus();
            if (!authority_.state().enabled || !authority_.state().available)
                result=failure(tr("Contacts is unavailable."));
            auto bytes=encode(result);
            if (bytes.size()>responseLimit) bytes=encode(failure(tr("Choose a smaller page of contacts.")));
            for (const auto &call:std::as_const(waiting_))
                bus.send(call.createReply(QVariant(bytes)));
            waiting_.clear();
            working_=false;
            if (action!="listOnline" && action!="onlineGrants")
                invalidate();
            if (background_ && !refreshPending_ && bus.interface()) {
                const auto app = bus.interface()->serviceOwner(contactsdBus).value();
                if (!app.isEmpty())
                    bus.send(QDBusMessage::createTargetedSignal(app,enginePath,engineName,"BooksChanged"));
            }
            if (std::exchange(refreshPending_,false)) accountsChanged();
        });
        job->setFuture(QtConcurrent::run([dir=directory_,request] {
            ContactStore worker(dir);
            return worker.online(request,accountOperation);
        }));
    }

    void invalidate()
    {
        if (subscriber_.isEmpty())
            return;
        auto bus = QDBusConnection::sessionBus();
        bus.send(QDBusMessage::createTargetedSignal(subscriber_, enginePath, engineName,
                                                    "EmailSuggestionsChanged"));
    }

    bool configCaller() const
    {
        return calledFromDBus() && connection().interface()
            && connection().interface()->serviceOwner("org.hyprshelld.Config1").value()
                == message().service();
    }
    ApplicationAvailabilityObserver &authority_;
    ContactStore store_;
    QTimer disableTimeout_;
    QTimer idle_;
    QString directory_;
    SyncConditionsMonitor monitor_;
    QTimer timer_;
    QVariantList books_;
    QHash<QString,qint64> retryAfter_;
    bool retryStatus_=false, scheduledTransfer_=false;
    QList<QDBusMessage> waiting_;
    bool started_=false, working_=false, background_=false, refreshPending_=false;
    QString subscriber_;
    bool sharing_ = false;
};

} // namespace HyprShelld::Contacts

int main(int argc, char **argv)
{
    using namespace HyprShelld;
    using namespace HyprShelld::Contacts;
    ::umask(0077);
    QCoreApplication app(argc, argv);
    auto bus = QDBusConnection::sessionBus();
    const auto base = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    if (!bus.isConnected() || base.isEmpty())
        return 1;
    ApplicationAvailabilityObserver authority(FirstPartyApplication::Contactsd, bus);
    Engine engine(authority, base + "/hyprshelld/contactsd");
    bool published = false;
    QObject::connect(&authority, &ApplicationAvailabilityObserver::changed, &app, [&] {
        if (!authority.state().available)
            return;
        if (!authority.state().enabled) {
            app.quit();
            return;
        }
        if (!published) {
            published = bus.registerObject(enginePath, &engine, QDBusConnection::ExportAllSlots)
                && bus.registerService(engineName);
            if (!published)
                app.exit(1);
        }
    });
    QTimer::singleShot(15000, &app, [&] {
        if (!published)
            app.exit(1);
    });
    authority.start();
    return app.exec();
}

#include "main.moc"
