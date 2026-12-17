#pragma once

#include <QByteArray>
#include <QCborMap>
#include <QCborParserError>
#include <QCborValue>
#include <QHostAddress>
#include <QSet>
#include <QString>
#include <QUrl>
#include <QtEndian>

#include <limits>

namespace HyprShelld::EmailCredentialLease {

// Private AF_UNIX protocol shared only by accountsd and emaild. It is not a
// public API and deliberately carries no refresh credential. Every connection
// is one challenge and at most one request.
inline constexpr qint64 protocolVersion = 2;
inline constexpr qsizetype challengeSize = 32;
inline constexpr qsizetype invocationIdSize = 16;
inline constexpr qsizetype maximumSecretBytes = 32 * 1024;
inline constexpr quint32 maximumFrameBytes = 48 * 1024;
inline constexpr auto defaultSocketName = "accountsd-email-credential-v2.sock";

struct Request {
    QString requestId;
    QString profileId;
    QString role;
    QString bindingReceipt;
    quint64 bindingGeneration = 0;
    QByteArray challenge;
    QByteArray serviceInvocationId;
};

struct EndpointDescriptor {
    QString protocol;
    QString host;
    quint16 port = 0;
    QString transportSecurity;
    QByteArray certificateSha256;
    bool operator==(const EndpointDescriptor &) const = default;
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
    EndpointDescriptor endpoint;
    qint64 expiresAtUnixMs = 0;
    QByteArray secret;
};

struct Denied {
    QString requestId;
    QString errorCode;
};

enum class FrameState { NeedMore, Ready, Invalid };

inline void clearGranted(Granted &granted)
{
    granted.secret.detach();
    granted.secret.fill('\0');
    granted.endpoint.certificateSha256.detach();
    granted.endpoint.certificateSha256.fill('\0');
    granted = {};
}

inline bool validRole(const QString &role)
{
    return role == QStringLiteral("incoming")
        || role == QStringLiteral("outgoing")
        || role == QStringLiteral("api");
}

inline QString canonicalEndpointHost(const QString &host)
{
    auto candidate = host.trimmed();
    if (candidate.isEmpty() || candidate.size() > 253 || candidate != host
        || candidate.contains(QLatin1Char('/')) || candidate.contains(QLatin1Char('\\'))
        || candidate.contains(QLatin1Char('@')) || candidate.contains(QLatin1Char('['))
        || candidate.contains(QLatin1Char(']')))
        return {};

    QHostAddress address;
    if (address.setAddress(candidate)) {
        if (!address.scopeId().isEmpty())
            return {};
        return address.toString().toLower();
    }

    if (candidate.endsWith(QLatin1Char('.')))
        candidate.chop(1);
    const QByteArray ace = QUrl::toAce(candidate);
    if (ace.isEmpty() || ace.size() > 253)
        return {};
    const auto ascii = QString::fromLatin1(ace).toLower();
    const auto labels = ascii.split(QLatin1Char('.'), Qt::KeepEmptyParts);
    if (labels.isEmpty())
        return {};
    for (const auto &label : labels) {
        if (label.isEmpty() || label.size() > 63 || label.startsWith(QLatin1Char('-'))
            || label.endsWith(QLatin1Char('-')))
            return {};
        for (const auto character : label) {
            if (!character.isLetterOrNumber() && character != QLatin1Char('-'))
                return {};
        }
    }
    return ascii;
}

// Only the adapter name crosses the provider implementation boundary. An
// endpoint learned from a response or configured by an account cannot
// redirect an API lease to another origin.
inline EndpointDescriptor mailApiEndpoint(const QString &adapter)
{
    QString host;
    if (adapter == QStringLiteral("gmail-api"))
        host = QStringLiteral("gmail.googleapis.com");
    else if (adapter == QStringLiteral("microsoft-graph-mail"))
        host = QStringLiteral("graph.microsoft.com");
    else if (adapter == QStringLiteral("fastmail-jmap-mail"))
        host = QStringLiteral("api.fastmail.com");
    else
        return {};
    return {adapter, host, 443, QStringLiteral("tls"), {}};
}

inline constexpr qint64 maximumApiLifetimeMs = 5 * 60 * 1000;

inline bool validApiAccessToken(const QByteArray &value)
{
    if (value.isEmpty() || value.size() > 16384)
        return false;
    for (const auto c : value)
        if (c < '!' || c > '~')
            return false;
    return true;
}

inline bool validEndpointDescriptor(const EndpointDescriptor &endpoint,
                                    const QString &role)
{
    if (role == QStringLiteral("api"))
        return !endpoint.protocol.isEmpty() && endpoint == mailApiEndpoint(endpoint.protocol);
    if ((role == QStringLiteral("incoming")
         && endpoint.protocol != QStringLiteral("imap"))
        || (role == QStringLiteral("outgoing")
            && endpoint.protocol != QStringLiteral("smtp"))
        || (role != QStringLiteral("incoming") && role != QStringLiteral("outgoing"))
        || (endpoint.transportSecurity != QStringLiteral("tls")
            && endpoint.transportSecurity != QStringLiteral("starttls"))
        || endpoint.port == 0 || canonicalEndpointHost(endpoint.host) != endpoint.host)
        return false;

    return endpoint.certificateSha256.isEmpty()
        || (endpoint.host == QStringLiteral("127.0.0.1")
            && endpoint.certificateSha256.size() == 32);
}

inline QString canonicalEndpointAuthority(const EndpointDescriptor &endpoint,
                                          const QString &role)
{
    if (!validEndpointDescriptor(endpoint, role))
        return {};
    if (role == QStringLiteral("api"))
        return QStringLiteral("https://") + endpoint.host;
    QString scheme;
    if (endpoint.protocol == QStringLiteral("imap")) {
        scheme = endpoint.transportSecurity == QStringLiteral("tls")
            ? QStringLiteral("imaps") : QStringLiteral("imap+starttls");
    } else {
        scheme = endpoint.transportSecurity == QStringLiteral("tls")
            ? QStringLiteral("smtps") : QStringLiteral("smtp+starttls");
    }
    QUrl authority;
    authority.setScheme(scheme);
    authority.setHost(endpoint.host);
    authority.setPort(endpoint.port);
    return authority.toString(QUrl::FullyEncoded | QUrl::RemovePath
                              | QUrl::RemoveQuery | QUrl::RemoveFragment);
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
    if (granted.role == QStringLiteral("api")
        && (!validApiAccessToken(granted.secret) || granted.loginName.isEmpty()))
        return {};
    if (!validRole(granted.role) || granted.bindingGeneration == 0
        || granted.bindingGeneration > static_cast<quint64>(std::numeric_limits<qint64>::max())
        || !validEndpointDescriptor(granted.endpoint, granted.role)
        || canonicalEndpointAuthority(granted.endpoint, granted.role) != granted.audience
        || granted.expiresAtUnixMs <= 0 || granted.secret.isEmpty()
        || granted.secret.size() > maximumSecretBytes)
        return {};
    const QCborMap endpoint{
        {QStringLiteral("protocol"), granted.endpoint.protocol},
        {QStringLiteral("host"), granted.endpoint.host},
        {QStringLiteral("port"), static_cast<qint64>(granted.endpoint.port)},
        {QStringLiteral("transportSecurity"), granted.endpoint.transportSecurity},
        {QStringLiteral("certificateSha256"), granted.endpoint.certificateSha256},
    };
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
        {QStringLiteral("endpoint"), endpoint},
        {QStringLiteral("expiresAtUnixMs"), granted.expiresAtUnixMs},
        {QStringLiteral("secret"), granted.secret},
    }).toCbor();
}

