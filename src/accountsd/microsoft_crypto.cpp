#include "microsoft_crypto.h"

#include "account_store.h"
#include "oauth_crypto.h"

#include <QDateTime>

namespace HyprShelld::MicrosoftCrypto {

bool verifyIdToken(const QByteArray &token, const QByteArray &trustedJwks,
                   const IdTokenContext &context, Identity *identity,
                   QString *error) {
  using namespace OAuthCrypto;
  if (identity)
    *identity = {};
  if (error)
    *error = QStringLiteral("invalid-token");
  const qint64 now = context.nowSecs == 0 ? QDateTime::currentSecsSinceEpoch()
                                          : context.nowSecs;
  if (!identity || now <= 0 || now > maximumExactInteger - 60 ||
      !Accounts::validMicrosoftClientId(context.clientId) ||
      (!context.refresh && !asciiText(context.nonce, 512)) ||
      (!context.expectedIssuer.isEmpty() &&
       !Accounts::validMicrosoftIssuer(context.expectedIssuer)) ||
      (context.refresh &&
       (!asciiText(context.expectedSubject, 255) ||
        !Accounts::validMicrosoftIssuer(context.expectedIssuer))))
    return false;
  Rs256Token parsed;
  if (!parseRs256Token(token, &parsed))
    return false;
  const auto &p = parsed.payload;
  Identity candidate;
  candidate.issuer = p.value(QStringLiteral("iss")).toString();
  candidate.tenantId = p.value(QStringLiteral("tid")).toString();
  candidate.subject = p.value(QStringLiteral("sub")).toString();
  if (p.value(QStringLiteral("ver")) != QStringLiteral("2.0") ||
      !Accounts::validMicrosoftIssuer(candidate.issuer) ||
      candidate.issuer !=
          QStringLiteral("https://login.microsoftonline.com/%1/v2.0")
              .arg(candidate.tenantId) ||
      !asciiText(candidate.subject, 255) ||
      (!context.expectedSubject.isEmpty() &&
       candidate.subject != context.expectedSubject) ||
      (!context.expectedIssuer.isEmpty() &&
       candidate.issuer != context.expectedIssuer) ||
      p.value(QStringLiteral("aud")) != context.clientId ||
      (p.contains(QStringLiteral("azp")) &&
       p.value(QStringLiteral("azp")) != context.clientId))
    return false;
  if ((!context.refresh || p.contains(QStringLiteral("nonce"))) &&
      (!asciiText(context.nonce, 512) ||
       p.value(QStringLiteral("nonce")) != context.nonce))
    return false;
  qint64 notBefore = 0;
  if (!numericDate(p.value(QStringLiteral("iat")), &candidate.issuedAtSecs) ||
      !numericDate(p.value(QStringLiteral("exp")), &candidate.expiresAtSecs) ||
      !numericDate(p.value(QStringLiteral("nbf")), &notBefore) ||
      candidate.issuedAtSecs > now + 60 || candidate.expiresAtSecs <= now ||
      candidate.expiresAtSecs <= candidate.issuedAtSecs || notBefore > now)
    return false;
  if (p.contains(QStringLiteral("name"))) {
    if (!displayText(p.value(QStringLiteral("name")), 256))
      return false;
    candidate.displayName = p.value(QStringLiteral("name")).toString();
  }
  if (p.contains(QStringLiteral("email"))) {
    if (!displayText(p.value(QStringLiteral("email")), 256))
      return false;
    candidate.email = p.value(QStringLiteral("email")).toString();
  }
  // Microsoft email and preferred_username claims are mutable display metadata,
  // not a verified address or an identity key. Do not infer verification from
  // their presence or from unrelated optional claims.
  QJsonObject key;
  if (!selectSigningKey(trustedJwks, parsed.keyId, &key, error))
    return false;
  const auto keyIssuer = key.value(QStringLiteral("issuer"));
  if (keyIssuer != candidate.issuer &&
      keyIssuer !=
          QStringLiteral("https://login.microsoftonline.com/{tenantid}/v2.0")) {
    if (error)
      *error = QStringLiteral("invalid-keys");
    return false;
  }
  if (!verifyRs256Signature(parsed, key, error))
    return false;
  *identity = std::move(candidate);
  if (error)
    error->clear();
  return true;
}

} // namespace HyprShelld::MicrosoftCrypto
