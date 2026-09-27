#pragma once

#include <QByteArray>
#include <QString>
#include <QtTypes>

namespace HyprShelld::GoogleCrypto {

struct IdTokenContext final {
  QString clientId;
  // Initial authorization nonce, also retained for optional refresh nonce
  // checks.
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
};

// Only the fixed HTTPS Google key endpoint may supply trustedJwks. This helper
// performs no discovery or networking. Failure clears identity and returns a
// fixed invalid-token, invalid-keys or unknown-key code, never input data.
[[nodiscard]] bool verifyIdToken(const QByteArray &token,
                                 const QByteArray &trustedJwks,
                                 const IdTokenContext &context,
                                 Identity *identity, QString *error = nullptr);

// Empty results indicate failure. Zero nowSecs selects the current UTC time.
[[nodiscard]] QByteArray randomUrlToken(int randomBytes = 32);
[[nodiscard]] QByteArray pkceChallenge(const QByteArray &verifier);
[[nodiscard]] QByteArray generateDpopPrivateKey();
[[nodiscard]] bool isValidDpopPrivateKey(const QByteArray &pem);
// Nonempty authorizationCode selects Google's code-hash jti. An empty code
// selects a fresh random refresh jti. The proof is always for Google's token
// endpoint, and contains only the public portion of the supplied P-256 key.
[[nodiscard]] QByteArray dpopProof(const QByteArray &pem,
                                   const QByteArray &authorizationCode = {},
                                   const QByteArray &nonce = {},
                                   qint64 nowSecs = 0);

} // namespace HyprShelld::GoogleCrypto
