#pragma once

#include "credential_vault.h"
#include "google_callback.h"

#include <QObject>
#include <QPointer>
#include <QTimer>

class QNetworkAccessManager;
class QNetworkReply;
class QJsonObject;

namespace HyprShelld {

class FastmailProvider final : public QObject {
  Q_OBJECT
public:
  struct Options final {
    QString clientId;
    int requestTimeoutMs = 15000;
    int signInTimeoutMs = 10 * 60 * 1000;
  };

  explicit FastmailProvider(QObject *parent = nullptr);
  FastmailProvider(QNetworkAccessManager *network, Options options,
                   QObject *parent = nullptr);
  ~FastmailProvider() override;
  bool configured() const;
  QString clientId() const { return options_.clientId; }
  bool busy() const;
  void begin();
  void beginService(const QString &serviceKind, const QString &expectedIdentity = {});
  // The service must durably mark renewal pending before dispatch: Fastmail
  // revokes authorization if a consumed predecessor refresh token is reused.
  void check(const Accounts::ResolvedAccount &, const Accounts::Credential &);
  void checkService(const Accounts::ResolvedAccount &, const Accounts::Credential &,
                    const QString &serviceKind);
  void cancel();

signals:
  void authorizationRequired(const QUrl &url);
  // Personal JMAP collection identity, not an OIDC user/email assertion.
  void authenticated(const QString &subject, const QString &displayName,
                     bool emailVerified, const QStringList &grantedScopes,
                     const HyprShelld::Accounts::Credential &credential);
  void serviceAuthorized(const HyprShelld::Accounts::RegisteredServiceAuthorization &authorization);
  void failed(const QString &code);

private:
  enum class Stage { Idle, Browser, Token, Session };
  void beginAuthorization();
  void checkAuthorization(const Accounts::ResolvedAccount &, const Accounts::Credential &);
  void request(Stage stage);
  void readAvailable(QNetworkReply *, quint64 generation);
  void finish(QNetworkReply *, quint64 generation);
  void acceptTokens(const QJsonObject &);
  void acceptSession(const QJsonObject &);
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
  bool service_ = false;
  QUrl redirect_;
  QByteArray verifier_;
  QByteArray code_;
  QByteArray accessToken_;
  qint64 accessExpiresAtUnixMs_ = 0;
  QByteArray body_;
  Accounts::Credential credential_;
  QString expectedIdentity_;
};

} // namespace HyprShelld
