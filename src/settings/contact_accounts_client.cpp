#include "contact_accounts_client.h"

#include "application/session_bus_peer.h"
#include "component/strict_json.h"

#include <QDBusConnectionInterface>
#include <QDBusPendingCallWatcher>
#include <QDesktopServices>
#include <QJsonDocument>
#include <QUrlQuery>
#include <QUuid>
#include <QtConcurrentRun>

namespace HyprShelld::Settings {
namespace {
using namespace Qt::StringLiterals;

const auto name = u"org.hyprshelld.Accounts1"_s;
const auto path = u"/org/hyprshelld/Accounts1/Contacts"_s;
const auto interface = u"org.hyprshelld.Accounts.Contacts1"_s;

QVariantMap failed(const QString &message)
{
    return {{u"ok"_s, false}, {u"error"_s, message}};
}

QString verifiedOwner(const QDBusConnection &bus)
{
    if (!bus.interface())
        return {};
    const auto owner = bus.interface()->serviceOwner(name).value();
    return isSessionBusPeer(bus, owner, "hyprshelld-accountsd.service", HYPRSHELLD_ACCOUNTSD_PATH)
        ? owner : QString{};
}

QDBusMessage manage(const QString &owner, const QByteArray &payload)
{
    auto call = QDBusMessage::createMethodCall(owner, path, interface, u"Manage"_s);
    call.setAutoStartService(false);
    call << payload;
    return call;
}
} // namespace

bool validContactsAuthorizationUrl(const QUrl &url, const QString &provider, bool writable)
{
    if (!url.isValid() || url.scheme() != u"https" || url.hasFragment())
        return false;
    const QUrlQuery query(url);
    const auto field = [&query](const QString &key) { return query.queryItemValue(key, QUrl::FullyDecoded); };
    const QUrl redirect(field(u"redirect_uri"_s), QUrl::StrictMode);
    const auto callbackHost = provider == u"microsoft" ? u"localhost:"_s : u"127.0.0.1:"_s;
    if (field(u"client_id"_s).isEmpty() || field(u"state"_s).isEmpty()
        || field(u"response_type"_s) != u"code" || field(u"code_challenge_method"_s) != u"S256"
        || field(u"code_challenge"_s).size() != 43 || !redirect.isValid() || redirect.port() <= 0
        || redirect.scheme() != u"http" || redirect.authority() != callbackHost + QString::number(redirect.port())
        || redirect.hasQuery() || redirect.hasFragment())
        return false;
    if (provider == u"microsoft") {
        const auto scope = writable ? u"openid profile email Contacts.ReadWrite offline_access"_s
                                    : u"openid profile email Contacts.Read offline_access"_s;
        return url.authority() == u"login.microsoftonline.com"
            && url.path(QUrl::FullyEncoded) == u"/common/oauth2/v2.0/authorize"
            && query.queryItems().size() == 10 && !field(u"nonce"_s).isEmpty()
            && field(u"response_mode"_s) == u"query" && field(u"prompt"_s) == u"select_account"
            && field(u"scope"_s) == scope && redirect.path(QUrl::FullyEncoded) == u"/hyprshelld/microsoft";
    }
    if (provider == u"google") {
        const auto scope = writable ? u"openid email https://www.googleapis.com/auth/contacts"_s
                                    : u"openid email https://www.googleapis.com/auth/contacts.readonly"_s;
        return url.authority() == u"accounts.google.com" && url.path(QUrl::FullyEncoded) == u"/o/oauth2/v2/auth"
            && query.queryItems().size() == 10 && !field(u"nonce"_s).isEmpty()
            && field(u"access_type"_s) == u"offline" && field(u"prompt"_s) == u"consent select_account"
            && field(u"scope"_s) == scope && redirect.path(QUrl::FullyEncoded) == u"/oauth2/callback";
    }
    return provider == u"fastmail-jmap" && url.authority() == u"api.fastmail.com"
        && url.path(QUrl::FullyEncoded) == u"/oauth/authorize" && query.queryItems().size() == 7
        && field(u"scope"_s) == u"urn:ietf:params:jmap:core urn:ietf:params:jmap:contacts"
        && redirect.path(QUrl::FullyEncoded) == u"/hyprshelld/fastmail";
}

ContactAccountsClient::ContactAccountsClient(QDBusConnection bus) : bus_(std::move(bus))
{
    bus_.connect(name, path, interface, u"Changed"_s, this, SLOT(changed()));
    bus_.connect(name, path, interface, u"AuthorizationRequired"_s, this,
                 SLOT(authorizationRequired(QString,QString,QDBusMessage)));
    connect(&watcher_, &QFutureWatcher<QString>::finished, this, &ContactAccountsClient::dispatch);
}

ContactAccountsClient::~ContactAccountsClient()
{
    cancelSignIn();
}

void ContactAccountsClient::changed()
{
    emit refreshNeeded();
}

bool ContactAccountsClient::request(const QVariantMap &operation)
{
    if (busy_)
        return false;
    auto request = operation;
    const auto provider = operation.value(u"provider"_s).toString();
    if (operation.value(u"action"_s) == u"discover"_s
        && (provider == u"fastmail-jmap" || provider == u"google" || provider == u"microsoft")) {
        provider_ = provider;
        writable_ = operation.value(u"writable"_s).toBool();
        requestId_ = QUuid::createUuid().toString(QUuid::WithoutBraces);
        request.insert(u"requestId"_s, requestId_);
    }
    payload_ = QJsonDocument::fromVariant(request).toJson(QJsonDocument::Compact);
    busy_ = true;
    emit busyChanged();
    watcher_.setFuture(QtConcurrent::run(verifiedOwner, bus_));
    return true;
}

void ContactAccountsClient::dispatch()
{
    // Use the unique owner throughout, including browser prompts and
    // cancellation. A replacement must never receive a pending password.
    owner_ = watcher_.result();
    if (owner_.isEmpty() || payload_.isEmpty() || payload_.size() > 512 * 1024 || !cancelled_.isEmpty()) {
        complete(failed(tr("Could not verify Online Accounts. Reload accounts and try again.")));
        return;
    }
    auto *call = new QDBusPendingCallWatcher(
        bus_.asyncCall(manage(owner_, payload_), requestId_.isEmpty() ? 55000 : 705000), this);
    payload_.clear();
    connect(call, &QDBusPendingCallWatcher::finished, this, [this, call] {
        call->deleteLater();
        const auto reply = call->reply();
        if (reply.type() == QDBusMessage::ReplyMessage && reply.service() == owner_
            && reply.signature() == u"ay" && bus_.interface() && bus_.interface()->serviceOwner(name).value() == owner_) {
            const auto parsed = Components::parseStrictJsonObject(reply.arguments().first().toByteArray(),
                                                                 {16 * 1024 * 1024, 12});
            if (parsed && parsed.value->value(u"ok").isBool()) {
                complete(parsed.value->toVariantMap());
                return;
            }
        }
        complete(failed(tr("Online Accounts did not confirm the result. Reload before trying again.")));
    });
}

void ContactAccountsClient::complete(const QVariantMap &result)
{
    const auto outcome = cancelled_.isEmpty() ? result : failed(cancelled_);
    payload_.clear();
    requestId_.clear();
    provider_.clear();
    writable_ = false;
    owner_.clear();
    cancelled_.clear();
    browserOpened_ = false;
    busy_ = false;
    emit busyChanged();
    emit finished(outcome);
}

void ContactAccountsClient::authorizationRequired(const QString &requestId, const QString &address,
                                                  const QDBusMessage &message)
{
    if (requestId_.isEmpty() || requestId != requestId_ || message.service() != owner_ || browserOpened_
        || !cancelled_.isEmpty() || !bus_.interface() || bus_.interface()->serviceOwner(name).value() != owner_)
        return;
    browserOpened_ = true;
    const QUrl url(address, QUrl::StrictMode);
    if (address.size() > 8192 || !validContactsAuthorizationUrl(url, provider_, writable_) || !QDesktopServices::openUrl(url)) {
        cancelSignIn();
        cancelled_ = tr("The sign-in page could not open. Check the default browser and try again.");
    }
}

void ContactAccountsClient::cancelSignIn()
{
    if (requestId_.isEmpty() || !cancelled_.isEmpty())
        return;
    cancelled_ = tr("Sign-in cancelled. Existing connections are unchanged.");
    if (!owner_.isEmpty()) {
        const QJsonObject operation{{u"action"_s, u"cancel"_s}, {u"requestId"_s, requestId_}};
        bus_.asyncCall(manage(owner_, QJsonDocument(operation).toJson(QJsonDocument::Compact)), 5000);
    }
}

} // namespace HyprShelld::Settings
