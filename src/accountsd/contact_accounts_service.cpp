#include "contact_accounts_service.h"

#include "application/session_bus_peer.h"
#include "carddav_provider.h"
#include "component/strict_json.h"
#include "contactsd/protocol.h"

#include <QDBusConnectionInterface>

namespace HyprShelld::Accounts {
namespace {
constexpr qsizetype transferLimit = 16 * 1024 * 1024;
QByteArray failure(const QString &text, const QString &code = "invalid")
{
    return Contacts::encode({{"ok", false}, {"error", text}, {"code", code}});
}
}

ContactAccountsService::ContactAccountsService(QDBusConnection bus, const QString &path,
                                               std::shared_ptr<CredentialVault> vault)
    : bus_(std::move(bus)), accounts_(path, std::move(vault), cardDav)
{
    worker_.setMaxThreadCount(1);
    deadline_.setSingleShot(true);
    expiry_.setSingleShot(true);
    owners_.setConnection(bus_);
    owners_.setWatchMode(QDBusServiceWatcher::WatchForUnregistration);
    connect(&owners_, &QDBusServiceWatcher::serviceUnregistered, this, [this](const QString &name) {
        if (active_ && activeOwner_ == name)
            active_->cancel();
        if (name == discoveryOwner_) {
            discoveryOwner_.clear();
            if (!active_)
                accounts_.forgetDiscovery();
        }
    });
    connect(&deadline_, &QTimer::timeout, this, [this] {
        if (active_)
            active_->cancel();
    });
    connect(&expiry_, &QTimer::timeout, this, [this] {
        discoveryOwner_.clear();
        if (!active_)
            accounts_.forgetDiscovery();
    });
}

ContactAccountsService::~ContactAccountsService()
{
    if (active_)
        active_->cancel();
    worker_.waitForDone();
}

bool ContactAccountsService::dependsOn(const QString &account) const
{
    // A connect may publish its journal and replace the grant between reads.
    return connecting_ || activeId_ == account || accounts_.dependsOn(account);
}

bool ContactAccountsService::admitted(const QString &owner, bool settings) const
{
    if (settings)
        return isSessionBusPeer(bus_, owner, nullptr, HYPRSHELLD_SETTINGS_PATH);
    return bus_.interface() && bus_.interface()->serviceOwner(Contacts::engineName).value() == owner
        && isSessionBusPeer(bus_, owner, "hyprshelld-contactsd.service", HYPRSHELLD_CONTACTSD_PATH);
}

QByteArray ContactAccountsService::Manage(const QByteArray &request) { return receive(request, true); }
QByteArray ContactAccountsService::Transfer(const QByteArray &request) { return receive(request, false); }

QByteArray ContactAccountsService::receive(const QByteArray &request, bool settings)
{
    if (!calledFromDBus() || !admitted(message().service(), settings))
        return {};
    const auto parsed = Components::parseStrictJsonObject(request, {settings ? 512 * 1024 : transferLimit, 12});
    if (!parsed)
        return failure(tr("Invalid address book request."));
    const auto action = parsed.value->value("action").toString();
    if (action == "status")
        return Contacts::encode(accounts_.status());
    Call call{message(), settings, parsed.value->toVariantMap()};
    if (active_) {
        if (!settings || managing_ || pending_ || call.request.value("id") != activeId_
            || (action != "pause" && action != "remove" && action != "select"))
            return failure(tr("Another address book operation is running. Try again."), "busy");
        // The mutation can acknowledge success only after the provider stops.
        setDelayedReply(true);
        pending_ = std::move(call);
        active_->cancel();
        return {};
    }
    setDelayedReply(true);
    start(std::move(call));
    return {};
}

void ContactAccountsService::start(Call call)
{
    const auto owner = call.message.service();
    const auto action = call.request.value("action").toString();
    activeOwner_ = owner;
    activeId_ = call.request.value("id", call.request.value("accountId")).toString();
    managing_ = call.settings;
    connecting_ = call.settings && action == "connect";
    owners_.setWatchedServices(discoveryOwner_.isEmpty() || discoveryOwner_ == owner
        ? QStringList{owner} : QStringList{owner, discoveryOwner_});
    active_ = std::make_shared<ContactCancellation>();
    deadline_.start(45000);
    worker_.start([this, call = std::move(call), cancel = active_] {
        const auto reply = accounts_.request(call.message.service(), call.settings, call.request, *cancel);
        QMetaObject::invokeMethod(this, [this, call, reply] { finished(call, reply); }, Qt::QueuedConnection);
    });
}

void ContactAccountsService::finished(const Call &call, const QVariantMap &reply)
{
    deadline_.stop();
    const auto action = call.request.value("action").toString();
    const bool live = admitted(activeOwner_, call.settings);
    const bool ok = reply.value("ok").toBool();
    if (call.settings && action == "discover") {
        discoveryOwner_ = ok && live && !active_->stopped ? activeOwner_ : QString{};
        expiry_.start(300000);
    } else if (call.settings && ok && (action == "connect" || action == "cancel")) {
        discoveryOwner_.clear();
        expiry_.stop();
    }
    if (discoveryOwner_.isEmpty())
        accounts_.forgetDiscovery();
    owners_.setWatchedServices(discoveryOwner_.isEmpty() ? QStringList{} : QStringList{discoveryOwner_});
    if (live) {
        auto result = Contacts::encode(reply);
        if (result.size() > transferLimit)
            result = failure(tr("This address book is too large to synchronize safely."), "incomplete");
        bus_.send(call.message.createReply(QVariant(result)));
    }
    active_.reset();
    activeOwner_.clear();
    activeId_.clear();
    connecting_ = managing_ = false;
    if ((call.settings && (action == "connect" || action == "remove" || action == "pause" || action == "select"))
        || (ok && action == "pull"))
        emit Changed();
    if (pending_) {
        auto next = std::move(*pending_);
        pending_.reset();
        if (admitted(next.message.service(), true))
            start(std::move(next));
    }
}

} // namespace HyprShelld::Accounts
