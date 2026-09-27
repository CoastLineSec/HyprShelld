#include "mail_types.h"

#include <QHostAddress>
#include <QUrl>

namespace HyprShelld::Accounts {
namespace {

bool safeText(const QString &text, qsizetype maximum)
{
    if (text.isEmpty() || text.size() > maximum || !text.isValidUtf16())
        return false;
    for (const auto character : text) {
        if (character.isNull() || character.category() == QChar::Other_Control
            || character.category() == QChar::Other_Format
            || character == QChar::LineSeparator || character == QChar::ParagraphSeparator)
            return false;
    }
    return true;
}

MailProviderPreset fixedPreset(const QString &id, const QString &imapHost,
                               const QString &smtpHost, quint16 smtpPort,
                               MailTransportSecurity smtpSecurity)
{
    return {id,
            {MailProtocol::Imap, MailTransportSecurity::ImplicitTls, imapHost, 993},
            {MailProtocol::Smtp, smtpSecurity, smtpHost, smtpPort}};
}

} // namespace

QString canonicalMailHost(const QString &host)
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

bool validMailConnection(const MailConnection &connection)
{
    const auto host = canonicalMailHost(connection.host);
    if (host.isEmpty() || host != connection.host || connection.port == 0
        || !safeText(connection.loginName, 1024))
        return false;

    const bool hasCertificatePin = !connection.certificateSha256.isEmpty();
    if (hasCertificatePin != connection.allowPinnedSelfSignedLoopback)
        return false;
    if (hasCertificatePin
        && (connection.host != QStringLiteral("127.0.0.1")
            || connection.certificateSha256.size() != 32))
        return false;

    switch (connection.protocol) {
    case MailProtocol::Imap:
    case MailProtocol::Smtp:
        break;
    default:
        return false;
    }
    switch (connection.security) {
    case MailTransportSecurity::ImplicitTls:
    case MailTransportSecurity::StartTlsRequired:
        return true;
    default:
        return false;
    }
}

QString canonicalMailAuthority(const MailConnection &connection)
{
    if (!validMailConnection(connection))
        return {};

    QString scheme;
    if (connection.protocol == MailProtocol::Imap) {
        scheme = connection.security == MailTransportSecurity::ImplicitTls
            ? QStringLiteral("imaps") : QStringLiteral("imap+starttls");
    } else {
        scheme = connection.security == MailTransportSecurity::ImplicitTls
            ? QStringLiteral("smtps") : QStringLiteral("smtp+starttls");
    }
    QUrl authority;
    authority.setScheme(scheme);
    authority.setHost(connection.host);
    authority.setPort(connection.port);
    return authority.toString(QUrl::FullyEncoded | QUrl::RemovePath
                              | QUrl::RemoveQuery | QUrl::RemoveFragment);
}

std::optional<MailProviderPreset> mailProviderPreset(const QString &providerId)
{
    const auto id = providerId.trimmed().toLower();
    if (id != providerId)
        return std::nullopt;
    if (id == QStringLiteral("icloud"))
        return fixedPreset(id, QStringLiteral("imap.mail.me.com"),
                           QStringLiteral("smtp.mail.me.com"), 587,
                           MailTransportSecurity::StartTlsRequired);
    if (id == QStringLiteral("yahoo"))
        return fixedPreset(id, QStringLiteral("imap.mail.yahoo.com"),
                           QStringLiteral("smtp.mail.yahoo.com"), 465,
                           MailTransportSecurity::ImplicitTls);
    if (id == QStringLiteral("fastmail"))
        return fixedPreset(id, QStringLiteral("imap.fastmail.com"),
                           QStringLiteral("smtp.fastmail.com"), 465,
                           MailTransportSecurity::ImplicitTls);
    if (id == QStringLiteral("mailbox") || id == QStringLiteral("mailbox.org"))
        return fixedPreset(QStringLiteral("mailbox.org"), QStringLiteral("imap.mailbox.org"),
                           QStringLiteral("smtp.mailbox.org"), 465,
                           MailTransportSecurity::ImplicitTls);
    return std::nullopt;
}

QString mailProbeStatusCode(MailProbeStatus status)
{
    switch (status) {
    case MailProbeStatus::Ready: return QStringLiteral("ready");
    case MailProbeStatus::Invalid: return QStringLiteral("invalid-request");
    case MailProbeStatus::DependencyUnavailable: return QStringLiteral("dependency-unavailable");
    case MailProbeStatus::Offline: return QStringLiteral("offline");
    case MailProbeStatus::TlsFailed: return QStringLiteral("tls-error");
    case MailProbeStatus::CertificateChanged: return QStringLiteral("certificate-changed");
    case MailProbeStatus::StartTlsUnavailable: return QStringLiteral("starttls-unavailable");
    case MailProbeStatus::AuthenticationRejected: return QStringLiteral("authentication-rejected");
    case MailProbeStatus::AuthenticationUnavailable: return QStringLiteral("authentication-method-unavailable");
    case MailProbeStatus::ProtocolError: return QStringLiteral("protocol-error");
    case MailProbeStatus::TimedOut: return QStringLiteral("timed-out");
    case MailProbeStatus::Cancelled: return QStringLiteral("cancelled");
    }
    return QStringLiteral("protocol-error");
}

} // namespace HyprShelld::Accounts
