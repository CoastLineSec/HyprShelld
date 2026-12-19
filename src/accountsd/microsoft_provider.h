#pragma once

#include "credential_vault.h"
#include "google_callback.h"
#include "microsoft_crypto.h"

#include <QDeadlineTimer>
#include <QObject>
#include <QPointer>
#include <QTimer>

class QNetworkAccessManager;
class QNetworkReply;
class QJsonObject;

namespace HyprShelld {

class MicrosoftProvider final : public QObject {
  Q_OBJECT
public:
  struct Options final {
    QString clientId;
    int requestTimeoutMs = 15000;
    int signInTimeoutMs = 10 * 60 * 1000;
  };

  explicit MicrosoftProvider(QObject *parent = nullptr);
  // Injection changes the transport, never the global-cloud endpoint policy.
  MicrosoftProvider(QNetworkAccessManager *network, Options options,
                    QObject *parent = nullptr);
  ~MicrosoftProvider() override;
  bool configured() const;
  QString clientId() const { return options_.clientId; }
  bool busy() const;
  void begin();
  void beginService(const QString &serviceKind, const QString &expectedIdentity,
                    const QString &expectedIssuer);
  void check(const Accounts::ResolvedAccount &, const Accounts::Credential &);
  void checkService(const QString &serviceKind, const Accounts::ResolvedAccount &,
                    const QStringList &grantedScopes, const Accounts::Credential &);
  void cancel();

signals:
  void authorizationRequired(const QUrl &url);
  // Only accountsd receives credentials. ID tokens stay in the provider.
  void authenticated(const QString &subject, const QString &displayName,
                     bool emailVerified, const QStringList &grantedScopes,
                     const HyprShelld::Accounts::Credential &credential);
  void serviceAuthorized(const HyprShelld::Accounts::RegisteredServiceAuthorization &authorization);
  void failed(const QString &code);

private:
  enum class Stage { Idle, Browser, Token, Keys, UserInfo, ServiceProbe };
  void beginAuthorization(const QString &serviceKind, const QString &expectedIdentity,
                          const QString &expectedIssuer);
  void checkAuthorization(const QString &serviceKind, const Accounts::ResolvedAccount &,
                          const QStringList &grantedScopes, const Accounts::Credential &);
  void request(Stage stage);
  void readAvailable(QNetworkReply *, quint64 generation);
  void finish(QNetworkReply *, quint64 generation);
  void acceptTokens(const QJsonObject &object);
  void verifyIdentity();
  void completeIdentity();
  void authorizeService(const Accounts::RegisteredServiceDetails &details);
  void complete();
  void completeService(const QJsonObject &object);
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
  QUrl redirect_;
  QByteArray verifier_;
  QByteArray code_;
  QByteArray accessToken_;
  qint64 accessExpiresAtUnixMs_ = 0;
  QByteArray idToken_;
  QByteArray body_;
  QByteArray trustedKeys_;
  QDeadlineTimer keysExpiry_{0};
  Accounts::Credential credential_;
  QStringList scopes_;
  QString serviceKind_;
  QString expectedSubject_;
  QString expectedIssuer_;
  MicrosoftCrypto::IdTokenContext context_;
  MicrosoftCrypto::Identity identity_;
};

} // namespace HyprShelld
