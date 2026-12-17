#pragma once

#include <QByteArray>
#include <QStringList>
#include <QStringView>

#include <optional>

namespace HyprShelld::Emaild {

struct LocalDraft;

// Keep the envelope private to the engine. Blind recipients are envelope
// destinations only and must not be reconstructed from message headers.
struct OutboundMessage final {
  QString sender;
  QStringList recipients;
  QByteArray mime;
  QString messageId;
  bool requiresSmtpUtf8 = false;
};

[[nodiscard]] std::optional<OutboundMessage>
prepareMessage(const LocalDraft &draft, QStringView outboxId, qint64 createdUtcMs);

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
