#pragma once

#include "mail_endpoint.h"
#include "outbound_message.h"

#include <functional>

typedef struct _GCancellable GCancellable;

namespace HyprShelld::Emaild {

// Each call opens one connection on the mail worker. Authentication and
// submission never reuse a previous lease or a previous TLS session.
class SmtpAdapter final {
public:
  [[nodiscard]] static bool verify(const MailEndpoint &endpoint,
                                   const QByteArray &secret, GCancellable *cancel);

  struct Timeouts {
    int inactivityMs = 20000;
    int acceptanceMs = 120000;
    int uploadInactivityMs = 45000;
  };

  [[nodiscard]] static SubmissionOutcome submitWithTimeouts(
      const MailEndpoint &endpoint, const QByteArray &secret,
      const OutboundMessage &message, const std::function<bool()> &checkpoint,
      GCancellable *cancel, Timeouts timeouts);

  [[nodiscard]] static SubmissionOutcome submit(
      const MailEndpoint &endpoint, const QByteArray &secret,
      const OutboundMessage &message, const std::function<bool()> &checkpoint,
      GCancellable *cancel);
};

} // namespace HyprShelld::Emaild
