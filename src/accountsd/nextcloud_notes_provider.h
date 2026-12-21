#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QTimer>

#include <functional>

class QNetworkAccessManager;
class QNetworkReply;

namespace HyprShelld::Accounts {

// One account-scoped Notes operation, including capability and version checks.
class NextcloudNotesProvider final : public QObject {
  Q_OBJECT

public:
  explicit NextcloudNotesProvider(QObject *parent = nullptr);
  NextcloudNotesProvider(QNetworkAccessManager *network, int timeoutMs, QObject *parent = nullptr);
  ~NextcloudNotesProvider() override;

  void setAuthorized(std::function<bool()> authorized);
  void start(const QString &server, const QString &loginName, const QString &appPassword,
             const QByteArray &request);
  [[nodiscard]] bool mutationSubmitted() const { return mutationSubmitted_; }
  void cancel();

signals:
  void finished(const QByteArray &response);

private:
  enum class Stage { Idle, Capabilities, List, Get, Create, Update, Delete, Done };

  void send(Stage stage);
  bool readAvailable();
  void receive();
  void checkCapabilities(const QJsonObject &ocs);
  void readList(const QJsonArray &notes);
  void readNote(const QJsonObject &note);
  void interrupted(const QString &reason);
  void fail(const QString &reason);
  void complete(const QJsonObject &result);
  void clear();

  QPointer<QNetworkAccessManager> network_;
  QPointer<QNetworkReply> reply_;
  QTimer deadline_;
  std::function<bool()> authorized_;
  Stage stage_ = Stage::Idle;
  bool mutationSubmitted_ = false;
  QString server_;
  QByteArray authorization_;
  QJsonObject request_;
  QByteArray body_;
};

} // namespace HyprShelld::Accounts
