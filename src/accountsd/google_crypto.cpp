#include "google_crypto.h"

#include "oauth_crypto.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <jwt-cpp/jwt.h>
#include <openssl/core_names.h>

#include <memory>

namespace HyprShelld::GoogleCrypto {
namespace {

using OAuthCrypto::asciiText;
using OAuthCrypto::base64Url;
using OAuthCrypto::displayText;
using OAuthCrypto::maximumExactInteger;
using OAuthCrypto::numericDate;

using Key = std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)>;
using KeyContext = std::unique_ptr<EVP_PKEY_CTX, decltype(&EVP_PKEY_CTX_free)>;
using Bio = std::unique_ptr<BIO, decltype(&BIO_free)>;
using Number = std::unique_ptr<BIGNUM, decltype(&BN_free)>;

bool googleIssuer(const QString &issuer) {
  return issuer == QStringLiteral("https://accounts.google.com") ||
         issuer == QStringLiteral("accounts.google.com");
}

int refusePassword(char *, int, int, void *) { return 0; }

Key loadDpopKey(const QByteArray &pem) {
  if (pem.isEmpty() || pem.size() > 4096 || pem.contains('\0'))
    return {nullptr, EVP_PKEY_free};
  Bio bio(BIO_new_mem_buf(pem.constData(), int(pem.size())), BIO_free);
  if (!bio)
    return {nullptr, EVP_PKEY_free};
  Key key(PEM_read_bio_PrivateKey(bio.get(), nullptr, refusePassword, nullptr),
          EVP_PKEY_free);
  if (!key || EVP_PKEY_is_a(key.get(), "EC") != 1)
    return {nullptr, EVP_PKEY_free};
  char group[80]{};
  size_t length = 0;
  if (EVP_PKEY_get_utf8_string_param(key.get(), OSSL_PKEY_PARAM_GROUP_NAME,
                                     group, sizeof group, &length) != 1 ||
      QByteArray(group, qsizetype(length)) != "prime256v1")
    return {nullptr, EVP_PKEY_free};
  KeyContext context(EVP_PKEY_CTX_new_from_pkey(nullptr, key.get(), nullptr),
                     EVP_PKEY_CTX_free);
  if (!context || EVP_PKEY_private_check(context.get()) != 1 ||
      EVP_PKEY_pairwise_check(context.get()) != 1)
    return {nullptr, EVP_PKEY_free};
  QByteArray trailing(int(BIO_ctrl_pending(bio.get())), '\0');
  if (!trailing.isEmpty()) {
    if (BIO_read(bio.get(), trailing.data(), int(trailing.size())) !=
            trailing.size() ||
        !trailing.trimmed().isEmpty())
      return {nullptr, EVP_PKEY_free};
  }
  return key;
}

QByteArray coordinate(EVP_PKEY *key, const char *name) {
  BIGNUM *raw = nullptr;
  if (EVP_PKEY_get_bn_param(key, name, &raw) != 1)
    return {};
  Number number(raw, BN_free);
  QByteArray bytes(32, '\0');
  if (BN_bn2binpad(number.get(),
                   reinterpret_cast<unsigned char *>(bytes.data()),
                   int(bytes.size())) != bytes.size())
    return {};
  return base64Url(bytes);
}

} // namespace

bool verifyIdToken(const QByteArray &token, const QByteArray &trustedJwks,
                   const IdTokenContext &context, Identity *identity,
                   QString *error) {
  if (identity)
    *identity = {};
  if (error)
    *error = QStringLiteral("invalid-token");
  const qint64 now = context.nowSecs == 0 ? QDateTime::currentSecsSinceEpoch()
                                          : context.nowSecs;
  if (!identity || now <= 0 ||
      now > maximumExactInteger - 60 || !asciiText(context.clientId, 512) ||
      (!context.refresh && !asciiText(context.nonce, 512)) ||
      (context.refresh && (!asciiText(context.expectedSubject, 255) ||
                           !googleIssuer(context.expectedIssuer))))
    return false;
  OAuthCrypto::Rs256Token parsed;
  if (!OAuthCrypto::parseRs256Token(token, &parsed))
    return false;
  const auto &p = parsed.payload;
  Identity candidate;
  candidate.issuer = p.value(QStringLiteral("iss")).toString();
  candidate.subject = p.value(QStringLiteral("sub")).toString();
  if (!googleIssuer(candidate.issuer) || !asciiText(candidate.subject, 255) ||
      (!context.expectedSubject.isEmpty() &&
       candidate.subject != context.expectedSubject) ||
      (context.refresh && candidate.issuer != context.expectedIssuer))
    return false;
  const auto audience = p.value(QStringLiteral("aud"));
  // Only this Desktop client is trusted; additional audiences are not accepted.
  if (audience != context.clientId && audience != QJsonArray{context.clientId})
    return false;
  if (p.contains(QStringLiteral("azp")) &&
      p.value(QStringLiteral("azp")) != context.clientId)
    return false;
  if ((!context.refresh || p.contains(QStringLiteral("nonce"))) &&
      (!asciiText(context.nonce, 512) ||
       p.value(QStringLiteral("nonce")) != context.nonce))
    return false;
  if (!numericDate(p.value(QStringLiteral("iat")), &candidate.issuedAtSecs) ||
      !numericDate(p.value(QStringLiteral("exp")), &candidate.expiresAtSecs) ||
      candidate.issuedAtSecs > now + 60 || candidate.expiresAtSecs <= now ||
      candidate.expiresAtSecs <= candidate.issuedAtSecs)
    return false;
  qint64 notBefore = 0;
  if (p.contains(QStringLiteral("nbf")) &&
      (!numericDate(p.value(QStringLiteral("nbf")), &notBefore) ||
       notBefore > now))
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
  if (p.contains(QStringLiteral("email_verified"))) {
    if (!p.value(QStringLiteral("email_verified")).isBool())
      return false;
    candidate.emailVerified =
        p.value(QStringLiteral("email_verified")).toBool();
  }
  QJsonObject key;
  if (!OAuthCrypto::selectSigningKey(trustedJwks, parsed.keyId, &key, error) ||
      !OAuthCrypto::verifyRs256Signature(parsed, key, error))
    return false;
  *identity = std::move(candidate);
  if (error)
    error->clear();
  return true;
}

