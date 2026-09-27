#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QString>

namespace HyprShelld::OAuthCrypto {

inline constexpr qint64 maximumExactInteger = 9007199254740991;

struct Rs256Token final {
  QJsonObject payload;
  QString keyId;
  QByteArray signingInput;
  QByteArray signature;
};

[[nodiscard]] QByteArray base64Url(const QByteArray &bytes);
[[nodiscard]] QByteArray decodeBase64Url(const QByteArray &text);
[[nodiscard]] bool asciiText(const QString &value, qsizetype maximum);
[[nodiscard]] bool displayText(const QJsonValue &value, qsizetype maximum);
[[nodiscard]] bool numericDate(const QJsonValue &value, qint64 *result);

// Parsing is not authentication. The caller must validate its provider's
// claims and key scope, then verify the signature before publishing identity.
[[nodiscard]] bool parseRs256Token(const QByteArray &encoded,
                                   Rs256Token *token);
[[nodiscard]] bool selectSigningKey(const QByteArray &trustedJwks,
                                    const QString &keyId, QJsonObject *key,
                                    QString *error = nullptr);
[[nodiscard]] bool verifyRs256Signature(const Rs256Token &token,
                                        const QJsonObject &key,
                                        QString *error = nullptr);
[[nodiscard]] QByteArray randomUrlToken(int randomBytes = 32);
[[nodiscard]] QByteArray pkceChallenge(const QByteArray &verifier);

} // namespace HyprShelld::OAuthCrypto
