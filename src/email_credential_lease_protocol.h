#pragma once

#include <QByteArray>
#include <QCborMap>
#include <QCborParserError>
#include <QCborValue>
#include <QSet>
#include <QString>
#include <QtEndian>

#include <limits>

namespace HyprShelld::EmailCredentialLease {

// Private AF_UNIX protocol shared only by accountsd and emaild. It is not a
// public API and deliberately carries no refresh credential. Every connection
// is one challenge and at most one request.
inline constexpr qint64 protocolVersion = 1;
inline constexpr qsizetype challengeSize = 32;
inline constexpr qsizetype invocationIdSize = 16;
inline constexpr qsizetype maximumSecretBytes = 32 * 1024;
inline constexpr quint32 maximumFrameBytes = 48 * 1024;
inline constexpr auto defaultSocketName = "accountsd-email-credential-v1.sock";

struct Request {
    QString requestId;
    QString profileId;
    QString role;
    QString bindingReceipt;
    quint64 bindingGeneration = 0;
    QByteArray challenge;
    QByteArray serviceInvocationId;
};

struct Granted {
    QString requestId;
    QString profileId;
    QString role;
    QString bindingReceipt;
    quint64 bindingGeneration = 0;
    QString credentialGeneration;
    QString audience;
    QString loginName;
    qint64 expiresAtUnixMs = 0;
    QByteArray secret;
};

struct Denied {
    QString requestId;
    QString errorCode;
};

enum class FrameState { NeedMore, Ready, Invalid };

inline bool validRole(const QString &role)
{
    return role == QStringLiteral("incoming")
        || role == QStringLiteral("outgoing")
        || role == QStringLiteral("api");
}

inline QByteArray framed(const QByteArray &payload)
{
    if (payload.isEmpty() || payload.size() > maximumFrameBytes)
        return {};
    QByteArray result(4, Qt::Uninitialized);
    qToBigEndian<quint32>(static_cast<quint32>(payload.size()), result.data());
    result.append(payload);
    return result;
}

inline FrameState takeFrame(QByteArray &buffer, QByteArray &payload)
{
    if (buffer.size() < 4)
        return FrameState::NeedMore;
    const auto length = qFromBigEndian<quint32>(buffer.constData());
    if (length == 0 || length > maximumFrameBytes)
        return FrameState::Invalid;
    if (buffer.size() < 4 + static_cast<qsizetype>(length))
        return FrameState::NeedMore;
    payload = buffer.mid(4, static_cast<qsizetype>(length));
    buffer.remove(0, 4 + static_cast<qsizetype>(length));
    return FrameState::Ready;
}

inline bool exactKeys(const QCborMap &map, const std::initializer_list<QString> keys)
{
    if (map.size() != static_cast<qsizetype>(keys.size()))
        return false;
    for (const auto &key : keys)
        if (!map.contains(key))
            return false;
    return true;
}

inline QByteArray encodeHello(const QByteArray &challenge)
{
    if (challenge.size() != challengeSize)
        return {};
    return QCborValue(QCborMap{{QStringLiteral("version"), protocolVersion},
                               {QStringLiteral("challenge"), challenge}}).toCbor();
}

inline bool decodeHello(const QByteArray &payload, QByteArray &challenge)
{
    QCborParserError parseError;
    const auto value = QCborValue::fromCbor(payload, &parseError);
    if (parseError.error != QCborError::NoError || !value.isMap())
        return false;
    const auto map = value.toMap();
    if (!exactKeys(map, {QStringLiteral("version"), QStringLiteral("challenge")})
        || !map.value(QStringLiteral("version")).isInteger()
        || map.value(QStringLiteral("version")).toInteger() != protocolVersion
        || !map.value(QStringLiteral("challenge")).isByteArray())
        return false;
    challenge = map.value(QStringLiteral("challenge")).toByteArray();
    return challenge.size() == challengeSize;
}

inline QByteArray encodeRequest(const Request &request)
{
    if (request.bindingGeneration == 0
        || request.bindingGeneration > static_cast<quint64>(std::numeric_limits<qint64>::max())
        || !validRole(request.role) || request.challenge.size() != challengeSize
        || request.serviceInvocationId.size() != invocationIdSize)
        return {};
    return QCborValue(QCborMap{
        {QStringLiteral("version"), protocolVersion},
        {QStringLiteral("requestId"), request.requestId},
        {QStringLiteral("profileId"), request.profileId},
        {QStringLiteral("role"), request.role},
        {QStringLiteral("bindingReceipt"), request.bindingReceipt},
        {QStringLiteral("bindingGeneration"), static_cast<qint64>(request.bindingGeneration)},
        {QStringLiteral("challenge"), request.challenge},
        {QStringLiteral("serviceInvocationId"), request.serviceInvocationId},
    }).toCbor();
}

inline bool decodeRequest(const QByteArray &payload, Request &request)
{
    QCborParserError parseError;
    const auto value = QCborValue::fromCbor(payload, &parseError);
    if (parseError.error != QCborError::NoError || !value.isMap())
        return false;
    const auto map = value.toMap();
    if (!exactKeys(map, {QStringLiteral("version"), QStringLiteral("requestId"),
                         QStringLiteral("profileId"), QStringLiteral("role"),
                         QStringLiteral("bindingReceipt"), QStringLiteral("bindingGeneration"),
                         QStringLiteral("challenge"), QStringLiteral("serviceInvocationId")})
        || !map.value(QStringLiteral("version")).isInteger()
        || map.value(QStringLiteral("version")).toInteger() != protocolVersion
        || !map.value(QStringLiteral("requestId")).isString()
        || !map.value(QStringLiteral("profileId")).isString()
        || !map.value(QStringLiteral("role")).isString()
        || !map.value(QStringLiteral("bindingReceipt")).isString()
        || !map.value(QStringLiteral("bindingGeneration")).isInteger()
        || !map.value(QStringLiteral("challenge")).isByteArray()
        || !map.value(QStringLiteral("serviceInvocationId")).isByteArray())
        return false;
    const auto generation = map.value(QStringLiteral("bindingGeneration")).toInteger();
    if (generation <= 0)
        return false;
    request = {
        map.value(QStringLiteral("requestId")).toString(),
        map.value(QStringLiteral("profileId")).toString(),
        map.value(QStringLiteral("role")).toString(),
        map.value(QStringLiteral("bindingReceipt")).toString(),
        static_cast<quint64>(generation),
        map.value(QStringLiteral("challenge")).toByteArray(),
        map.value(QStringLiteral("serviceInvocationId")).toByteArray(),
    };
    return validRole(request.role) && request.challenge.size() == challengeSize
        && request.serviceInvocationId.size() == invocationIdSize;
}

inline QByteArray encodeGranted(const Granted &granted)
{
    if (!validRole(granted.role) || granted.bindingGeneration == 0
        || granted.bindingGeneration > static_cast<quint64>(std::numeric_limits<qint64>::max())
        || granted.secret.isEmpty() || granted.secret.size() > maximumSecretBytes)
        return {};
    return QCborValue(QCborMap{
        {QStringLiteral("version"), protocolVersion},
        {QStringLiteral("state"), QStringLiteral("granted")},
        {QStringLiteral("requestId"), granted.requestId},
        {QStringLiteral("profileId"), granted.profileId},
        {QStringLiteral("role"), granted.role},
        {QStringLiteral("bindingReceipt"), granted.bindingReceipt},
        {QStringLiteral("bindingGeneration"), static_cast<qint64>(granted.bindingGeneration)},
        {QStringLiteral("credentialGeneration"), granted.credentialGeneration},
        {QStringLiteral("audience"), granted.audience},
        {QStringLiteral("loginName"), granted.loginName},
        {QStringLiteral("expiresAtUnixMs"), granted.expiresAtUnixMs},
        {QStringLiteral("secret"), granted.secret},
    }).toCbor();
}

inline bool decodeGranted(const QByteArray &payload, Granted &granted)
{
    QCborParserError parseError;
    const auto value = QCborValue::fromCbor(payload, &parseError);
    if (parseError.error != QCborError::NoError || !value.isMap())
        return false;
    const auto map = value.toMap();
    if (!exactKeys(map, {QStringLiteral("version"), QStringLiteral("state"),
                         QStringLiteral("requestId"), QStringLiteral("profileId"),
                         QStringLiteral("role"), QStringLiteral("bindingReceipt"),
                         QStringLiteral("bindingGeneration"), QStringLiteral("credentialGeneration"),
                         QStringLiteral("audience"), QStringLiteral("loginName"),
                         QStringLiteral("expiresAtUnixMs"), QStringLiteral("secret")})
        || !map.value(QStringLiteral("version")).isInteger()
        || map.value(QStringLiteral("version")).toInteger() != protocolVersion
        || !map.value(QStringLiteral("state")).isString()
        || map.value(QStringLiteral("state")).toString() != QStringLiteral("granted")
        || !map.value(QStringLiteral("requestId")).isString()
        || !map.value(QStringLiteral("profileId")).isString()
        || !map.value(QStringLiteral("role")).isString()
        || !map.value(QStringLiteral("bindingReceipt")).isString()
        || !map.value(QStringLiteral("bindingGeneration")).isInteger()
        || !map.value(QStringLiteral("credentialGeneration")).isString()
        || !map.value(QStringLiteral("audience")).isString()
        || !map.value(QStringLiteral("loginName")).isString()
        || !map.value(QStringLiteral("expiresAtUnixMs")).isInteger()
        || !map.value(QStringLiteral("secret")).isByteArray())
        return false;
    const auto generation = map.value(QStringLiteral("bindingGeneration")).toInteger();
    granted = {
        map.value(QStringLiteral("requestId")).toString(),
        map.value(QStringLiteral("profileId")).toString(),
        map.value(QStringLiteral("role")).toString(),
        map.value(QStringLiteral("bindingReceipt")).toString(),
        generation > 0 ? static_cast<quint64>(generation) : 0,
        map.value(QStringLiteral("credentialGeneration")).toString(),
        map.value(QStringLiteral("audience")).toString(),
        map.value(QStringLiteral("loginName")).toString(),
        map.value(QStringLiteral("expiresAtUnixMs")).toInteger(),
        map.value(QStringLiteral("secret")).toByteArray(),
    };
    return granted.bindingGeneration != 0 && validRole(granted.role)
        && !granted.secret.isEmpty() && granted.secret.size() <= maximumSecretBytes;
}

inline QByteArray encodeDenied(const Denied &denied)
{
    return QCborValue(QCborMap{{QStringLiteral("version"), protocolVersion},
                               {QStringLiteral("state"), QStringLiteral("denied")},
                               {QStringLiteral("requestId"), denied.requestId},
                               {QStringLiteral("errorCode"), denied.errorCode}}).toCbor();
}

inline bool decodeDenied(const QByteArray &payload, Denied &denied)
{
    QCborParserError parseError;
    const auto value = QCborValue::fromCbor(payload, &parseError);
    if (parseError.error != QCborError::NoError || !value.isMap())
        return false;
    const auto map = value.toMap();
    if (!exactKeys(map, {QStringLiteral("version"), QStringLiteral("state"),
                         QStringLiteral("requestId"), QStringLiteral("errorCode")})
        || !map.value(QStringLiteral("version")).isInteger()
        || map.value(QStringLiteral("version")).toInteger() != protocolVersion
        || !map.value(QStringLiteral("state")).isString()
        || map.value(QStringLiteral("state")).toString() != QStringLiteral("denied")
        || !map.value(QStringLiteral("requestId")).isString()
        || !map.value(QStringLiteral("errorCode")).isString())
        return false;
    denied = {map.value(QStringLiteral("requestId")).toString(),
              map.value(QStringLiteral("errorCode")).toString()};
    return !denied.errorCode.isEmpty() && denied.errorCode.size() <= 64;
}

} // namespace HyprShelld::EmailCredentialLease