inline bool decodeGranted(const QByteArray &payload, Granted &granted)
{
    clearGranted(granted);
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
                         QStringLiteral("endpoint"), QStringLiteral("expiresAtUnixMs"),
                         QStringLiteral("secret")})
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
        || !map.value(QStringLiteral("endpoint")).isMap()
        || !map.value(QStringLiteral("expiresAtUnixMs")).isInteger()
        || !map.value(QStringLiteral("secret")).isByteArray())
        return false;
    const auto endpoint = map.value(QStringLiteral("endpoint")).toMap();
    if (!exactKeys(endpoint, {QStringLiteral("protocol"), QStringLiteral("host"),
                              QStringLiteral("port"), QStringLiteral("transportSecurity"),
                              QStringLiteral("certificateSha256")})
        || !endpoint.value(QStringLiteral("protocol")).isString()
        || !endpoint.value(QStringLiteral("host")).isString()
        || !endpoint.value(QStringLiteral("port")).isInteger()
        || !endpoint.value(QStringLiteral("transportSecurity")).isString()
        || !endpoint.value(QStringLiteral("certificateSha256")).isByteArray())
        return false;
    const auto generation = map.value(QStringLiteral("bindingGeneration")).toInteger();
    const auto port = endpoint.value(QStringLiteral("port")).toInteger();
    if (generation <= 0 || port <= 0 || port > 65535)
        return false;
    granted = {
        map.value(QStringLiteral("requestId")).toString(),
        map.value(QStringLiteral("profileId")).toString(),
        map.value(QStringLiteral("role")).toString(),
        map.value(QStringLiteral("bindingReceipt")).toString(),
        generation > 0 ? static_cast<quint64>(generation) : 0,
        map.value(QStringLiteral("credentialGeneration")).toString(),
        map.value(QStringLiteral("audience")).toString(),
        map.value(QStringLiteral("loginName")).toString(),
        {endpoint.value(QStringLiteral("protocol")).toString(),
         endpoint.value(QStringLiteral("host")).toString(),
         static_cast<quint16>(port),
         endpoint.value(QStringLiteral("transportSecurity")).toString(),
         endpoint.value(QStringLiteral("certificateSha256")).toByteArray()},
        map.value(QStringLiteral("expiresAtUnixMs")).toInteger(),
        map.value(QStringLiteral("secret")).toByteArray(),
    };
    const bool valid = granted.bindingGeneration != 0 && validRole(granted.role)
        && (granted.role != QStringLiteral("api")
            || (validApiAccessToken(granted.secret) && !granted.loginName.isEmpty()))
        && validEndpointDescriptor(granted.endpoint, granted.role)
        && canonicalEndpointAuthority(granted.endpoint, granted.role) == granted.audience
        && granted.expiresAtUnixMs > 0 && !granted.secret.isEmpty()
        && granted.secret.size() <= maximumSecretBytes;
    if (!valid)
        clearGranted(granted);
    return valid;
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
