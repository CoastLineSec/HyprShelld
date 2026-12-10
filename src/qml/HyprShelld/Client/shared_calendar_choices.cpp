#include "shared_calendar_choices.h"

#include "accounts_client.h"

#include <QSet>

namespace HyprShelld {

SharedCalendarChoices::SharedCalendarChoices(QObject *parent) : QObject(parent) {}
SharedCalendarChoices::~SharedCalendarChoices() = default;

void SharedCalendarChoices::setActive(bool active)
{
    if (active == this->active())
        return;
    // A new session must obtain a fresh snapshot. AccountsClient intentionally
    // retains its last projection even when no longer authoritative.
    loading_ = active;
    if (active) {
        accounts_ = std::make_unique<AccountsClient>();
        accounts_->setActive(true);
        connect(accounts_.get(), &AccountsClient::changed, this, [this] {
            loading_ = false;
            emit changed();
        });
    } else {
        // Deactivation can be requested from an AccountsClient notification.
        auto *previous = accounts_.release();
        previous->disconnect(this);
        previous->setActive(false);
        previous->deleteLater();
    }
    emit changed();
}

bool SharedCalendarChoices::available() const
{
    return accounts_ && accounts_->storeReady() && accounts_->calendarSharingAvailable();
}

QList<QVariantMap> SharedCalendarChoices::sources() const
{
    QList<QVariantMap> sources;
    if (!available())
        return sources;
    QSet<QString> sharedAccounts;
    for (const auto &entry : accounts_->accounts()) {
        const auto account = entry.toMap();
        if (!account.value("removalPending").toBool() && account.value("calendarSharing").toMap().value("enabled").toBool())
            sharedAccounts.insert(account.value("id").toString());
    }
    for (const auto &entry : accounts_->calendarSources()) {
        const auto source = entry.toMap();
        if (source.value("retained").toBool() || !sharedAccounts.contains(source.value("accountId").toString()))
            continue;
        const auto status = source.value("status").toString();
        const auto state = source.value("syncState").toString();
        if ((status == "online" || status == "offline") && state.startsWith("active:"))
            sources.append(source);
    }
    return sources;
}

QVariantList SharedCalendarChoices::choices() const
{
    QVariantList choices;
    for (const auto &source : sources()) {
        choices.append(QVariantMap{{"sourceId", source.value("sourceId")}, {"name", source.value("name")},
                                   {"accountName", source.value("accountName")}, {"color", source.value("color")},
                                   {"cached", source.value("status") != "online"}});
    }
    return choices;
}

} // namespace HyprShelld
