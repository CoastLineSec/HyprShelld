#include "accountsd/google_crypto.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QTest>

#include <jwt-cpp/jwt.h>
#include <openssl/core_names.h>

#include <memory>

using namespace HyprShelld::GoogleCrypto;

namespace {

constexpr qint64 now = 2000;

QByteArray json(const QJsonObject &object) {
  return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

QByteArray base64(const QByteArray &bytes) {
  return bytes.toBase64(QByteArray::Base64UrlEncoding |
                        QByteArray::OmitTrailingEquals);
}

QJsonObject header(const QString &kid = QStringLiteral("key-one")) {
  return {{"alg", "RS256"}, {"typ", "JWT"}, {"kid", kid}};
}

QJsonObject payload() {
  return {{"iss", "https://accounts.google.com"},
          {"sub", "subject-one"},
          {"aud", "desktop-client"},
          {"nonce", "initial-nonce"},
          {"iat", now - 10},
          {"exp", now + 3600},
          {"name", "Sample Person"},
          {"email", "sample@example.test"},
          {"email_verified", true}};
}

IdTokenContext initialContext() {
  IdTokenContext context;
  context.clientId = QStringLiteral("desktop-client");
  context.nonce = QStringLiteral("initial-nonce");
  context.nowSecs = now;
  return context;
}

struct FixtureKey final {
  QByteArray privatePem;
  QByteArray publicPem;
  QJsonObject jwk;
};

FixtureKey generateKey(const char *kind, const QString &kid, int bits = 2048,
                       const char *group = nullptr) {
  FixtureKey result;
  std::unique_ptr<EVP_PKEY_CTX, decltype(&EVP_PKEY_CTX_free)> context(
      EVP_PKEY_CTX_new_from_name(nullptr, kind, nullptr), EVP_PKEY_CTX_free);
  if (!context || EVP_PKEY_keygen_init(context.get()) != 1)
    return result;
  if (group) {
    if (EVP_PKEY_CTX_set_group_name(context.get(), group) != 1)
      return result;
  } else if (EVP_PKEY_CTX_set_rsa_keygen_bits(context.get(), bits) != 1) {
    return result;
  }
  EVP_PKEY *raw = nullptr;
  const int status = EVP_PKEY_generate(context.get(), &raw);
  std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)> key(raw, EVP_PKEY_free);
  if (status != 1 || !key)
    return result;
  const auto exportPem = [&](bool privateKey) {
    std::unique_ptr<BIO, decltype(&BIO_free)> bio(BIO_new(BIO_s_mem()),
                                                  BIO_free);
    if (!bio)
      return QByteArray{};
    const int ok = privateKey
                       ? PEM_write_bio_PrivateKey(bio.get(), key.get(), nullptr,
                                                  nullptr, 0, nullptr, nullptr)
                       : PEM_write_bio_PUBKEY(bio.get(), key.get());
    char *bytes = nullptr;
    const auto size = BIO_get_mem_data(bio.get(), &bytes);
    return ok == 1 && size > 0 ? QByteArray(bytes, size) : QByteArray{};
  };
  result.privatePem = exportPem(true);
  result.publicPem = exportPem(false);
  if (group)
    return result;
  const auto component = [&](const char *name) {
    BIGNUM *rawNumber = nullptr;
    if (EVP_PKEY_get_bn_param(key.get(), name, &rawNumber) != 1)
      return QString{};
    std::unique_ptr<BIGNUM, decltype(&BN_free)> number(rawNumber, BN_free);
    QByteArray bytes(BN_num_bytes(number.get()), '\0');
    if (BN_bn2bin(number.get(), reinterpret_cast<unsigned char *>(
                                    bytes.data())) != bytes.size())
      return QString{};
    return QString::fromLatin1(base64(bytes));
  };
  result.jwk = {{"kty", "RSA"},
                {"kid", kid},
                {"alg", "RS256"},
                {"use", "sig"},
                {"n", component(OSSL_PKEY_PARAM_RSA_N)},
                {"e", component(OSSL_PKEY_PARAM_RSA_E)}};
  return result;
}

QByteArray signRaw(const QByteArray &h, const QByteArray &p,
                   const QByteArray &pem) {
  try {
    const auto input = base64(h) + '.' + base64(p);
    std::error_code error;
    const auto signature = jwt::algorithm::rs256("", pem.toStdString())
                               .sign(input.toStdString(), error);
    return error ? QByteArray{}
                 : input + '.' + base64(QByteArray::fromStdString(signature));
  } catch (const std::exception &) {
    return {};
  }
}

QByteArray sign(const QJsonObject &h, const QJsonObject &p,
                const QByteArray &pem) {
  return signRaw(json(h), json(p), pem);
}

QByteArray jwks(const QJsonArray &keys) { return json({{"keys", keys}}); }

} // namespace

