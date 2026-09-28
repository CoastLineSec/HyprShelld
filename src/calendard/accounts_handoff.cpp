#include "accounts_handoff.h"

#include "calendar/calendar_controller.h"
#include "qml/HyprShelld/Client/accounts_client.h"

#include <QtGlobal>

namespace HyprShelld {

CalendarAccountsHandoff::CalendarAccountsHandoff(AccountsClient *accounts,
                                                 CalendarController *calendar,
                                                 QObject *parent)
    : QObject(parent), accounts_(accounts), calendar_(calendar)
{
    Q_ASSERT(accounts_);
    Q_ASSERT(calendar_);
    connect(accounts_, &AccountsClient::changed, this,
            [this] { reconcile(); });
    reconcile();
}

void CalendarAccountsHandoff::reconcile()
{
    authoritative_ = accounts_->available() && accounts_->storeReady();
    if (authoritative_)
        calendar_->setAccountSources(accounts_->calendarSources());
    calendar_->setAccountSourcesAvailable(authoritative_);
}

} // namespace HyprShelld
