#pragma once

#include "email_credential_lease_protocol.h"

#include <QByteArray>
#include <QString>
#include <QtGlobal>

namespace HyprShelld::Emaild {

enum class ImapTransportSecurity {
  ImplicitTls,
  StartTlsRequired,
};

// A deliberately narrow, credential-free endpoint. The coordinator maps the
// authority-checked lease descriptor to this value and passes the
// leased secret separately for one blocking operation.
struct MailEndpoint final {
  QString protocol = QStringLiteral("imap");
  QString host;
  quint16 port = 0;
  ImapTransportSecurity security = ImapTransportSecurity::ImplicitTls;
  QString loginName;
  QByteArray certificateSha256;

  friend bool operator==(const MailEndpoint &, const MailEndpoint &) = default;
};

[[nodiscard]] inline bool validMailEndpointForRole(const MailEndpoint &endpoint,
                                                     const QString &role) {
  if ((endpoint.security != ImapTransportSecurity::ImplicitTls &&
       endpoint.security != ImapTransportSecurity::StartTlsRequired) ||
      endpoint.loginName.isEmpty() || endpoint.loginName.size() > 1024 ||
      endpoint.loginName != endpoint.loginName.trimmed() ||
      endpoint.loginName.contains(QChar::Null))
    return false;

  for (const auto character : endpoint.loginName) {
    if (character.isLowSurrogate() || character.isHighSurrogate() ||
        character.category() == QChar::Other_Control ||
        character.category() == QChar::Other_Format ||
        character.category() == QChar::Separator_Line ||
        character.category() == QChar::Separator_Paragraph)
      return false;
  }

  const EmailCredentialLease::EndpointDescriptor descriptor{
      endpoint.protocol,
      endpoint.host,
      endpoint.port,
      endpoint.security == ImapTransportSecurity::ImplicitTls
          ? QStringLiteral("tls")
          : QStringLiteral("starttls"),
      endpoint.certificateSha256,
  };
  return EmailCredentialLease::validEndpointDescriptor(descriptor, role);
}

[[nodiscard]] inline bool validMailEndpoint(const MailEndpoint &endpoint) {
  return validMailEndpointForRole(endpoint, QStringLiteral("incoming"));
}

[[nodiscard]] inline bool validSmtpEndpoint(const MailEndpoint &endpoint) {
  return validMailEndpointForRole(endpoint, QStringLiteral("outgoing"));
}

} // namespace HyprShelld::Emaild