class GoogleCryptoTest final : public QObject {
  Q_OBJECT

private slots:
  void initTestCase();
  void validIdentity();
  void claimPolicy_data();
  void claimPolicy();
  void headerPolicy_data();
  void headerPolicy();
  void strictInput();
  void keyPolicy_data();
  void keyPolicy();
  void keySelectionAndSignature();
  void refreshBinding();
  void randomAndPkce();
  void dpopKeyPolicy();
  void dpopProofPolicy();

private:
  FixtureKey first_;
  FixtureKey second_;
  FixtureKey weak_;
  QByteArray keys_;
};

void GoogleCryptoTest::initTestCase() {
  first_ = generateKey("RSA", QStringLiteral("key-one"));
  second_ = generateKey("RSA", QStringLiteral("key-two"));
  weak_ = generateKey("RSA", QStringLiteral("weak"), 1024);
  QVERIFY(!first_.privatePem.isEmpty());
  QVERIFY(!second_.privatePem.isEmpty());
  QVERIFY(!weak_.privatePem.isEmpty());
  QVERIFY(!first_.jwk.value("n").toString().isEmpty());
  keys_ = jwks({first_.jwk, second_.jwk});
}

void GoogleCryptoTest::validIdentity() {
  const auto token = sign(header(), payload(), first_.privatePem);
  QVERIFY(!token.isEmpty());
  Identity identity;
  QString error;
  QVERIFY(verifyIdToken(token, keys_, initialContext(), &identity, &error));
  QVERIFY(error.isEmpty());
  QCOMPARE(identity.issuer, QStringLiteral("https://accounts.google.com"));
  QCOMPARE(identity.subject, QStringLiteral("subject-one"));
  QCOMPARE(identity.displayName, QStringLiteral("Sample Person"));
  QCOMPARE(identity.email, QStringLiteral("sample@example.test"));
  QVERIFY(identity.emailVerified);
  QCOMPARE(identity.issuedAtSecs, now - 10);
  QCOMPARE(identity.expiresAtSecs, now + 3600);

  auto p = payload();
  p["iss"] = "accounts.google.com";
  p["aud"] = QJsonArray{"desktop-client"};
  p["azp"] = "desktop-client";
  p["iat"] = now + 60;
  p["nbf"] = now;
  p["name"] = QString::fromUtf8("\xf0\x9f\x8c\xbb Sample");
  const auto alternate = sign(header(), p, first_.privatePem);
  QVERIFY(!alternate.isEmpty());
  QVERIFY(verifyIdToken(alternate, keys_, initialContext(), &identity));
  QCOMPARE(identity.issuer, QStringLiteral("accounts.google.com"));
  QCOMPARE(identity.displayName, p.value("name").toString());
  p.remove("name");
  p.remove("email");
  p.remove("email_verified");
  p.remove("nbf");
  p.remove("azp");
  p["iat"] = 1;
  auto h = header();
  h.remove("typ");
  QVERIFY(verifyIdToken(sign(h, p, first_.privatePem), keys_, initialContext(),
                        &identity));
  QVERIFY(identity.displayName.isEmpty());
  QVERIFY(identity.email.isEmpty());
  QVERIFY(!identity.emailVerified);
  p["email"] = "";
  QVERIFY(verifyIdToken(sign(h, p, first_.privatePem), keys_, initialContext(),
                        &identity));
  QVERIFY(identity.email.isEmpty());
  QVERIFY(!verifyIdToken(token, keys_, initialContext(), nullptr));

  p["name"] = QString(256, u'n');
  p["email"] = QString(256, u'e');
  QVERIFY(verifyIdToken(sign(h, p, first_.privatePem), keys_, initialContext(),
                        &identity));
  QCOMPARE(identity.displayName.size(), 256);
  QCOMPARE(identity.email.size(), 256);
}

