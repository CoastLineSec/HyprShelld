#pragma once

#include "api_mail_adapter.h"

namespace HyprShelld::Emaild::GraphSubmission {

struct Request {
  QUrl url;
  QByteArray contentType;
  QByteArray body;
  QByteArray range;
  QByteArray etag;
};

using Exchange = std::function<ApiMailAdapter::Response(const Request &)>;

[[nodiscard]] bool validId(QStringView id);

[[nodiscard]] SubmissionOutcome submit(
    const OutboundMessage &message, const Exchange &exchange,
    const std::function<bool(const QString &)> &checkpoint);

} // namespace HyprShelld::Emaild::GraphSubmission
