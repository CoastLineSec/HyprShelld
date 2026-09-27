#include "accountsd/microsoft_crypto.h"
#include "accountsd/oauth_crypto.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <QTest>

#include <jwt-cpp/jwt.h>
#include <openssl/core_names.h>

#include <memory>

using namespace HyprShelld::MicrosoftCrypto;
namespace Crypto = HyprShelld::OAuthCrypto;

namespace {

constexpr qint64 now = 2000;
const QString clientId = QStringLiteral("12345678-1234-5678-9abc-123456789abc");
const QString organization =
    QStringLiteral("11111111-2222-3333-4444-555555555555");
const QString consumer = QStringLiteral("9188040d-6c67-4c5b-b112-36a304b66dad");
const QString keyIssuer =
    QStringLiteral("https://login.microsoftonline.com/{tenantid}/v2.0");

QString issuer(const QString &tenant) {
  return QStringLiteral("https://login.microsoftonline.com/%1/v2.0")
      .arg(tenant);
}

QByteArray json(const QJsonObject &value) {
  return QJsonDocument(value).toJson(QJsonDocument::Compact);
}

QJsonObject header(const QString &kid = QStringLiteral("key-one")) {
  return {{"alg", "RS256"}, {"typ", "JWT"}, {"kid", kid}};
}

QJsonObject payload(const QString &tenant = organization) {
  return {{"iss", issuer(tenant)},
          {"tid", tenant},
          {"ver", "2.0"},
          {"sub", "subject-one"},
          {"aud", clientId},
          {"nonce", "initial-nonce"},
          {"iat", now - 10},
          {"nbf", now - 10},
          {"exp", now + 3600},
          {"name", "Sample Person"},
          {"email", "sample@example.test"}};
}

IdTokenContext initialContext() {
  return {clientId, QStringLiteral("initial-nonce"), {}, {}, now, false};
}

struct FixtureKey final {
  QByteArray pem;
  QJsonObject jwk;
};

FixtureKey generateKey(const QString &kid, int bits = 2048) {
  FixtureKey result;
  std::unique_ptr<EVP_PKEY_CTX, decltype(&EVP_PKEY_CTX_free)> context(
      EVP_PKEY_CTX_new_from_name(nullptr, "RSA", nullptr), EVP_PKEY_CTX_free);
  if (!context || EVP_PKEY_keygen_init(context.get()) != 1 ||
      EVP_PKEY_CTX_set_rsa_keygen_bits(context.get(), bits) != 1)
    return result;
  EVP_PKEY *raw = nullptr;
  const int status = EVP_PKEY_generate(context.get(), &raw);
  std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)> key(raw, EVP_PKEY_free);
  if (status != 1 || !key)
    return result;
  std::unique_ptr<BIO, decltype(&BIO_free)> bio(BIO_new(BIO_s_mem()), BIO_free);
  if (!bio || PEM_write_bio_PrivateKey(bio.get(), key.get(), nullptr, nullptr,
                                       0, nullptr, nullptr) != 1)
    return result;
  char *bytes = nullptr;
  const auto size = BIO_get_mem_data(bio.get(), &bytes);
  if (size <= 0)
    return result;
  result.pem = QByteArray(bytes, size);
  const auto component = [&](const char *name) {
    BIGNUM *rawNumber = nullptr;
    if (EVP_PKEY_get_bn_param(key.get(), name, &rawNumber) != 1)
      return QString{};
    std::unique_ptr<BIGNUM, decltype(&BN_free)> number(rawNumber, BN_free);
    QByteArray encoded(BN_num_bytes(number.get()), '\0');
    if (BN_bn2bin(number.get(), reinterpret_cast<unsigned char *>(
                                    encoded.data())) != encoded.size())
      return QString{};
    return QString::fromLatin1(Crypto::base64Url(encoded));
  };
  result.jwk = {{"kty", "RSA"},
                {"kid", kid},
                {"alg", "RS256"},
                {"use", "sig"},
                {"n", component(OSSL_PKEY_PARAM_RSA_N)},
                {"e", component(OSSL_PKEY_PARAM_RSA_E)},
                {"issuer", keyIssuer}};
  return result;
}