void GoogleCryptoTest::claimPolicy_data() {
  QTest::addColumn<QJsonObject>("claims");
  const auto change = [&](const char *row, const char *name,
                          const QJsonValue &value) {
    auto p = payload();
    p[QLatin1String(name)] = value;
    QTest::newRow(row) << p;
  };
  for (const auto *name : {"iss", "sub", "aud", "iat", "exp", "nonce"}) {
    auto p = payload();
    p.remove(QLatin1String(name));
    QTest::newRow(
        qPrintable(QStringLiteral("missing-%1").arg(QLatin1String(name))))
        << p;
    change(qPrintable(QStringLiteral("null-%1").arg(QLatin1String(name))), name,
           QJsonValue::Null);
    change(qPrintable(QStringLiteral("bool-%1").arg(QLatin1String(name))), name,
           true);
  }
  change("issuer-untrusted", "iss", "https://issuer.invalid");
  change("issuer-trailing-slash", "iss", "https://accounts.google.com/");
  change("subject-empty", "sub", "");
  change("subject-numeric", "sub", 123);
  change("subject-long", "sub", QString(256, u'x'));
  change("subject-control", "sub", "subject\n");
  change("subject-unicode", "sub", QString::fromUtf8("\xc3\xa9"));
  change("audience-wrong", "aud", "other-client");
  change("audience-wrong-array", "aud", QJsonArray{"other-client"});
  change("audience-mixed-array", "aud", QJsonArray{"desktop-client", 123});
  change("audience-untrusted-extra", "aud",
         QJsonArray{"desktop-client", "other-client"});
  change("audience-duplicate", "aud",
         QJsonArray{"desktop-client", "desktop-client"});
  change("authorized-party-wrong", "azp", "other-client");
  change("authorized-party-number", "azp", 123);
  auto multi = payload();
  multi["aud"] = QJsonArray{"desktop-client", "other-client"};
  multi["azp"] = "desktop-client";
  QTest::newRow("audience-extra-with-correct-azp") << multi;
  change("nonce-wrong", "nonce", "wrong");
  change("nonce-number", "nonce", 123);
  change("issued-string", "iat", "1990");
  change("issued-future", "iat", now + 61);
  change("issued-fraction", "iat", 1990.5);
  change("issued-negative", "iat", -1);
  change("expiry-string", "exp", "5600");
  change("expiry-equality", "exp", now);
  change("expiry-past", "exp", now - 1);
  change("expiry-fraction", "exp", 5600.5);
  change("expiry-negative", "exp", -1);
  change("expiry-inexact-range", "exp", 9007199254740992.0);
  change("not-before-future", "nbf", now + 1);
  change("not-before-string", "nbf", "2000");
  change("not-before-null", "nbf", QJsonValue::Null);
  change("name-control", "name", "Sample\nPerson");
  change("name-long", "name", QString(257, u'x'));
  change("name-line-separator", "name", QStringLiteral("Sample\u2028Person"));
  change("name-paragraph-separator", "name",
         QStringLiteral("Sample\u2029Person"));
  change("name-object", "name", QJsonObject{});
  change("email-long", "email", QString(257, u'x'));
  change("email-control", "email", "sample\n@example.test");
  change("verified-string", "email_verified", "true");
  change("verified-number", "email_verified", 1);
  auto inverted = payload();
  inverted["iat"] = now + 30;
  inverted["exp"] = now + 20;
  QTest::newRow("expiry-before-issued") << inverted;
}

void GoogleCryptoTest::claimPolicy() {
  QFETCH(QJsonObject, claims);
  const auto token = sign(header(), claims, first_.privatePem);
  QVERIFY(!token.isEmpty());
  Identity identity;
  identity.subject = QStringLiteral("stale");
  QString error;
  QVERIFY(!verifyIdToken(token, keys_, initialContext(), &identity, &error));
  QCOMPARE(error, QStringLiteral("invalid-token"));
  QVERIFY(identity.subject.isEmpty());
}

