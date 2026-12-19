#include "email_contacts.h"

#include "application/first_party_application_gate.h"
#include "application/session_bus_peer.h"
#include "component/strict_json.h"
#include "contactsd/protocol.h"
#include "email_recipients.h"

#include <QDBusConnectionInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusServiceWatcher>
#include <QEventLoop>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QUuid>
#include <QtConcurrentRun>

namespace HyprShelld {
namespace {

bool validMailbox(const QString &mailbox)
{
    return mailbox.size() <= EmailRecipients::maximumRecipientText
        && !EmailRecipients::mailbox(mailbox).key.isEmpty();
}

struct Suggestions {
    QString owner;
    QStringList mailboxes;
    bool granted = false;
};

Suggestions suggestions(const QDBusConnection &bus, const QString &profile, bool revoke)
{
    auto *registry = bus.interface();
    if (!registry)
        return {};
    auto owner = registry->serviceOwner(Contacts::engineName).value();
    if (owner.isEmpty()) {
        if (!registry->startService(Contacts::engineName).isValid())
            return {};
        owner = registry->serviceOwner(Contacts::engineName).value();
    }
    if (!isSessionBusPeer(bus, owner, "hyprshelld-contactsd.service", HYPRSHELLD_CONTACTSD_PATH))
        return {};
    auto call = QDBusMessage::createMethodCall(owner, Contacts::enginePath, Contacts::engineName,
                                                "EmailSuggestions");
    call << profile << revoke;
    const auto reply = bus.call(call, QDBus::Block, 5000);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.service() != owner || reply.signature() != "ay"
        || registry->serviceOwner(Contacts::engineName).value() != owner)
        return {};
    const auto result = Components::parseStrictJsonObject(reply.arguments().first().toByteArray(),
                                                          {2 * 1024 * 1024, 4});
    if (!result || result.value->size() != 3 || !result.value->value("ok").toBool()
        || !result.value->value("granted").isBool() || !result.value->value("candidates").isArray())
        return {};
    const auto addresses = result.value->value("candidates").toArray();
    const bool granted = result.value->value("granted").toBool();
    if ((!granted && !addresses.isEmpty()) || (revoke && granted)
        || addresses.size() > Contacts::maximumEmailCandidates)
        return {};
    QStringList candidates;
    for (const auto &value : addresses) {
        const auto mailbox = value.toString();
        if (!validMailbox(mailbox))
            return {};
        candidates.append(mailbox);
    }
    return {owner, candidates, granted};
}

QString launchReview(const QDBusConnection &bus)
{
    if (!bus.interface())
        return {};
    QDBusServiceWatcher watcher(contactsdBus, bus, QDBusServiceWatcher::WatchForRegistration);
    QEventLoop waiting;
    QObject::connect(&watcher, &QDBusServiceWatcher::serviceRegistered, &waiting, &QEventLoop::quit);
    QString error;
    if (!launchFirstPartyApplication(FirstPartyApplication::Contactsd, bus, error))
        return {};
    auto owner = bus.interface()->serviceOwner(contactsdBus).value();
    if (owner.isEmpty()) {
        QTimer::singleShot(10000, &waiting, &QEventLoop::quit);
        waiting.exec();
        owner = bus.interface()->serviceOwner(contactsdBus).value();
    }
    return isSessionBusPeer(bus, owner, "hyprshelld-contacts.service", HYPRSHELLD_CONTACTS_PATH)
        ? owner : QString{};
}

} // namespace

EmailContacts::EmailContacts(QDBusConnection connection, QObject *parent)
    : QObject(parent), bus_(std::move(connection))
{
    auto *watcher = new QDBusServiceWatcher(Contacts::engineName, bus_,
                                             QDBusServiceWatcher::WatchForOwnerChange, this);
    watcher->addWatchedService(contactsdBus);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &name, const QString &before, const QString &after) {
        if (name == contactsdBus) {
            if (!before.isEmpty() && before == reviewOwner_)
                finishReview(tr("Contacts closed before the review finished."));
            return;
        }
        if (!before.isEmpty()) {
            invalidate();
            emit changed();
        }
        if (!after.isEmpty() && !reading_ && loadSuggestions_ && !profile_.isEmpty())
            refresh();
    });
    bus_.connect(Contacts::engineName, Contacts::enginePath, Contacts::engineName, "EmailSuggestionsChanged",
                 this, SLOT(suggestionsChanged(QDBusMessage)));
    bus_.connect(contactsdBus, contactsdPath, contactsdBus, "EmailResult",
                 this, SLOT(emailResult(QByteArray,QDBusMessage)));
    reviewTimeout_.setSingleShot(true);
    connect(&reviewTimeout_, &QTimer::timeout, this, [this] {
        finishReview(tr("The Contacts review expired. Try again."));
    });
}

void EmailContacts::invalidate()
{
    ++generation_;
    reading_ = false;
    candidates_.clear();
    granted_ = false;
}

void EmailContacts::bindProfile(const QString &profile, const QString &label, bool loadSuggestions)
{
    const auto key = Contacts::validEmailProfile(profile) ? profile : QString{};
    label_ = label.simplified().left(256);
    if (key == profile_ && loadSuggestions_ == loadSuggestions)
        return;
    loadSuggestions_ = loadSuggestions;
    profile_ = key;
    invalidate();
    finishReview();
    if (!profile_.isEmpty() && loadSuggestions_)
        refresh();
}

