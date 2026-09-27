#pragma once

#include <QByteArray>
#include <QString>
#include <QtTypes>

namespace HyprShelld::MicrosoftCrypto {

struct IdTokenContext final {
  QString clientId;
  QString nonce;
  QString expectedSubject;
  QString expectedIssuer;
  qint64 nowSecs = 0;
  bool refresh = false;
};

struct Identity final {
  QString issuer;
  QString subject;
  QString displayName;
  QString email;
  bool emailVerified = false;
  qint64 issuedAtSecs = 0;
  qint64 expiresAtSecs = 0;
  QString tenantId;
};

// trustedJwks must come from Microsoft's fixed common v2.0 HTTPS key endpoint.
// This helper performs no discovery or networking and never follows token URLs.
// Failures clear identity and return only a fixed diagnostic code.
[[nodiscard]] bool verifyIdToken(const QByteArray &token,
                                 const QByteArray &trustedJwks,
                                 const IdTokenContext &context,
                                 Identity *identity, QString *error = nullptr);

} // namespace HyprShelld::MicrosoftCrypto