void GoogleCryptoTest::headerPolicy_data() {
  QTest::addColumn<QJsonObject>("headers");
  const auto change = [&](const char *row, const char *name,
                          const QJsonValue &value) {
    auto h = header();
    h[QLatin1String(name)] = value;
    QTest::newRow(row) << h;
  };
  change("unsigned-algorithm", "alg", "none");
  change("hmac-confusion", "alg", "HS256");
  change("different-rsa-algorithm", "alg", "RS512");
  change("algorithm-null", "alg", QJsonValue::Null);
  change("kid-empty", "kid", "");
  change("kid-number", "kid", 1);
  change("kid-long", "kid", QString(257, u'x'));
  change("unsupported-critical", "crit", QJsonArray{"unknown"});
  change("empty-critical", "crit", QJsonArray{});
  change("unencoded-payload", "b64", false);
  change("type-wrong", "typ", "dpop+jwt");
  change("type-number", "typ", 1);
  change("untrusted-key-url", "jku", "https://keys.invalid");
  change("untrusted-key", "jwk", QJsonObject{});
  change("untrusted-certificate-url", "x5u", "https://keys.invalid");
  change("untrusted-certificate", "x5c", QJsonArray{});
}

void GoogleCryptoTest::headerPolicy() {
  QFETCH(QJsonObject, headers);
  const auto token = sign(headers, payload(), first_.privatePem);
  QVERIFY(!token.isEmpty());
  Identity identity;
  QString error;
  QVERIFY(!verifyIdToken(token, keys_, initialContext(), &identity, &error));
  QCOMPARE(error, QStringLiteral("invalid-token"));
}

void GoogleCryptoTest::strictInput() {
  Identity identity;
  const auto token = sign(header(), payload(), first_.privatePem);
  QVERIFY(!token.isEmpty());
  const QList<QByteArray> invalid{
      {},
      "!!.!!.!!",
      token + ".extra",
      token + '=',
      QByteArray(32769, 'x'),
      signRaw("[]", json(payload()), first_.privatePem),
      signRaw(json(header()), "[]", first_.privatePem),
      signRaw(json(header()), json(payload()) + " trailing", first_.privatePem),
      signRaw("{\"alg\":\"RS256\",\"alg\":\"RS256\",\"kid\":\"key-one\"}",
              json(payload()), first_.privatePem),
      signRaw(json(header()),
              "{\"iss\":\"https://accounts.google.com\",\"iss\":\"https://"
              "accounts.google.com\"}",
              first_.privatePem)};
  for (const auto &value : invalid)
    QVERIFY(!verifyIdToken(value, keys_, initialContext(), &identity));
  auto p = payload();
  const auto raw = json(p);
  const auto nested =
      raw.first(raw.size() - 1) + ",\"extra\":{\"a\":1,\"a\":1}}";
  const auto nestedToken = signRaw(json(header()), nested, first_.privatePem);
  QVERIFY(!nestedToken.isEmpty());
  QVERIFY(!verifyIdToken(nestedToken, keys_, initialContext(), &identity));
  for (const auto &invalidName : {QByteArray("\\ud800"), QByteArray("\\udc00"),
                                  QByteArray("\\ud800\\u0041"),
                                  QByteArray("\xed\xa0\x80")}) {
    auto invalidUnicode = raw;
    invalidUnicode.replace("Sample Person", invalidName);
    const auto invalidToken =
        signRaw(json(header()), invalidUnicode, first_.privatePem);
    QVERIFY(!invalidToken.isEmpty());
    QVERIFY(!verifyIdToken(invalidToken, keys_, initialContext(), &identity));
  }
  auto context = initialContext();
  context.nonce.clear();
  QVERIFY(!verifyIdToken(token, keys_, context, &identity));
  context = initialContext();
  context.clientId.clear();
  QVERIFY(!verifyIdToken(token, keys_, context, &identity));
  context = initialContext();
  context.nowSecs = -1;
  QVERIFY(!verifyIdToken(token, keys_, context, &identity));
}