void EmailContacts::suggestionsChanged(const QDBusMessage &message)
{
    if (!loadSuggestions_ || profile_.isEmpty() || !bus_.interface()
        || message.service() != bus_.interface()->serviceOwner(Contacts::engineName).value())
        return;
    refresh();
}

void EmailContacts::refresh(bool revoke)
{
    invalidate();
    if (profile_.isEmpty() || (!revoke && !loadSuggestions_)) {
        emit changed();
        return;
    }
    reading_ = true;
    auto *watcher = new QFutureWatcher<Suggestions>(this);
    connect(watcher, &QFutureWatcher<Suggestions>::finished, this,
            [this, watcher, generation = generation_, revoke] {
        watcher->deleteLater();
        if (generation != generation_)
            return;
        reading_ = false;
        const auto result = watcher->result();
        if (!result.owner.isEmpty() && bus_.interface()
            && bus_.interface()->serviceOwner(Contacts::engineName).value() == result.owner) {
            granted_ = result.granted;
            candidates_ = result.mailboxes;
            error_.clear();
        } else if (revoke) {
            error_ = tr("Contacts could not confirm removal. Review permissions in Contacts.");
        }
        emit changed();
    });
    watcher->setFuture(QtConcurrent::run(suggestions, bus_, profile_, revoke));
    emit changed();
}

bool EmailContacts::requestAccess() { return startReview("access"); }
void EmailContacts::revoke() { refresh(true); }
bool EmailContacts::pick() { return startReview("pick"); }

bool EmailContacts::review(const QString &mailbox, const QString &mode)
{
    if ((mode != "view" && mode != "create" && mode != "add") || !validMailbox(mailbox))
        return false;
    return startReview(mode, mailbox);
}

bool EmailContacts::importCard(const QByteArray &bytes)
{
    if (bytes.isEmpty() || bytes.size() > 8 * 1024 * 1024)
        return false;
    return startReview("import", {}, bytes);
}

void EmailContacts::finishReview(const QString &message)
{
    reviewTimeout_.stop();
    token_.clear();
    action_.clear();
    reviewOwner_.clear();
    error_ = message;
    emit changed();
}

bool EmailContacts::startReview(const QString &action, const QString &mailbox, const QByteArray &card)
{
    if (profile_.isEmpty() || label_.isEmpty() || !token_.isEmpty())
        return false;
    token_ = QUuid::createUuid().toString(QUuid::WithoutBraces);
    action_ = action;
    error_.clear();
    reviewTimeout_.start(5 * 60 * 1000);
    auto *launch = new QFutureWatcher<QString>(this);
    connect(launch, &QFutureWatcher<QString>::finished, this, [this, launch, token = token_, mailbox, card] {
        launch->deleteLater();
        if (token != token_)
            return;
        reviewOwner_ = launch->result();
        if (reviewOwner_.isEmpty() || !bus_.interface()
            || bus_.interface()->serviceOwner(contactsdBus).value() != reviewOwner_) {
            finishReview(tr("Open Contacts in Shell Applications and try again."));
            return;
        }
        QVariantMap payload{{"profile",profile_},{"label",label_},{"token",token},{"action",action_}};
        if (!mailbox.isEmpty())
            payload.insert("mailbox", mailbox);
        if (!card.isEmpty())
            payload.insert("vcard", QString::fromLatin1(card.toBase64()));
        auto call = QDBusMessage::createMethodCall(reviewOwner_, contactsdPath, contactsdBus, "ReviewEmail");
        call << Contacts::encode(payload);
        auto *ack = new QDBusPendingCallWatcher(bus_.asyncCall(call, 10000), this);
        connect(ack, &QDBusPendingCallWatcher::finished, this, [this, ack, token] {
            ack->deleteLater();
            if (token != token_)
                return;
            const auto reply = ack->reply();
            if (reply.service() != reviewOwner_ || reply.type() != QDBusMessage::ReplyMessage
                || reply.signature() != "b" || !reply.arguments().first().toBool())
                finishReview(tr("Contacts could not start the review. Finish any other review and retry."));
        });
    });
    launch->setFuture(QtConcurrent::run(launchReview, bus_));
    emit changed();
    return true;
}

void EmailContacts::emailResult(const QByteArray &bytes, const QDBusMessage &message)
{
    if (token_.isEmpty() || reviewOwner_.isEmpty() || reviewOwner_ != message.service()
        || !bus_.interface() || bus_.interface()->serviceOwner(contactsdBus).value() != reviewOwner_)
        return;
    const auto result = Components::parseStrictJsonObject(bytes, {8192, 3});
    if (!result || result.value->value("token").toString() != token_
        || result.value->value("profile").toString() != profile_ || !result.value->value("ok").isBool())
        return;
    const auto ok = result.value->value("ok").toBool();
    const auto mailbox = result.value->value("mailbox").toString();
    const auto action = action_;
    const auto profile = profile_;
    finishReview();
    if (!ok || profile_ != profile)
        return;
    if (action == "pick" && validMailbox(mailbox))
        emit picked(mailbox);
    else if (action == "access")
        refresh();
}
} // namespace HyprShelld
