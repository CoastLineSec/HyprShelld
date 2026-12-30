#pragma once

#include "emaild/email_engine_service.h"
#include "emaild/email_storage.h"
#include "email/email_client.h"

#include <QDateTime>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QEventLoop>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

#include <sqlite3.h>

namespace MailboxFixture {

using namespace HyprShelld::Emaild;

[[nodiscard]] inline QString id() {
  return QUuid::createUuid().toString(QUuid::WithoutBraces).toLower();
}

[[nodiscard]] inline EmailProfileBinding binding(QString name) {
  return {
      .profileId = id(),
      .accountId = id(),
      .serviceConnectionId = id(),
      .providerId = QStringLiteral("fixture"),
      .displayName = std::move(name),
      .adapterKind = QStringLiteral("imap-smtp"),
      .bindingReceipt = id(),
      .bindingGeneration = 7,
      .activationState = QStringLiteral("active"),
      .backgroundEnabled = true,
  };
}

[[nodiscard]] inline ImapFolderInventoryEntry inbox(const QString &folderId,
                                              quint64 total = 2,
                                              quint64 unread = 1) {
  return {
      .folderId = folderId,
      .serverIdentity = QStringLiteral("INBOX"),
      .delimiter = QStringLiteral("/"),
      .attributes = {QStringLiteral("subscribed")},
      .selectable = true,
      .subscribed = true,
      .specialUse = QStringLiteral("inbox"),
      .uidValidity = 41,
      .uidNext = total + 1,
      .highestModSequence = 100,
      .totalMessages = total,
      .unreadMessages = unread,
  };
}

[[nodiscard]] inline ImapMessageEnvelope envelope(const QString &messageId,
                                           quint64 uid, qint64 received,
                                           bool seen = false) {
  return {
      .messageId = messageId,
      .uid = uid,
      .modSequence = uid + 10,
      .internalDateUtcMs = received,
      .rfcSize = 2048 + uid,
      .rfcMessageId = QStringLiteral("<fixture-%1@example.test>").arg(uid),
      .sender = QStringLiteral("Avery <avery@example.test>"),
      .recipients = {QStringLiteral("user@example.test")},
      .subject = QStringLiteral("Fixture %1").arg(uid),
      .systemFlags = seen ? imapMessageFlagSeen : imapMessageFlagFlagged,
      .keywords = {QStringLiteral("fixture")},
  };
}

inline void seed(EmailStorage &storage, const EmailProfileBinding &profile,
          const QString &folderId, QVector<ImapMessageEnvelope> messages) {
  QVERIFY(storage.reconcileProfile(profile).ok());
  QVERIFY(storage
              .replaceImapFolderInventory(
                  profile.profileId, profile.bindingReceipt,
                  profile.bindingGeneration,
                  {inbox(folderId, static_cast<quint64>(messages.size()), 1)})
              .ok());
  ImapEnvelopeBatch batch{
      .folderId = folderId,
      .uidValidity = 41,
      .uidNext = static_cast<quint64>(messages.size()) + 1,
      .highestModSequence = 100,
      .cursor = QString::number(messages.size() + 1),
      .messages = std::move(messages),
  };
  QVERIFY(storage
              .applyImapEnvelopeBatch(profile.profileId,
                                      profile.bindingReceipt,
                                      profile.bindingGeneration, batch)
              .ok());
}

class EmaildMailboxFixture : public QObject {
  Q_OBJECT

protected:
  QDBusConnection engine = QDBusConnection::connectToBus(
      QDBusConnection::SessionBus, "mailbox-engine");
  QDBusConnection app = QDBusConnection::connectToBus(
      QDBusConnection::SessionBus, "mailbox-app");

  QVariantMap call(const QString &method, const QVariantList &arguments) {
    auto message = QDBusMessage::createMethodCall(emailBusName, emailObjectPath,
                                                  emailBusName, method);
    message.setArguments(arguments);
    QDBusPendingCallWatcher watcher(app.asyncCall(message, 5000));
    if (!watcher.isFinished()) {
      QEventLoop loop;
      connect(&watcher, &QDBusPendingCallWatcher::finished, &loop, &QEventLoop::quit);
      loop.exec();
    }
    const auto reply = watcher.reply();
    if (reply.type() == QDBusMessage::ErrorMessage)
      return {{QStringLiteral("error"), reply.errorName()}};
    if (method == u"SetInboxFolder" || method == u"SetSnooze" || method == u"CancelAttachment")
      return {{QStringLiteral("accepted"), reply.arguments().value(0)}};
    if (method == u"SaveDraft")
      return {{QStringLiteral("revision"), reply.arguments().value(0)}};
    auto value = qdbus_cast<QVariantMap>(reply.arguments().value(0));
    for (const auto &name : {QStringLiteral("folders"), QStringLiteral("messages")}) {
      if (!value.contains(name))
        continue;
      auto items = qdbus_cast<QVariantList>(value.value(name));
      for (auto &item : items)
        item = qdbus_cast<QVariantMap>(item);
      value.insert(name, items);
    }
    return value;
  }

  QVariantMap requestSync(const EmailProfileBinding &profile) {
    return call("RequestSync", {id(), profile.profileId, profile.bindingReceipt,
                                profile.bindingGeneration});
  }

private slots:
  void initTestCase() {
    QVERIFY(engine.registerService(emailBusName));
    QVERIFY(app.registerService("org.hyprshelld.EmailApp1"));
  }
  void cleanup() { engine.unregisterObject(emailObjectPath); }
};

} // namespace MailboxFixture
