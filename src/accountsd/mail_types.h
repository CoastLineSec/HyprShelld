#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QString>

#include <optional>

namespace HyprShelld::Accounts {

enum class MailProtocol { Imap, Smtp };
enum class MailTransportSecurity { ImplicitTls, StartTlsRequired };

// A non-secret, canonical connection description. Credentials remain in the
// vault and are supplied to MailProbe only for the duration of one check.
struct MailConnection final {
    MailProtocol protocol = MailProtocol::Imap;
    MailTransportSecurity security = MailTransportSecurity::ImplicitTls;
    QString host;
    quint16 port = 0;
    QString loginName;
    // Ordinary mail leaves both fields at their defaults and uses normal
    // system trust. The explicit exception is a pinned, self-signed local
    // companion certificate on numeric IPv4 loopback.
    QByteArray certificateSha256;
    bool allowPinnedSelfSignedLoopback = false;
    bool operator==(const MailConnection &) const = default;
};

enum class MailProbeStatus {
    Ready,
    Invalid,
    DependencyUnavailable,
    Offline,
    TlsFailed,
    CertificateChanged,
    StartTlsUnavailable,
    AuthenticationRejected,
    AuthenticationUnavailable,
    ProtocolError,
    TimedOut,
    Cancelled,
};

struct MailProbeResult final {
    MailProbeStatus status = MailProbeStatus::ProtocolError;
    // Closed values emitted by the probe: PLAIN, LOGIN, or PASSWORD.
    QString authenticationMechanism;
    QDateTime checkedUtc;

    [[nodiscard]] bool ready() const { return status == MailProbeStatus::Ready; }
    bool operator==(const MailProbeResult &) const = default;
};

struct MailEndpointPreset final {
    MailProtocol protocol = MailProtocol::Imap;
    MailTransportSecurity security = MailTransportSecurity::ImplicitTls;
    QString host;
    quint16 port = 0;
    bool operator==(const MailEndpointPreset &) const = default;
};

struct MailProviderPreset final {
    QString id;
    MailEndpointPreset incoming;
    MailEndpointPreset outgoing;
    bool operator==(const MailProviderPreset &) const = default;
};

// DNS names are returned as lowercase ASCII IDNA; IP literals are returned in
// their canonical form. Empty means the input is unsafe or invalid.
[[nodiscard]] QString canonicalMailHost(const QString &host);
[[nodiscard]] bool validMailConnection(const MailConnection &connection);

// Stable credential/grant authority. The login identity is intentionally not
// part of it: imaps://host:port, imap+starttls://host:port,
// smtps://host:port, or smtp+starttls://host:port.
[[nodiscard]] QString canonicalMailAuthority(const MailConnection &connection);

// Only providers with fixed public mail endpoints have presets. Nextcloud,
// Synology and custom servers require explicit endpoints and return nullopt.
[[nodiscard]] std::optional<MailProviderPreset>
mailProviderPreset(const QString &providerId);

[[nodiscard]] QString mailProbeStatusCode(MailProbeStatus status);

} // namespace HyprShelld::Accounts