void GoogleCryptoTest::keyPolicy_data() {
  QTest::addColumn<QByteArray>("keySet");
  const auto change = [&](const char *row, const char *name,
                          const QJsonValue &value) {
    auto key = first_.jwk;
    key[QLatin1String(name)] = value;
    QTest::newRow(row) << jwks({key});
  };
  QTest::newRow("invalid-json") << QByteArray("broken");
  QTest::newRow("empty-keys") << jwks({});
  QTest::newRow("keys-object") << json({{"keys", QJsonObject{}}});
  QTest::newRow("too-large") << QByteArray(256 * 1024 + 1, ' ');
  QTest::newRow("duplicate-kid") << jwks({first_.jwk, first_.jwk});
  QTest::newRow("non-object-key") << jwks({first_.jwk, "invalid"});
  QJsonArray tooMany;
  for (int index = 0; index < 33; ++index) {
    auto key = first_.jwk;
    key["kid"] = QString::number(index);
    tooMany.append(key);
  }
  QTest::newRow("too-many-keys") << jwks(tooMany);
  auto duplicateKey = json(first_.jwk);
  duplicateKey.chop(1);
  duplicateKey += ",\"kid\":\"key-one\"}";
  QTest::newRow("duplicate-json-key")
      << QByteArray("{\"keys\":[") + duplicateKey + "]}";
  change("key-type", "kty", "EC");
  change("key-algorithm", "alg", "HS256");
  change("key-use", "use", "enc");
  change("key-operations", "key_ops", QJsonArray{"sign"});
  change("key-operations-type", "key_ops", "verify");
  change("private-key-material", "d", "AQAB");
  change("missing-modulus", "n", QJsonValue::Null);
  change("invalid-modulus", "n", "***");
  change("modulus-padding", "n", first_.jwk.value("n").toString() + '=');
  change("oversized-modulus", "n",
         QString::fromLatin1(base64(QByteArray(1025, char(0xff)))));
  change("undersized-modulus", "n", weak_.jwk.value("n"));
  const auto modulus =
      QByteArray::fromBase64(first_.jwk.value("n").toString().toLatin1(),
                             QByteArray::Base64UrlEncoding);
  change("leading-zero-modulus", "n",
         QString::fromLatin1(base64(QByteArray(1, '\0') + modulus)));
  auto even = modulus;
  even.back() = char(static_cast<unsigned char>(even.back()) & 0xfe);
  change("even-modulus", "n", QString::fromLatin1(base64(even)));
  change("small-exponent", "e", "Aw");
  change("even-exponent", "e", "AQAC");
  change("zero-exponent", "e", "AA");
  change("leading-zero-exponent", "e", "AAEAAQ");
  change("large-exponent", "e", "AQAAAAE");
}

void GoogleCryptoTest::keyPolicy() {
  QFETCH(QByteArray, keySet);
  const auto token = sign(header(), payload(), first_.privatePem);
  QVERIFY(!token.isEmpty());
  Identity identity;
  QString error;
  QVERIFY(!verifyIdToken(token, keySet, initialContext(), &identity, &error));
  QCOMPARE(error, QStringLiteral("invalid-keys"));
}

void GoogleCryptoTest::keySelectionAndSignature() {
  Identity identity;
  QString error;
  const auto token = sign(header(), payload(), first_.privatePem);
  QVERIFY(!token.isEmpty());
  QVERIFY(verifyIdToken(sign(header("key-two"), payload(), second_.privatePem),
                        keys_, initialContext(), &identity));
  QVERIFY(!verifyIdToken(sign(header("absent"), payload(), first_.privatePem),
                         keys_, initialContext(), &identity, &error));
  QCOMPARE(error, QStringLiteral("unknown-key"));
  auto wrong = second_.jwk;
  wrong["kid"] = "key-one";
  QVERIFY(!verifyIdToken(token, jwks({wrong}), initialContext(), &identity,
                         &error));
  QCOMPARE(error, QStringLiteral("invalid-token"));
  auto altered = token;
  const auto position = altered.lastIndexOf('.') + 1;
  altered[position] = altered[position] == 'A' ? 'B' : 'A';
  QVERIFY(!verifyIdToken(altered, keys_, initialContext(), &identity));
  auto p = payload();
  p["sub"] = "different-subject";
  auto tampered = base64(json(header())) + '.' + base64(json(p)) +
                  token.sliced(token.lastIndexOf('.'));
  QVERIFY(!verifyIdToken(tampered, keys_, initialContext(), &identity));
  auto minimalKey = first_.jwk;
  minimalKey.remove("alg");
  minimalKey.remove("use");
  minimalKey["key_ops"] = QJsonArray{"verify"};
  QVERIFY(
      verifyIdToken(token, jwks({minimalKey}), initialContext(), &identity));
  auto context = initialContext();
  context.expectedSubject = QStringLiteral("other");
  QVERIFY(!verifyIdToken(token, keys_, context, &identity));
}