QByteArray signRaw(const QByteArray &h, const QByteArray &p,
                   const QByteArray &pem) {
  const auto input = Crypto::base64Url(h) + '.' + Crypto::base64Url(p);
  try {
    std::error_code error;
    const auto signature = jwt::algorithm::rs256("", pem.toStdString())
                               .sign(input.toStdString(), error);
    return error ? QByteArray{}
                 : input + '.' +
                       Crypto::base64Url(QByteArray::fromStdString(signature));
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

class MicrosoftCryptoTest final : public QObject {
  Q_OBJECT
private slots:
  void initTestCase();
  void organizationAndConsumer();
  void claimPolicy_data();
  void claimPolicy();
  void headerPolicy_data();
  void headerPolicy();
  void tenantKeyScope();
  void keyPolicy_data();
  void keyPolicy();
  void keyRolloverAndSignature();
  void refreshAndReconnectBinding();
  void strictInput();
  void sharedRandomAndPkce();

private:
  FixtureKey first_;
  FixtureKey second_;
  FixtureKey weak_;
  QByteArray keys_;
};

void MicrosoftCryptoTest::initTestCase() {
  first_ = generateKey(QStringLiteral("key-one"));
  second_ = generateKey(QStringLiteral("key-two"));
  weak_ = generateKey(QStringLiteral("weak"), 1024);
  QVERIFY(!first_.pem.isEmpty());
  QVERIFY(!second_.pem.isEmpty());
  QVERIFY(!weak_.pem.isEmpty());
  keys_ = jwks({first_.jwk, second_.jwk});
}

void MicrosoftCryptoTest::organizationAndConsumer() {
  for (const auto &tenant : {organization, consumer}) {
    Identity identity;
    QString error;
    const auto token = sign(header(), payload(tenant), first_.pem);
    QVERIFY(!token.isEmpty());
    QVERIFY(verifyIdToken(token, keys_, initialContext(), &identity, &error));
    QVERIFY(error.isEmpty());
    QCOMPARE(identity.issuer, issuer(tenant));
    QCOMPARE(identity.tenantId, tenant);
    QCOMPARE(identity.subject, QStringLiteral("subject-one"));
    QCOMPARE(identity.email, QStringLiteral("sample@example.test"));
    QCOMPARE(identity.displayName, QStringLiteral("Sample Person"));
    QVERIFY(!identity.emailVerified);
    QCOMPARE(identity.issuedAtSecs, now - 10);
    QCOMPARE(identity.expiresAtSecs, now + 3600);
    auto p = payload(tenant);
    p.remove("name");
    p.remove("email");
    p["preferred_username"] = "mutable-label";
    p["email_verified"] = true;
    p["idp"] = "https://untrusted.invalid";
    p["iat"] = now + 60;
    p["nbf"] = now;
    p["azp"] = clientId;
    auto h = header();
    h.remove("typ");
    QVERIFY(verifyIdToken(sign(h, p, first_.pem), keys_, initialContext(),
                          &identity));
    QVERIFY(identity.email.isEmpty());
    QVERIFY(identity.displayName.isEmpty());
    QVERIFY(!identity.emailVerified);
    p["name"] = QString::fromUtf8("\xf0\x9f\x8c\xbb Sample");
    p["email"] = "";
    QVERIFY(verifyIdToken(sign(h, p, first_.pem), keys_, initialContext(),
                          &identity));
    QCOMPARE(identity.displayName, p.value("name").toString());
    p["name"] = QString(256, u'n');
    p["email"] = QString(256, u'e');
    QVERIFY(verifyIdToken(sign(h, p, first_.pem), keys_, initialContext(),
                          &identity));
  }
}

void MicrosoftCryptoTest::claimPolicy_data() {
  QTest::addColumn<QJsonObject>("claims");
  const auto change = [&](const char *row, const char *name,
                          const QJsonValue &value) {
    auto p = payload();
    p[QLatin1String(name)] = value;
    QTest::newRow(row) << p;
  };
  for (const auto *name :
       {"iss", "tid", "ver", "sub", "aud", "iat", "nbf", "exp", "nonce"}) {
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
  change("issuer-common", "iss",
         "https://login.microsoftonline.com/common/v2.0");
  change("issuer-untrusted-host", "iss",
         "https://login.microsoftonline.com.evil.invalid/"
         "11111111-2222-3333-4444-555555555555/v2.0");
  change("issuer-slash", "iss", issuer(organization) + '/');
  change("issuer-query", "iss", issuer(organization) + "?tenant=other");
  change("issuer-wrong-tenant", "iss", issuer(consumer));
  change("tenant-name", "tid", "common");
  change("tenant-uppercase", "tid", consumer.toUpper());
  change("tenant-null-uuid", "tid", "00000000-0000-0000-0000-000000000000");
  change("version-old", "ver", "1.0");
  change("version-number", "ver", 2.0);
  change("subject-empty", "sub", "");
  change("subject-number", "sub", 123);
  change("subject-long", "sub", QString(256, u's'));
  change("subject-control", "sub", "subject\n");
  change("subject-unicode", "sub", QString::fromUtf8("\xc3\xa9"));
  change("audience-other", "aud", organization);
  change("audience-array", "aud", QJsonArray{clientId});
  change("audience-extra", "aud", QJsonArray{clientId, organization});
  change("azp-other", "azp", organization);
  change("azp-number", "azp", 123);
  change("nonce-other", "nonce", "other");
  change("nonce-number", "nonce", 123);
  change("issued-string", "iat", "1990");
  change("issued-future", "iat", now + 61);
  change("issued-fraction", "iat", 1990.5);
  change("issued-negative", "iat", -1);
  change("expired-equality", "exp", now);
  change("expired-past", "exp", now - 1);
  change("expiry-string", "exp", "5600");
  change("expiry-fraction", "exp", 5600.5);
  change("expiry-inexact-range", "exp", 9007199254740992.0);
  change("not-before-future", "nbf", now + 1);
  change("not-before-string", "nbf", "1990");
  change("not-before-negative", "nbf", -1);
  change("name-number", "name", 123);
  change("name-control", "name", "Sample\nPerson");
  change("name-bidi", "name", QStringLiteral("Sample\u202ePerson"));
  change("name-line-separator", "name", QStringLiteral("Sample\u2028Person"));
  change("name-long", "name", QString(257, u'n'));
  change("email-object", "email", QJsonObject{});
  change("email-long", "email", QString(257, u'e'));
  change("email-control", "email", "sample\n@example.test");
  auto p = payload();
  p["iat"] = now + 30;
  p["exp"] = now + 20;
  QTest::newRow("expiry-before-issued") << p;
  p = payload("00000000-0000-0000-0000-000000000000");
  QTest::newRow("nil-tenant-and-issuer") << p;
  p = payload(consumer.toUpper());
  QTest::newRow("uppercase-tenant-and-issuer") << p;
}

void MicrosoftCryptoTest::claimPolicy() {
  QFETCH(QJsonObject, claims);
  Identity identity;
  identity.subject = QStringLiteral("stale");
  QString error;
  QVERIFY(!verifyIdToken(sign(header(), claims, first_.pem), keys_,
                         initialContext(), &identity, &error));
  QCOMPARE(error, QStringLiteral("invalid-token"));
  QVERIFY(identity.subject.isEmpty());
}

void MicrosoftCryptoTest::headerPolicy_data() {
  QTest::addColumn<QJsonObject>("headers");
  const auto change = [&](const char *row, const char *name,
                          const QJsonValue &value) {
    auto h = header();
    h[QLatin1String(name)] = value;
    QTest::newRow(row) << h;
  };
  change("unsigned", "alg", "none");
  change("hmac", "alg", "HS256");
  change("rsa512", "alg", "RS512");
  change("no-algorithm", "alg", QJsonValue::Null);
  change("empty-key", "kid", "");
  change("numeric-key", "kid", 12);
  change("long-key", "kid", QString(257, u'k'));
  change("critical", "crit", QJsonArray{"unknown"});
  change("empty-critical", "crit", QJsonArray{});
  change("unencoded", "b64", false);
  change("other-type", "typ", "dpop+jwt");
  change("numeric-type", "typ", 1);
  change("key-url", "jku", "https://evil.invalid");
  change("inline-key", "jwk", QJsonObject{});
  change("certificate-url", "x5u", "https://evil.invalid");
  change("certificate", "x5c", QJsonArray{});
}

void MicrosoftCryptoTest::headerPolicy() {
  QFETCH(QJsonObject, headers);
  Identity identity;
  QString error;
  QVERIFY(!verifyIdToken(sign(headers, payload(), first_.pem), keys_,
                         initialContext(), &identity, &error));
  QCOMPARE(error, QStringLiteral("invalid-token"));
}

void MicrosoftCryptoTest::tenantKeyScope() {
  Identity identity;
  QString error;
  auto scoped = first_.jwk;
  scoped["issuer"] = issuer(consumer);
  QVERIFY(verifyIdToken(sign(header(), payload(consumer), first_.pem),
                        jwks({scoped}), initialContext(), &identity));
  QVERIFY(!verifyIdToken(sign(header(), payload(), first_.pem), jwks({scoped}),
                         initialContext(), &identity, &error));
  QCOMPARE(error, QStringLiteral("invalid-keys"));
  scoped["issuer"] = issuer(organization);
  QVERIFY(verifyIdToken(sign(header(), payload(), first_.pem), jwks({scoped}),
                        initialContext(), &identity));
  QVERIFY(!verifyIdToken(sign(header(), payload(consumer), first_.pem),
                         jwks({scoped}), initialContext(), &identity));
  // The same subject string in two signed tenants is still two identities.
  Identity org;
  Identity personal;
  QVERIFY(verifyIdToken(sign(header(), payload(), first_.pem), keys_,
                        initialContext(), &org));
  QVERIFY(verifyIdToken(sign(header(), payload(consumer), first_.pem), keys_,
                        initialContext(), &personal));
  QCOMPARE(org.subject, personal.subject);
  QVERIFY(org.issuer != personal.issuer);
}

void MicrosoftCryptoTest::keyPolicy_data() {
  QTest::addColumn<QByteArray>("keySet");
  const auto change = [&](const char *row, const char *name,
                          const QJsonValue &value) {
    auto key = first_.jwk;
    key[QLatin1String(name)] = value;
    QTest::newRow(row) << jwks({key});
  };
  QTest::newRow("invalid-json") << QByteArray("broken");
  QTest::newRow("empty") << jwks({});
  QTest::newRow("non-array") << json({{"keys", QJsonObject{}}});
  QTest::newRow("oversize") << QByteArray(256 * 1024 + 1, ' ');
  QTest::newRow("duplicate-kid") << jwks({first_.jwk, first_.jwk});
  QTest::newRow("non-object") << jwks({first_.jwk, "other"});
  QJsonArray tooMany;
  for (int index = 0; index < 33; ++index) {
    auto key = first_.jwk;
    key["kid"] = QString::number(index);
    tooMany.append(key);
  }
  QTest::newRow("too-many") << jwks(tooMany);
  auto duplicate = json(first_.jwk);
  duplicate.chop(1);
  duplicate += ",\"kid\":\"key-one\"}";
  QTest::newRow("duplicate-json")
      << QByteArray("{\"keys\":[") + duplicate + "]}";
  change("issuer-absent", "issuer", QJsonValue::Undefined);
  change("issuer-null", "issuer", QJsonValue::Null);
  change("issuer-foreign", "issuer", "https://evil.invalid/{tenantid}/v2.0");
  change("issuer-partial-template", "issuer",
         "https://login.microsoftonline.com/{tenantid}.evil/v2.0");
  change("issuer-generic-common", "issuer",
         "https://login.microsoftonline.com/common/v2.0");
  change("issuer-other-tenant", "issuer", issuer(consumer));
  change("issuer-template-extra-slash", "issuer", keyIssuer + '/');
  change("key-type", "kty", "EC");
  change("key-algorithm", "alg", "HS256");
  change("key-use", "use", "enc");
  change("key-operations", "key_ops", QJsonArray{"sign"});
  change("key-private", "d", "AQAB");
  change("modulus-missing", "n", QJsonValue::Null);
  change("modulus-invalid", "n", "***");
  change("modulus-padding", "n", first_.jwk.value("n").toString() + '=');
  change("modulus-weak", "n", weak_.jwk.value("n"));
  change("modulus-large", "n",
         QString::fromLatin1(Crypto::base64Url(QByteArray(1025, char(0xff)))));
  change("exponent-small", "e", "Aw");
  change("exponent-even", "e", "AQAC");
  change("exponent-leading-zero", "e", "AAEAAQ");
}

void MicrosoftCryptoTest::keyPolicy() {
  QFETCH(QByteArray, keySet);
  Identity identity;
  QString error;
  QVERIFY(!verifyIdToken(sign(header(), payload(), first_.pem), keySet,
                         initialContext(), &identity, &error));
  QCOMPARE(error, QStringLiteral("invalid-keys"));
}

void MicrosoftCryptoTest::keyRolloverAndSignature() {
  Identity identity;
  QString error;
  const auto token = sign(header("key-two"), payload(), second_.pem);
  QVERIFY(!verifyIdToken(token, jwks({first_.jwk}), initialContext(), &identity,
                         &error));
  QCOMPARE(error, QStringLiteral("unknown-key"));
  QVERIFY(verifyIdToken(token, keys_, initialContext(), &identity, &error));
  QVERIFY(error.isEmpty());
  auto swapped = first_.jwk;
  swapped["kid"] = "key-two";
  QVERIFY(!verifyIdToken(token, jwks({swapped}), initialContext(), &identity,
                         &error));
  QCOMPARE(error, QStringLiteral("invalid-token"));
  auto tampered = token;
  const auto offset = tampered.lastIndexOf('.') + 1;
  tampered[offset] = tampered[offset] == 'A' ? 'B' : 'A';
  QVERIFY(!verifyIdToken(tampered, keys_, initialContext(), &identity));
  auto alteredClaims = payload();
  alteredClaims["sub"] = "other-subject";
  tampered = Crypto::base64Url(json(header("key-two"))) + '.' +
             Crypto::base64Url(json(alteredClaims)) +
             token.sliced(token.lastIndexOf('.'));
  QVERIFY(!verifyIdToken(tampered, keys_, initialContext(), &identity));
  auto minimalKey = second_.jwk;
  minimalKey.remove("alg");
  minimalKey.remove("use");
  minimalKey["key_ops"] = QJsonArray{"verify"};
  minimalKey["x5c"] = QJsonArray{"ignored-certificate-not-used-for-trust"};
  QVERIFY(
      verifyIdToken(token, jwks({minimalKey}), initialContext(), &identity));
}

void MicrosoftCryptoTest::refreshAndReconnectBinding() {
  Identity identity;
  auto context = initialContext();
  context.refresh = true;
  context.expectedSubject = QStringLiteral("subject-one");
  context.expectedIssuer = issuer(organization);
  auto p = payload();
  p.remove("nonce");
  QVERIFY(
      verifyIdToken(sign(header(), p, first_.pem), keys_, context, &identity));
  p["nonce"] = "initial-nonce";
  QVERIFY(
      verifyIdToken(sign(header(), p, first_.pem), keys_, context, &identity));
  p["nonce"] = "other";
  QVERIFY(
      !verifyIdToken(sign(header(), p, first_.pem), keys_, context, &identity));
  p.remove("nonce");
  p["sub"] = "other";
  QVERIFY(
      !verifyIdToken(sign(header(), p, first_.pem), keys_, context, &identity));
  p = payload(consumer);
  p.remove("nonce");
  QVERIFY(
      !verifyIdToken(sign(header(), p, first_.pem), keys_, context, &identity));
  p = payload();
  p["aud"] = organization;
  QVERIFY(
      !verifyIdToken(sign(header(), p, first_.pem), keys_, context, &identity));
  p = payload();
  context.expectedSubject.clear();
  QVERIFY(
      !verifyIdToken(sign(header(), p, first_.pem), keys_, context, &identity));
  context.expectedSubject = QStringLiteral("subject-one");
  context.expectedIssuer.clear();
  QVERIFY(
      !verifyIdToken(sign(header(), p, first_.pem), keys_, context, &identity));
  context = initialContext();
  context.expectedIssuer = issuer(consumer);
  context.expectedSubject = QStringLiteral("subject-one");
  QVERIFY(
      !verifyIdToken(sign(header(), p, first_.pem), keys_, context, &identity));
  context.expectedIssuer = issuer(organization);
  QVERIFY(
      verifyIdToken(sign(header(), p, first_.pem), keys_, context, &identity));
}

void MicrosoftCryptoTest::strictInput() {
  Identity identity;
  const auto token = sign(header(), payload(), first_.pem);
  const QList<QByteArray> invalid{
      {},
      "!!.!!.!!",
      token + ".extra",
      token + '=',
      QByteArray(32769, 'x'),
      signRaw("[]", json(payload()), first_.pem),
      signRaw(json(header()), "[]", first_.pem),
      signRaw(json(header()), json(payload()) + " trailing", first_.pem),
      signRaw("{\"alg\":\"RS256\",\"alg\":\"RS256\",\"kid\":\"key-one\"}",
              json(payload()), first_.pem)};
  for (const auto &value : invalid)
    QVERIFY(!verifyIdToken(value, keys_, initialContext(), &identity));
  auto raw = json(payload());
  raw.chop(1);
  raw += ",\"tid\":\"11111111-2222-3333-4444-555555555555\"}";
  QVERIFY(!verifyIdToken(signRaw(json(header()), raw, first_.pem), keys_,
                         initialContext(), &identity));
  for (const auto &invalidName : {QByteArray("\\ud800"), QByteArray("\\udc00"),
                                  QByteArray("\xed\xa0\x80")}) {
    raw = json(payload());
    raw.replace("Sample Person", invalidName);
    QVERIFY(!verifyIdToken(signRaw(json(header()), raw, first_.pem), keys_,
                           initialContext(), &identity));
  }
  auto context = initialContext();
  context.nonce.clear();
  QVERIFY(!verifyIdToken(token, keys_, context, &identity));
  context = initialContext();
  context.clientId = "not-a-client-guid";
  QVERIFY(!verifyIdToken(token, keys_, context, &identity));
  context = initialContext();
  context.nowSecs = -1;
  QVERIFY(!verifyIdToken(token, keys_, context, &identity));
  context.nowSecs = Crypto::maximumExactInteger;
  QVERIFY(!verifyIdToken(token, keys_, context, &identity));
  QVERIFY(!verifyIdToken(token, keys_, initialContext(), nullptr));
}

void MicrosoftCryptoTest::sharedRandomAndPkce() {
  QCOMPARE(Crypto::pkceChallenge("dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjXk"),
           QByteArray("E9Melhoa2OwvFrEMTJguCHaoeK1t8URWbuGJSstw-cM"));
  QSet<QByteArray> unique;
  for (int index = 0; index < 128; ++index) {
    const auto random = Crypto::randomUrlToken();
    QCOMPARE(random.size(), 43);
    QVERIFY(!unique.contains(random));
    unique.insert(random);
    QCOMPARE(Crypto::pkceChallenge(random).size(), 43);
  }
  QVERIFY(Crypto::randomUrlToken(31).isEmpty());
  QVERIFY(Crypto::randomUrlToken(97).isEmpty());
  QCOMPARE(Crypto::randomUrlToken(96).size(), 128);
  QVERIFY(Crypto::pkceChallenge(QByteArray(42, 'x')).isEmpty());
  QVERIFY(Crypto::pkceChallenge(QByteArray(129, 'x')).isEmpty());
  QVERIFY(Crypto::pkceChallenge(QByteArray(43, '+')).isEmpty());
}

QTEST_GUILESS_MAIN(MicrosoftCryptoTest)
#include "microsoft_crypto_test.moc"
