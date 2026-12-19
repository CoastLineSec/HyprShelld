#include "mail_notifications.h"
#include "email_organization.h"
#include "notificationd/banner_protocol.h"

#include <QDBusConnectionInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QSet>
#include <QUuid>

#include <algorithm>
#include <utility>

namespace HyprShelld::Emaild {
namespace {
using namespace Qt::StringLiterals;

const auto path = u"/org/freedesktop/Notifications"_s;
constexpr int lifetimeMs = 15000;

QDBusMessage request(const QString &owner, const QString &method) {
  auto call = QDBusMessage::createMethodCall(owner, path, BannerProtocol::server, method);
  call.setAutoStartService(false);
  return call;
}

// All the shell's notification surfaces display plain text. Keep each field
// on one line and exclude bidirectional overrides and control characters.
QString line(const QString &text, qsizetype limit) {
  QString result;
  for (const auto ch : text.left(limit * 4).toUcs4()) {
    if (result.size() >= limit)
      break;
    if (QChar::isSpace(ch))
      result.append(u' ');
    else if (QChar::isPrint(ch) && QChar::category(ch) != QChar::Other_Format)
      result.append(QChar::fromUcs4(ch));
  }
  return result.simplified();
}

QDBusMessage notice(const QString &owner, uint replace, const QString &title,
                    const QString &body, const QStringList &actions, int duration = lifetimeMs) {
  auto call = request(owner, u"Notify"_s);
  call << u"Emaild"_s << replace << u"mail-unread"_s << title << body << actions
       << QVariantMap{{u"transient"_s, true}, {u"category"_s, u"email.arrived"_s}}
       << duration;
  return call;
}
} // namespace

MailNotifications::MailNotifications(EmailStorage &storage, QDBusConnection bus, QString server,
                                     PeerCheck trusted, QObject *parent)
    : QObject(parent), storage_(storage), bus_(std::move(bus)), server_(std::move(server)),
      trusted_(std::move(trusted)) {
  auto *watch = new QDBusServiceWatcher(server_, bus_, QDBusServiceWatcher::WatchForOwnerChange, this);
  connect(watch, &QDBusServiceWatcher::serviceOwnerChanged, this,
          [this](const QString &, const QString &, const QString &owner) { setOwner(owner); });
  bus_.connect(server_, path, BannerProtocol::server, u"ActionInvoked"_s, this,
               SLOT(actionInvoked(uint,QString,QDBusMessage)));
  bus_.connect(server_, path, BannerProtocol::server, u"NotificationClosed"_s, this,
               SLOT(notificationClosed(uint,uint,QDBusMessage)));
  retry_.setSingleShot(true);
  retry_.setInterval(60000);
  connect(&retry_, &QTimer::timeout, this, &MailNotifications::resolve);
}

MailNotifications::~MailNotifications() {
  for (const auto &group : std::as_const(groups_))
    close(group.id);
}

void MailNotifications::setOwner(const QString &owner) {
  if (owner == owner_ && !owner.isEmpty())
    return;
  const bool before = available();
  groups_.clear();
  owner_.clear();
  if (!allowed_.isEmpty() && !owner.isEmpty() && trusted_ && trusted_(bus_, owner))
    owner_ = owner;
  if (available() || allowed_.isEmpty())
    retry_.stop();
  else if (!retry_.isActive())
    retry_.start();
  if (available() != before)
    emit availabilityChanged();
  if (!pendingReturns_.isEmpty() && (available() || !activating_))
    remindReturned(std::exchange(pendingReturns_, {}));
}

void MailNotifications::resolve() {
  if (allowed_.isEmpty() || available() || activating_ || retry_.isActive() || !bus_.interface())
    return;
  const auto owner = bus_.interface()->serviceOwner(server_);
  if (owner.isValid() || server_ != BannerProtocol::shellServer) {
    setOwner(owner.value());
    return;
  }
  activating_ = true;
  auto *watch = new QDBusPendingCallWatcher(
      bus_.asyncCall(BannerProtocol::startShellService(), 5000), this);
  connect(watch, &QDBusPendingCallWatcher::finished, this, [this, watch] {
    watch->deleteLater();
    activating_ = false;
    if (!available() && bus_.interface())
      setOwner(bus_.interface()->serviceOwner(server_).value());
  });
}

void MailNotifications::reconcile(const QMap<QString, SyncSchedule> &schedules, bool enabled) {
  QMap<QString, SyncSchedule> next;
  if (enabled) {
    for (const auto &item : schedules)
      if (item.binding.backgroundEnabled && item.settings.intervalMinutes &&
          item.settings.notificationsEnabled)
        next.insert(item.binding.profileId, item);
  }
  for (const auto &previous : std::as_const(allowed_)) {
    const auto current = next.constFind(previous.binding.profileId);
    const bool removed = current == next.cend() ||
        current->binding.bindingReceipt != previous.binding.bindingReceipt ||
        current->binding.bindingGeneration != previous.binding.bindingGeneration;
    if (removed || current->settings != previous.settings)
      withdraw(previous.binding.profileId);
    if (removed)
      delivered_.remove(previous.binding.profileId);
  }
  allowed_ = std::move(next);
  if (allowed_.isEmpty())
    setOwner({});
  else
    resolve();
}

bool MailNotifications::permitted(const ProfileScope &scope) const {
  const auto current = allowed_.constFind(scope.profileId);
  return current != allowed_.cend() && current->binding.bindingReceipt == scope.bindingReceipt &&
         current->binding.bindingGeneration == scope.generation;
}

void MailNotifications::close(uint id) {
  if (id && available()) {
    auto call = request(owner_, u"CloseNotification"_s);
    call << id;
    bus_.send(call);
  }
}

void MailNotifications::withdraw(const QString &profileId) {
  pendingReturns_.remove(profileId);
  close(groups_.take(profileId).id);
}

void MailNotifications::post(const ProfileScope &scope, const QStringList &ids,
                             const QString &excerptId, const QString &excerpt) {
  if (!available() || !permitted(scope) || ids.isEmpty())
    return;
  const auto &profile = scope.profileId;
  // Storage's durable arrival baseline covers restarts. Also ignore a
  // repeated completion after the banner was dismissed or the daemon restarted.
  auto &recent = delivered_[profile];
  const QSet<QString> seen(recent.cbegin(), recent.cend());
  QStringList fresh;
  for (const auto &id : ids)
    if (!seen.contains(id))
      fresh.append(id);
  if (fresh.isEmpty())
    return;
  const auto previous = groups_.value(profile);
  QStringList selection = previous.ids;
  selection.append(fresh);
  selection.removeDuplicates();
  if (selection.size() == previous.ids.size())
    return;
  if (selection.size() > maximumImapFolders * 50)
    selection = fresh;
  const auto result = storage_.notificationMessages(scope, selection);
  if (!result.ok())
    return;
  // A muted arrival must never reannounce a previous, still-visible group.
  const QSet<QString> arrivals(fresh.cbegin(), fresh.cend());
  recent.append(fresh);
  if (recent.size() > 4096)
    recent.remove(0, recent.size() - 4096);
  if (std::ranges::any_of(result.messages, [&](const NotificationMessage &item) {
        return arrivals.contains(item.messageId);
      }))
    present(scope, result, QDeadlineTimer(lifetimeMs), excerptId, excerpt);
}

void MailNotifications::refresh(const ProfileScope &scope, const QStringList &exclude) {
  const auto &profile = scope.profileId;
  if (!available() || !permitted(scope) || !groups_.contains(profile))
    return;
  const auto previous = groups_.value(profile);
  auto ids = previous.ids;
  if (!exclude.isEmpty())
    ids.removeIf([&](const auto &id) { return exclude.contains(id); });
  if (ids.isEmpty() || previous.expiry.hasExpired()) {
    withdraw(profile);
    return;
  }
  // Re-read aliases as well. The copy moved by the user may have a
  // different local ID than the copy that supplied the preview.
  const auto result = storage_.notificationMessages(scope, ids);
  if (!result.ok() || result.messages.isEmpty()) {
    withdraw(profile);
  } else if (result.messages.size() != previous.ids.size()) {
    // Never start another alert or extend the original privacy deadline.
    if (previous.id)
      present(scope, result, previous.expiry);
    else
      withdraw(profile);
  }
}

void MailNotifications::present(const ProfileScope &scope, const NotificationMessages &result,
                                QDeadlineTimer expiry, const QString &excerptId, const QString &excerpt) {
  const auto &profile = scope.profileId;
  const auto previous = groups_.value(profile);
  const auto remaining = static_cast<int>(expiry.remainingTime());
  if (remaining <= 0) {
    withdraw(profile);
    return;
  }
  const auto &messages = result.messages;
  const auto &latest = messages.first();
  const auto count = messages.size();
  const auto title = count == 1 ? tr("1 new message") : tr("%1 new messages").arg(count);
  QStringList lines;
  const auto preview = allowed_.value(profile).settings.preview;
  if (preview != u"count")
    lines << line(latest.sender, 80);
  if (preview == u"subject" || preview == u"message")
    lines << line(latest.subject, 100);
  if (preview == u"message" && result.textPreview)
    lines << line(latest.messageId == excerptId && !excerpt.isEmpty() ? excerpt : latest.excerpt, 160);
  lines.removeAll(QString{});

  Group group{scope};
  for (const auto &item : messages)
    group.ids << item.messageId;
  group.serial = ++serial_;
  group.expiry = expiry;
  QStringList actions;
  const auto add = [&](Action action, const QString &label) {
    const auto key = QUuid::createUuid().toString(QUuid::WithoutBraces);
    actions << key << label;
    group.keys.insert(key, action);
  };
  add(Action::Open, count == 1 ? tr("Open") : tr("Open newest"));
  if (count <= Organization::selectionLimit) {
    add(Action::Read, count == 1 ? tr("Mark read") : tr("Mark all read"));
    if (std::ranges::all_of(messages, &NotificationMessage::canArchive))
      add(Action::Archive, count == 1 ? tr("Archive") : tr("Archive all"));
    // The shell has three action slots. Only offer a reversible Trash move
    // for a single message when no Archive action is available.
    else if (count == 1 && latest.canTrash)
      add(Action::Trash, tr("Move to Trash"));
  }
  groups_.insert(profile, group);
  auto *watch = new QDBusPendingCallWatcher(bus_.asyncCall(
      notice(owner_, previous.id, title, lines.join(u" · "_s), actions, remaining), 3000), this);
  connect(watch, &QDBusPendingCallWatcher::finished, this,
          [this, watch, profile, serial = group.serial, owner = owner_, replace = previous.id] {
    watch->deleteLater();
    const QDBusPendingReply<uint> reply = *watch;
    auto current = groups_.find(profile);
    if (current == groups_.end() || current->serial != serial || owner != owner_) {
      if (reply.isValid() && reply.value()) {
        auto call = request(owner, u"CloseNotification"_s);
        call << reply.value();
        bus_.send(call);
      }
      return;
    }
    if (!reply.isValid() || !reply.value()) {
      close(replace);
      groups_.erase(current);
      return;
    }
    current->id = reply.value();
    QTimer::singleShot(lifetimeMs + 1000, this, [this, profile, serial] {
      if (groups_.value(profile).serial == serial)
        withdraw(profile);
    });
  });
}

void MailNotifications::actionInvoked(uint id, const QString &key, const QDBusMessage &message) {
  if (!id || !available() || message.service() != owner_ || !bus_.interface() ||
      bus_.interface()->serviceOwner(server_).value() != owner_)
    return;
  for (auto it = groups_.begin(); it != groups_.end(); ++it) {
    if (it->id != id || !it->keys.contains(key))
      continue;
    const auto group = *it;
    groups_.erase(it); // Consume the action before any provider operation.
    if (!permitted(group.scope) || group.expiry.hasExpired())
      return;
    const auto live = storage_.notificationMessages(group.scope, group.ids);
    if (live.ok() && !live.messages.isEmpty())
      emit activated(group.scope, group.keys.value(key), live.messages);
    return;
  }
}

void MailNotifications::notificationClosed(uint id, uint, const QDBusMessage &message) {
  if (id && available() && message.service() == owner_)
    groups_.removeIf([id](const auto &it) { return it.value().id == id; });
}

void MailNotifications::remindReturned(const QMap<QString, int> &counts) {
  // Group reminders across opted-in accounts. Never ask for message
  // content, expose an account name, or attach a provider action.
  qint64 total = 0;
  for (auto it = counts.cbegin(); it != counts.cend(); ++it) {
    if (it.value() <= 0 || !allowed_.contains(it.key()))
      continue;
    if (available())
      total += it.value();
    else if (activating_)
      pendingReturns_[it.key()] += it.value();
  }
  if (total)
    bus_.send(notice(owner_, 0, total == 1 ? tr("1 snoozed message returned")
                                           : tr("%1 snoozed messages returned").arg(total),
                     {}, {}));
}

void MailNotifications::reportFailure(const ProfileScope &scope) {
  if (available() && permitted(scope))
    bus_.send(notice(owner_, 0, tr("Mail action incomplete"),
                     tr("Check the affected messages in Emaild before trying again."), {}));
}

} // namespace HyprShelld::Emaild