void GoogleCryptoTest::refreshBinding() {
  Identity identity;
  auto context = initialContext();
  context.refresh = true;
  context.expectedSubject = QStringLiteral("subject-one");
  context.expectedIssuer = QStringLiteral("https://accounts.google.com");
  auto p = payload();
  p.remove("nonce");
  QVERIFY(verifyIdToken(sign(header(), p, first_.privatePem), keys_, context,
                        &identity));
  p["nonce"] = "initial-nonce";
  QVERIFY(verifyIdToken(sign(header(), p, first_.privatePem), keys_, context,
                        &identity));
  p["nonce"] = "new-nonce";
  QVERIFY(!verifyIdToken(sign(header(), p, first_.privatePem), keys_, context,
                         &identity));
  p.remove("nonce");
  p["sub"] = "different-subject";
  QVERIFY(!verifyIdToken(sign(header(), p, first_.privatePem), keys_, context,
                         &identity));
  p["sub"] = "subject-one";
  p["aud"] = "different-client";
  QVERIFY(!verifyIdToken(sign(header(), p, first_.privatePem), keys_, context,
                         &identity));
  p["aud"] = "desktop-client";
  p["iss"] = "accounts.google.com";
  QVERIFY(!verifyIdToken(sign(header(), p, first_.privatePem), keys_, context,
                         &identity));
  p["iss"] = "https://accounts.google.com";
  context.expectedSubject.clear();
  QVERIFY(!verifyIdToken(sign(header(), p, first_.privatePem), keys_, context,
                         &identity));
  context.expectedSubject = QStringLiteral("subject-one");
  context.expectedIssuer.clear();
  QVERIFY(!verifyIdToken(sign(header(), p, first_.privatePem), keys_, context,
                         &identity));
}

void GoogleCryptoTest::randomAndPkce() {
  QCOMPARE(pkceChallenge("dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjXk"),
           QByteArray("E9Melhoa2OwvFrEMTJguCHaoeK1t8URWbuGJSstw-cM"));
  QSet<QByteArray> tokens;
  for (int i = 0; i < 128; ++i) {
    const auto value = randomUrlToken();
    QCOMPARE(value.size(), 43);
    QVERIFY(!tokens.contains(value));
    tokens.insert(value);
    QCOMPARE(pkceChallenge(value).size(), 43);
    QVERIFY(!value.contains('='));
  }
  QCOMPARE(randomUrlToken(96).size(), 128);
  QVERIFY(randomUrlToken(31).isEmpty());
  QVERIFY(randomUrlToken(97).isEmpty());
  QVERIFY(pkceChallenge(QByteArray(42, 'x')).isEmpty());
  QVERIFY(pkceChallenge(QByteArray(129, 'x')).isEmpty());
  QVERIFY(pkceChallenge(QByteArray(43, '+')).isEmpty());
  QVERIFY(!pkceChallenge(QByteArray(43, '~')).isEmpty());
}

void GoogleCryptoTest::dpopKeyPolicy() {
  const auto key = generateDpopPrivateKey();
  const auto other = generateDpopPrivateKey();
  QVERIFY(!key.isEmpty());
  QVERIFY(!other.isEmpty());
  QVERIFY(key != other);
  QVERIFY(isValidDpopPrivateKey(key));
  QVERIFY(isValidDpopPrivateKey(key + "\n"));
  QVERIFY(!isValidDpopPrivateKey({}));
  QVERIFY(!isValidDpopPrivateKey(QByteArray(4097, 'x')));
  QVERIFY(!isValidDpopPrivateKey(first_.privatePem));
  QVERIFY(!isValidDpopPrivateKey(first_.publicPem));
  QVERIFY(!isValidDpopPrivateKey(key + other));
  QVERIFY(!isValidDpopPrivateKey(key + QByteArray(1, '\0')));
  const auto wrongCurve = generateKey("EC", {}, 0, "secp384r1");
  QVERIFY(!wrongCurve.privatePem.isEmpty());
  QVERIFY(!isValidDpopPrivateKey(wrongCurve.privatePem));
  QVERIFY(dpopProof(wrongCurve.privatePem).isEmpty());
  QVERIFY(dpopProof(first_.privatePem).isEmpty());
  QVERIFY(dpopProof(key, {}, {}, -1).isEmpty());
  QVERIFY(dpopProof(key, QByteArray(8193, 'x')).isEmpty());
  QVERIFY(dpopProof(key, {}, QByteArray(1025, 'x')).isEmpty());
  QVERIFY(dpopProof(key, {}, "nonce\r\n").isEmpty());
}

