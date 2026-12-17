#pragma once

#include <QByteArray>
#include <QStringList>
#include <QStringView>

#include <optional>

namespace HyprShelld::Emaild {

struct LocalDraft;

[[nodiscard]] inline bool supportsSubmission(QStringView adapter) {
  return adapter == u"fastmail-jmap-mail" || adapter == u"gmail-api";
}

// Keep the envelope private to the engine. The canonical MIME omits Bcc.
// Addresses are stored in To, Cc, Bcc order, without display names.
struct OutboundMessage final {
  QString sender;
  QStringList recipients;
  QByteArray mime;
  QString messageId;
  bool requiresSmtpUtf8 = false;
  qsizetype blindCount = 0;
  QString inReplyTo;
  QString references;
  QString subject;
};

[[nodiscard]] std::optional<OutboundMessage>
prepareMessage(const LocalDraft &draft, QStringView outboxId, qint64 createdUtcMs);

// For the authenticated Gmail request only. Never cache or export this copy.
[[nodiscard]] std::optional<QByteArray>
gmailSubmissionMime(const OutboundMessage &message);

enum class SubmissionOutcome { Accepted, TemporaryFailure, Rejected, Unknown };
enum class SubmissionPhase { BeforeData, AwaitingAcceptance };

// Classify a terminated exchange. A missing final acknowledgement can mean
// the receiving server accepted the message before the connection closed.
[[nodiscard]] inline SubmissionOutcome smtpOutcome(SubmissionPhase phase,
                                                    int replyCode) {
  if (replyCode >= 400 && replyCode < 500)
    return SubmissionOutcome::TemporaryFailure;
  if (replyCode >= 500 && replyCode < 600)
    return SubmissionOutcome::Rejected;
  if (phase == SubmissionPhase::BeforeData)
    return SubmissionOutcome::TemporaryFailure;
  return replyCode == 250 ? SubmissionOutcome::Accepted : SubmissionOutcome::Unknown;
}

} // namespace HyprShelld::Emaild
