#pragma once

#include "credential_vault.h"
#include "google_callback.h"
#include "google_crypto.h"

#include <QDeadlineTimer>
#include <QObject>
#include <QPointer>
#include <QTimer>

class QNetworkAccessManager;
class QNetworkReply;
class QJsonObject;

namespace HyprShelld {

class GoogleProvider final : public QObject {
  Q_OBJECT
public:
  struct Options final {
    QString clientId;
    QString clientSecret;
    int requestTimeoutMs = 15000;
    int signInTimeoutMs = 10 * 60 * 1000;
  };

  explicit GoogleProvider(QObject *parent = nullptr);
  // Injection changes the transport, never the production endpoint policy.
  GoogleProvider(QNetworkAccessManager *network, Options options,
                 QObject *parent = nullptr);
  ~GoogleProvider() override;
  bool configured() const;
  QString clientId() const { return options_.clientId; }
  bool busy() const;
  void begin();
  void check(const Accounts::ResolvedAccount &, const Accounts::Credential &);
  void cancel();

signals:
  void authorizationRequired(const QUrl &url);
  // Private native service only. Access and ID tokens never leave this object.
  void authenticated(const QString &subject, const QString &displayName,
                     bool emailVerified, const QStringList &grantedScopes,
                     const HyprShelld::Accounts::Credential &credential);
  void failed(const QString &code);

private:
  enum class Stage { Idle, Browser, Token, Keys, UserInfo };
  void request(Stage stage);
  void readAvailable(QNetworkReply *, quint64 generation);
  void finish(QNetworkReply *, quint64 generation);
  void acceptTokens(const QJsonObject &object, const QByteArray &dpopNonce);
  void verifyIdentity();
  void complete();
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
  bool fetchedKeys_ = false;
  int nonceRetries_ = 0;
  QUrl redirect_;
  QByteArray verifier_;
  QByteArray code_;
  QByteArray accessToken_;
  QByteArray idToken_;
  QByteArray body_;
  QByteArray trustedKeys_;
  QDeadlineTimer keysExpiry_{0};
  Accounts::Credential credential_;
  QStringList scopes_;
  GoogleCrypto::IdTokenContext context_;
  GoogleCrypto::Identity identity_;
};
} // namespace HyprShelld