void GoogleCryptoTest::dpopProofPolicy() {
  const auto privateKey = generateDpopPrivateKey();
  QVERIFY(!privateKey.isEmpty());
  const auto proof =
      dpopProof(privateKey, "synthetic-code", "server-nonce", now);
  QVERIFY(!proof.isEmpty());
  const auto parts = proof.split('.');
  QCOMPARE(parts.size(), 3);
  const auto h =
      QJsonDocument::fromJson(
          QByteArray::fromBase64(parts[0], QByteArray::Base64UrlEncoding))
          .object();
  const auto p =
      QJsonDocument::fromJson(
          QByteArray::fromBase64(parts[1], QByteArray::Base64UrlEncoding))
          .object();
  const auto jwk = h.value("jwk").toObject();
  QCOMPARE(h.size(), 3);
  QCOMPARE(h.value("typ").toString(), QStringLiteral("dpop+jwt"));
  QCOMPARE(h.value("alg").toString(), QStringLiteral("ES256"));
  QCOMPARE(jwk.size(), 4);
  QCOMPARE(jwk.value("kty").toString(), QStringLiteral("EC"));
  QCOMPARE(jwk.value("crv").toString(), QStringLiteral("P-256"));
  QCOMPARE(QByteArray::fromBase64(jwk.value("x").toString().toLatin1(),
                                  QByteArray::Base64UrlEncoding)
               .size(),
           32);
  QCOMPARE(QByteArray::fromBase64(jwk.value("y").toString().toLatin1(),
                                  QByteArray::Base64UrlEncoding)
               .size(),
           32);
  QCOMPARE(p.value("jti").toString().toLatin1(),
           base64(QCryptographicHash::hash("synthetic-code",
                                           QCryptographicHash::Sha256)));
  QCOMPARE(p.value("htm").toString(), QStringLiteral("POST"));
  QCOMPARE(p.value("htu").toString(),
           QStringLiteral("https://oauth2.googleapis.com/token"));
  QCOMPARE(p.value("iat").toInteger(), now);
  QCOMPARE(p.value("nonce").toString(), QStringLiteral("server-nonce"));
  const auto signature =
      QByteArray::fromBase64(parts[2], QByteArray::Base64UrlEncoding);
  QCOMPARE(signature.size(), 64);

  // Reconstruct the verification key from the actual public JWK, not the
  // private fixture key, so coordinates and signature encoding are verified
  // together.
  const auto publicKey = jwt::helper::create_public_key_from_ec_components(
      jwk.value("crv").toString().toStdString(),
      jwk.value("x").toString().toStdString(),
      jwk.value("y").toString().toStdString());
  std::error_code error;
  jwt::algorithm::es256(publicKey, "")
      .verify((parts[0] + '.' + parts[1]).toStdString(),
              signature.toStdString(), error);
  QVERIFY(!error);
  auto damaged = signature;
  damaged[0] ^= 1;
  jwt::algorithm::es256(publicKey, "")
      .verify((parts[0] + '.' + parts[1]).toStdString(), damaged.toStdString(),
              error);
  QVERIFY(bool(error));
  const auto refreshOne =
      jwt::decode(dpopProof(privateKey, {}, {}, now).toStdString());
  const auto refreshTwo =
      jwt::decode(dpopProof(privateKey, {}, {}, now).toStdString());
  QVERIFY(refreshOne.get_id() != refreshTwo.get_id());
  QVERIFY(!refreshOne.has_payload_claim("nonce"));
  QCOMPARE(refreshOne.get_header_claim("jwk").to_json().serialize(),
           refreshTwo.get_header_claim("jwk").to_json().serialize());
}

QTEST_GUILESS_MAIN(GoogleCryptoTest)
#include "google_crypto_test.moc"
