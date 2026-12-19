#include <gio/gio.h>

#include "network_credentials.h"

#include <algorithm>
#include <tuple>
#include <QFutureWatcher>
#include <QTimer>
#include <QtConcurrentRun>

namespace HyprShelld::Settings {

NetworkCredentials::~NetworkCredentials()
{
    if (cancel_)
        g_cancellable_cancel(cancel_.get());
}

QVariantList NetworkCredentials::items() const
{
    QVariantList rows;
    for (const auto &account : accounts_)
        rows.append(account.display());
    return rows;
}

void NetworkCredentials::refresh()
{
    start(Shares::Action::List);
}

void NetworkCredentials::updatePassword(const QString &id, const QString &password)
{
    start(Shares::Action::Update, id, std::make_shared<Shares::Password>(password.toUtf8()));
}

void NetworkCredentials::forget(const QString &id)
{
    start(Shares::Action::Forget, id);
}

void NetworkCredentials::start(Shares::Action action, const QString &id, const Shares::Secret &password)
{
    if (busy())
        return;
    error_.clear();
    notice_.clear();
    Shares::Account account;
    if (action != Shares::Action::List) {
        const auto entry = std::find_if(accounts_.cbegin(), accounts_.cend(),
            [&](const auto &row) { return row.id == id; });
        if (entry == accounts_.cend()) {
            error_ = tr("Refresh and select a saved sign-in.");
            emit changed();
            return;
        }
        account = *entry;
    }
    cancel_ = {g_cancellable_new(), g_object_unref};
    using Answer = std::pair<Shares::Result, QString>;
    auto *watcher = new QFutureWatcher<Answer>(this);
    QTimer::singleShot(30000, watcher, [cancel = cancel_] { g_cancellable_cancel(cancel.get()); });
    connect(watcher, &QFutureWatcher<Answer>::finished, this, [this, watcher, action] {
        watcher->deleteLater();
        const auto [list, failure] = watcher->result();
        accounts_ = list.accounts;
        if (g_cancellable_is_cancelled(cancel_.get())) {
            error_ = tr("The keyring timed out. Refresh to check the result.");
        } else {
            error_ = failure.isEmpty() ? list.error : failure;
            if (failure.isEmpty() && action == Shares::Action::Update)
                notice_ = tr("Saved password updated. Reconnect to use it.");
            if (failure.isEmpty() && action == Shares::Action::Forget)
                notice_ = tr("Sign-in forgotten. Existing connections stay open.");
        }
        cancel_.reset();
        emit changed();
    });
    emit changed();
    watcher->setFuture(QtConcurrent::run([action, account, password, cancel = cancel_] {
        QString failure;
        if (action != Shares::Action::List)
            failure = Shares::execute(action, account, password, cancel.get()).error;
        auto list = Shares::execute(Shares::Action::List, {}, {}, cancel.get());
        std::sort(list.accounts.begin(), list.accounts.end(), [](const auto &a, const auto &b) {
            return std::tie(a.target, a.user, a.domain, a.lifetime) < std::tie(b.target, b.user, b.domain, b.lifetime);
        });
        return Answer{std::move(list), failure};
    }));
}
} // namespace HyprShelld::Settings