QByteArray randomUrlToken(int randomBytes) {
  return OAuthCrypto::randomUrlToken(randomBytes);
}

QByteArray pkceChallenge(const QByteArray &verifier) {
  return OAuthCrypto::pkceChallenge(verifier);
}

QByteArray generateDpopPrivateKey() {
  KeyContext context(EVP_PKEY_CTX_new_from_name(nullptr, "EC", nullptr),
                     EVP_PKEY_CTX_free);
  if (!context || EVP_PKEY_keygen_init(context.get()) != 1 ||
      EVP_PKEY_CTX_set_group_name(context.get(), "prime256v1") != 1)
    return {};
  EVP_PKEY *raw = nullptr;
  const int result = EVP_PKEY_generate(context.get(), &raw);
  Key key(raw, EVP_PKEY_free);
  Bio bio(BIO_new(BIO_s_mem()), BIO_free);
  if (result != 1 || !key || !bio ||
      PEM_write_bio_PrivateKey(bio.get(), key.get(), nullptr, nullptr, 0,
                               nullptr, nullptr) != 1)
    return {};
  char *data = nullptr;
  const auto size = BIO_get_mem_data(bio.get(), &data);
  return size > 0 && size <= 4096 ? QByteArray(data, size) : QByteArray{};
}

bool isValidDpopPrivateKey(const QByteArray &pem) {
  return bool(loadDpopKey(pem));
}

QByteArray dpopProof(const QByteArray &pem, const QByteArray &authorizationCode,
                     const QByteArray &nonce, qint64 nowSecs) {
  const qint64 now =
      nowSecs == 0 ? QDateTime::currentSecsSinceEpoch() : nowSecs;
  if (now <= 0 || now > maximumExactInteger ||
      authorizationCode.size() > 8192 || nonce.size() > 1024 ||
      (!nonce.isEmpty() && !asciiText(QString::fromLatin1(nonce), 1024)))
    return {};
  const auto key = loadDpopKey(pem);
  if (!key)
    return {};
  const auto x = coordinate(key.get(), OSSL_PKEY_PARAM_EC_PUB_X);
  const auto y = coordinate(key.get(), OSSL_PKEY_PARAM_EC_PUB_Y);
  const auto jti = authorizationCode.isEmpty()
                       ? randomUrlToken()
                       : base64Url(QCryptographicHash::hash(
                             authorizationCode, QCryptographicHash::Sha256));
  if (x.isEmpty() || y.isEmpty() || jti.isEmpty())
    return {};
  const QJsonObject header{
      {QStringLiteral("typ"), QStringLiteral("dpop+jwt")},
      {QStringLiteral("alg"), QStringLiteral("ES256")},
      {QStringLiteral("jwk"),
       QJsonObject{{QStringLiteral("kty"), QStringLiteral("EC")},
                   {QStringLiteral("crv"), QStringLiteral("P-256")},
                   {QStringLiteral("x"), QString::fromLatin1(x)},
                   {QStringLiteral("y"), QString::fromLatin1(y)}}}};
  QJsonObject payload{{QStringLiteral("jti"), QString::fromLatin1(jti)},
                      {QStringLiteral("htm"), QStringLiteral("POST")},
                      {QStringLiteral("htu"),
                       QStringLiteral("https://oauth2.googleapis.com/token")},
                      {QStringLiteral("iat"), now}};
  if (!nonce.isEmpty())
    payload.insert(QStringLiteral("nonce"), QString::fromLatin1(nonce));
  const auto input =
      base64Url(QJsonDocument(header).toJson(QJsonDocument::Compact)) + '.' +
      base64Url(QJsonDocument(payload).toJson(QJsonDocument::Compact));
  try {
    std::error_code error;
    const auto signature = jwt::algorithm::es256("", pem.toStdString())
                               .sign(input.toStdString(), error);
    if (error || signature.size() != 64)
      return {};
    return input + '.' + base64Url(QByteArray::fromStdString(signature));
  } catch (const std::exception &) {
    return {};
  }
}

} // namespace HyprShelld::GoogleCrypto
