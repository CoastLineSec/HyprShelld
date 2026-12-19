#pragma once

#include "sync_schedule.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDeadlineTimer>
#include <QHash>
#include <QObject>
#include <QTimer>

#include <functional>

namespace HyprShelld::Emaild {

class MailNotifications final : public QObject {
  Q_OBJECT

public:
  using PeerCheck = std::function<bool(const QDBusConnection &, const QString &)>;
  enum class Action { Open, Read, Archive, Trash };

  MailNotifications(EmailStorage &storage, QDBusConnection bus, QString server,
                    PeerCheck trusted, QObject *parent = nullptr);
  ~MailNotifications() override;
  void reconcile(const QMap<QString, SyncSchedule> &schedules, bool enabled);
  void post(const ProfileScope &scope, const QStringList &ids,
            const QString &excerptId = {}, const QString &excerpt = {});
  void refresh(const ProfileScope &scope, const QStringList &exclude = {});
  void withdraw(const QString &profileId);
  void reportFailure(const ProfileScope &scope);
  void remindReturned(const QMap<QString, int> &counts);
  [[nodiscard]] bool available() const { return !owner_.isEmpty(); }

signals:
  void availabilityChanged();
  void activated(ProfileScope scope, MailNotifications::Action action,
                 QVector<NotificationMessage> messages);

private slots:
  void actionInvoked(uint id, const QString &key, const QDBusMessage &message);
  void notificationClosed(uint id, uint reason, const QDBusMessage &message);

private:
  struct Group {
    ProfileScope scope;
    QStringList ids;
    QHash<QString, Action> keys;
    quint64 serial = 0;
    uint id = 0;
    QDeadlineTimer expiry;
  };

  void present(const ProfileScope &scope, const NotificationMessages &result,
               QDeadlineTimer expiry, const QString &excerptId = {}, const QString &excerpt = {});
  void resolve();
  void setOwner(const QString &owner);
  void close(uint id);
  bool permitted(const ProfileScope &scope) const;

  EmailStorage &storage_;
  QDBusConnection bus_;
  QString server_;
  PeerCheck trusted_;
  QString owner_;
  QTimer retry_;
  bool activating_ = false;
  quint64 serial_ = 0;
  QHash<QString, Group> groups_;
  QHash<QString, QStringList> delivered_;
  QMap<QString, SyncSchedule> allowed_;
  QMap<QString, int> pendingReturns_;
};

} // namespace HyprShelld::Emaild
