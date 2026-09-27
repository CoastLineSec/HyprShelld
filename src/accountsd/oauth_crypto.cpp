#include "oauth_crypto.h"

#include "component/strict_json.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QSet>

#include <jwt-cpp/jwt.h>
#include <openssl/rand.h>

#include <cmath>
#include <memory>

namespace HyprShelld::OAuthCrypto {
namespace {

constexpr qsizetype maximumTokenBytes = 32 * 1024;
constexpr qsizetype maximumJwksBytes = 256 * 1024;
using Key = std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)>;
using KeyContext = std::unique_ptr<EVP_PKEY_CTX, decltype(&EVP_PKEY_CTX_free)>;
using Bio = std::unique_ptr<BIO, decltype(&BIO_free)>;
using Number = std::unique_ptr<BIGNUM, decltype(&BN_free)>;

std::string rsaPublicKey(const QJsonObject &jwk) {
  if (jwk.value(QStringLiteral("kty")) != QStringLiteral("RSA") ||
      (jwk.contains(QStringLiteral("alg")) &&
       jwk.value(QStringLiteral("alg")) != QStringLiteral("RS256")) ||
      (jwk.contains(QStringLiteral("use")) &&
       jwk.value(QStringLiteral("use")) != QStringLiteral("sig")))
    return {};
  if (jwk.contains(QStringLiteral("key_ops")) &&
      jwk.value(QStringLiteral("key_ops")) !=
          QJsonArray{QStringLiteral("verify")})
    return {};
  for (const auto *name : {"d", "p", "q", "dp", "dq", "qi", "oth"}) {
    if (jwk.contains(QLatin1String(name)))
      return {};
  }
  const auto modulusText = jwk.value(QStringLiteral("n")).toString().toLatin1();
  const auto exponentText =
      jwk.value(QStringLiteral("e")).toString().toLatin1();
  const auto modulus = decodeBase64Url(modulusText);
  const auto exponent = decodeBase64Url(exponentText);
  if (modulus.size() < 256 || modulus.size() > 1024 ||
      static_cast<unsigned char>(modulus.front()) == 0 || exponent.isEmpty() ||
      exponent.size() > 4 || static_cast<unsigned char>(exponent.front()) == 0)
    return {};
  Number n(
      BN_bin2bn(reinterpret_cast<const unsigned char *>(modulus.constData()),
                int(modulus.size()), nullptr),
      BN_free);
  Number e(
      BN_bin2bn(reinterpret_cast<const unsigned char *>(exponent.constData()),
                int(exponent.size()), nullptr),
      BN_free);
  if (!n || !e || BN_num_bits(n.get()) < 2048 || BN_num_bits(n.get()) > 8192 ||
      !BN_is_odd(n.get()) || !BN_is_odd(e.get()) ||
      BN_get_word(e.get()) < 65537)
    return {};
  const auto pem = jwt::helper::create_public_key_from_rsa_components(
      modulusText.toStdString(), exponentText.toStdString());
  Bio bio(BIO_new_mem_buf(pem.data(), int(pem.size())), BIO_free);
  if (!bio)
    return {};
  Key key(PEM_read_bio_PUBKEY(bio.get(), nullptr, nullptr, nullptr),
          EVP_PKEY_free);
  KeyContext context(
      key ? EVP_PKEY_CTX_new_from_pkey(nullptr, key.get(), nullptr) : nullptr,
      EVP_PKEY_CTX_free);
  return context && EVP_PKEY_public_check(context.get()) == 1 ? pem
                                                              : std::string{};
}

} // namespace

QByteArray base64Url(const QByteArray &bytes) {
  return bytes.toBase64(QByteArray::Base64UrlEncoding |
                        QByteArray::OmitTrailingEquals);
}

