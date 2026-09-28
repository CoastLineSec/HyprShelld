#pragma once

#include <QObject>

namespace HyprShelld {

class AccountsClient;
class CalendarController;

class CalendarAccountsHandoff final : public QObject {
public:
    CalendarAccountsHandoff(AccountsClient *accounts, CalendarController *calendar,
                            QObject *parent = nullptr);

    bool authoritative() const { return authoritative_; }

private:
    void reconcile();

    AccountsClient *accounts_ = nullptr;
    CalendarController *calendar_ = nullptr;
    bool authoritative_ = false;
};

} // namespace HyprShelld
