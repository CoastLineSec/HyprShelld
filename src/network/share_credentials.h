#pragma once

#include <QUrl>
#include <QVariantMap>
#include <memory>

struct _GCancellable;

namespace HyprShelld::Shares {

struct Account {
    QUrl target;
    QString user;
    QString domain;
    QString lifetime;
    QString id;

    QVariantMap display() const;
    bool valid() const;
};

// Share ownership across worker completion without putting passwords in
// QVariant, settings, or the models used to render a list of accounts.
struct Password {
    QByteArray bytes;
    explicit Password(QByteArray value) : bytes(std::move(value)) {}
    ~Password() { bytes.fill('\0'); }
    bool valid() const;
};

using Secret = std::shared_ptr<Password>;
enum class Action { List, Save, Read, Update, Forget };
struct Result {
    QList<Account> accounts;
    Secret password;
    QString error;
};

// Called off the UI thread. A nonempty target restricts listing to that
// exact SMB location. Read, update and forget require a listed item.
Result execute(Action action, const Account &account, const Secret &password = {},
               _GCancellable *cancel = nullptr);

} // namespace HyprShelld::Shares