QByteArray decodeBase64Url(const QByteArray &text) {
  if (text.isEmpty())
    return {};
  for (const char ch : text) {
    if (!((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
          (ch >= '0' && ch <= '9') || ch == '-' || ch == '_'))
      return {};
  }
  const auto decoded =
      QByteArray::fromBase64(text, QByteArray::Base64UrlEncoding |
                                       QByteArray::AbortOnBase64DecodingErrors);
  return base64Url(decoded) == text ? decoded : QByteArray{};
}

bool asciiText(const QString &value, qsizetype maximum) {
  if (value.isEmpty() || value.size() > maximum)
    return false;
  for (const QChar ch : value) {
    if (ch.unicode() < 0x21 || ch.unicode() > 0x7e)
      return false;
  }
  return true;
}

bool displayText(const QJsonValue &value, qsizetype maximum) {
  if (!value.isString() || value.toString().size() > maximum)
    return false;
  for (const QChar ch : value.toString()) {
    if (ch.isNull() || ch.category() == QChar::Other_Control ||
        ch.category() == QChar::Other_Format ||
        ch.category() == QChar::Separator_Line ||
        ch.category() == QChar::Separator_Paragraph)
      return false;
  }
  return true;
}

bool numericDate(const QJsonValue &value, qint64 *result) {
  if (!result || !value.isDouble())
    return false;
  const double number = value.toDouble();
  if (!std::isfinite(number) || number < 0 || number > maximumExactInteger ||
      std::floor(number) != number)
    return false;
  *result = static_cast<qint64>(number);
  return true;
}

bool parseRs256Token(const QByteArray &encoded, Rs256Token *token) {
  if (token)
    *token = {};
  if (!token || encoded.size() > maximumTokenBytes)
    return false;
  const auto parts = encoded.split('.');
  if (parts.size() != 3)
    return false;
  const auto header =
      Components::parseStrictJsonObject(decodeBase64Url(parts[0]), {4096, 8});
  const auto payload = Components::parseStrictJsonObject(
      decodeBase64Url(parts[1]), {maximumTokenBytes, 8});
  const auto signature = decodeBase64Url(parts[2]);
  if (!header || !payload || signature.size() < 256 || signature.size() > 1024)
    return false;
  const auto &h = *header.value;
  const auto kid = h.value(QStringLiteral("kid")).toString();
  if (h.value(QStringLiteral("alg")) != QStringLiteral("RS256") ||
      !asciiText(kid, 256) || h.contains(QStringLiteral("crit")) ||
      h.contains(QStringLiteral("b64")) ||
      (h.contains(QStringLiteral("typ")) &&
       h.value(QStringLiteral("typ")) != QStringLiteral("JWT")))
    return false;
  for (const auto *name : {"jku", "jwk", "x5u", "x5c"}) {
    if (h.contains(QLatin1String(name)))
      return false;
  }
  *token = {*payload.value, kid, parts[0] + '.' + parts[1], signature};
  return true;
}

bool selectSigningKey(const QByteArray &trustedJwks, const QString &keyId,
                      QJsonObject *key, QString *error) {
  if (key)
    *key = {};
  if (error)
    *error = QStringLiteral("invalid-keys");
  if (!key || !asciiText(keyId, 256))
    return false;
  const auto parsed =
      Components::parseStrictJsonObject(trustedJwks, {maximumJwksBytes, 8});
  if (!parsed || !parsed.value->value(QStringLiteral("keys")).isArray())
    return false;
  const auto keys = parsed.value->value(QStringLiteral("keys")).toArray();
  if (keys.isEmpty() || keys.size() > 32)
    return false;
  QSet<QString> identifiers;
  QJsonObject selected;
  for (const auto &value : keys) {
    const auto object = value.toObject();
    const auto id = object.value(QStringLiteral("kid")).toString();
    if (!value.isObject() || !asciiText(id, 256) || identifiers.contains(id))
      return false;
    identifiers.insert(id);
    if (id == keyId)
      selected = object;
  }
  if (selected.isEmpty()) {
    if (error)
      *error = QStringLiteral("unknown-key");
    return false;
  }
  *key = std::move(selected);
  if (error)
    error->clear();
  return true;
}

bool verifyRs256Signature(const Rs256Token &token, const QJsonObject &key,
                          QString *error) {
  if (error)
    *error = QStringLiteral("invalid-token");
  try {
    const auto pem = rsaPublicKey(key);
    if (pem.empty()) {
      if (error)
        *error = QStringLiteral("invalid-keys");
      return false;
    }
    std::error_code verificationError;
    jwt::algorithm::rs256(pem, "").verify(token.signingInput.toStdString(),
                                          token.signature.toStdString(),
                                          verificationError);
    if (verificationError)
      return false;
  } catch (const std::exception &) {
    return false;
  }
  if (error)
    error->clear();
  return true;
}

QByteArray randomUrlToken(int randomBytes) {
  if (randomBytes < 32 || randomBytes > 96)
    return {};
  QByteArray bytes(randomBytes, '\0');
  if (RAND_bytes(reinterpret_cast<unsigned char *>(bytes.data()),
                 randomBytes) != 1)
    return {};
  return base64Url(bytes);
}

QByteArray pkceChallenge(const QByteArray &verifier) {
  if (verifier.size() < 43 || verifier.size() > 128)
    return {};
  for (const char ch : verifier) {
    if (!((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
          (ch >= '0' && ch <= '9') || ch == '-' || ch == '.' || ch == '_' ||
          ch == '~'))
      return {};
  }
  return base64Url(
      QCryptographicHash::hash(verifier, QCryptographicHash::Sha256));
}

} // namespace HyprShelld::OAuthCrypto
