#pragma once

#include "account_store.h"
#include "credential_vault.h"
#include <QObject>
#include <memory>

namespace HyprShelld {

// EDS remains the shared source/cache/sync owner. This adapter supplies only
// explicitly granted account credentials and never deletes calendar sources.
class CalendarBridge final : public QObject {
    Q_OBJECT
public:
    explicit CalendarBridge(std::shared_ptr<Accounts::CredentialVault> vault, QObject *parent = nullptr);
    ~CalendarBridge() override;
    void update(const Accounts::AccountSnapshot &snapshot);
    void requestAuthentication(const QString &sourceUid);
    void deny();
signals:
    void sourceChanged(const QString &sourceUid, const QString &syncState,
                       const QString &status, const QString &errorCode, bool published);
private:
    struct Worker;
    std::unique_ptr<Worker> worker_;
};
}
