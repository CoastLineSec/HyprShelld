#pragma once

#include "credential_vault.h"
#include "google_callback.h"

#include <QObject>
#include <QPointer>
#include <QTimer>

class QJsonObject;
class QNetworkAccessManager;
class QNetworkReply;

namespace HyprShelld {

class DropboxProvider final : public QObject {
  Q_OBJECT
public:
  struct Options final {
    QString clientId;
    int requestTimeoutMs = 15000;
    int signInTimeoutMs = 10 * 60 * 1000;
    // Dropbox requires the complete redirect URI, including its port, to
    // exactly match the App Console registration. Production must therefore
    // use a fixed project-owned IPv4-loopback port rather than an ephemeral one.
    quint16 redirectPort = 0;
  };

  explicit DropboxProvider(QObject *parent = nullptr);
  DropboxProvider(QNetworkAccessManager *network, Options options, QObject *parent = nullptr);
  ~DropboxProvider() override;
  bool configured() const;
  QString clientId() const { return options_.clientId; }
  bool busy() const;
  void beginService(const QString &expectedIdentity = {});
  void checkService(const Accounts::ResolvedAccount &, const Accounts::Credential &);
  void cancel();

signals:
  void authorizationRequired(const QUrl &url);
  void serviceAuthorized(const HyprShelld::Accounts::RegisteredServiceAuthorization &authorization);
  void failed(const QString &code);

private:
  enum class Stage { Idle, Browser, Token, Account, Cursor };
  void request(Stage stage);
  void readAvailable(QNetworkReply *, quint64 generation);
  void finish(QNetworkReply *, quint64 generation);
  void acceptTokens(const QJsonObject &);
  void acceptAccount(const QJsonObject &);
  void acceptCursor(const QJsonObject &);
  void fail(const QString &code);

  QPointer<QNetworkAccessManager> network_;
  QPointer<QNetworkReply> reply_;
  Options options_;
  GoogleCallback callback_;
  QTimer requestTimer_;
  QTimer operationTimer_;
  Stage stage_ = Stage::Idle;
  quint64 generation_ = 0;
  bool refresh_ = false;
  QUrl redirect_;
  QByteArray verifier_;
  QByteArray code_;
  QByteArray accessToken_;
  qint64 accessExpiresAtUnixMs_ = 0;
  QByteArray body_;
  Accounts::Credential credential_;
  QString expectedIdentity_;
  QString tokenIdentity_;
  QString identity_;
  QString displayName_;
  QString rootNamespace_;
};

} // namespace HyprShelld
