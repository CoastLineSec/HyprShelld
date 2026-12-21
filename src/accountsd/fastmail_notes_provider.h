#pragma once

#include <QIODevice>
#include <QJsonObject>
#include <QMap>
#include <QPointer>
#include <QSet>
#include <QTimer>

#include <functional>

namespace HyprShelld::Accounts {

// One operation on the Fastmail Notes mailbox. Only fresh copies may be appended.
class FastmailNotesProvider final : public QObject {
  Q_OBJECT

public:
  explicit FastmailNotesProvider(QObject *parent = nullptr);
  FastmailNotesProvider(QIODevice *stream, int timeoutMs, QObject *parent = nullptr);
  ~FastmailNotesProvider() override;

  void setAuthorized(std::function<bool()> authorized);
  void start(const QString &server, const QString &loginName, const QString &appPassword,
             const QByteArray &request);
  [[nodiscard]] bool mutationSubmitted() const { return mutationSubmitted_; }
  void cancel();

signals:
  void finished(const QByteArray &response);

private:
  enum class Stage {
    Idle,
    Greeting,
    Login,
    Mailbox,
    Examine,
    Inventory,
    Headers,
    Get,
    Collision,
    Append,
    Ack,
    Done
  };

  void send(Stage stage, const QByteArray &command);
  void receive();
  void line(const QByteArray &row);
  void untagged(const QByteArray &row);
  void fetch(const QByteArray &literal, const QByteArray &suffix);
  void advance();
  void nextBatch();
  void fail(const QString &reason);
  void complete(const QJsonObject &result);
  void clear();

  QPointer<QIODevice> stream_;
  QTimer deadline_;
  std::function<bool()> authorized_;
  Stage stage_ = Stage::Idle;
  bool mutationSubmitted_ = false;
  QByteArray login_;
  QByteArray mailbox_;
  QByteArray tag_;
  int serial_ = 0;
  QByteArray buffer_;
  qsizetype received_ = 0;
  QByteArray prefix_;
  qsizetype literalSize_ = 0;

  QString id_;
  QString etag_;
  QByteArray message_;
  QByteArray epoch_;
  bool searched_ = false;
  QList<quint32> uids_;
  qsizetype nextUid_ = 0;
  QSet<quint32> pending_;
  QMap<quint32, QString> identities_;
};

} // namespace HyprShelld::Accounts
