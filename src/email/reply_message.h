#pragma once

#include <QStringList>
#include <QVariantMap>

namespace HyprShelld::ReplyMessage {

// Only visible headers and the plain-text alternative enter a new draft.
struct Source {
    QString sender;
    QStringList to, cc, replyTo, references;
    QString messageId, subject, plainBody;
    qint64 receivedAtUtcMs = 0;
    bool sent = false;
};

struct Result {
    QVariantMap fields;
    QString error;
};

[[nodiscard]] Result build(const QString &operation, const Source &source, const QStringList &ownAddresses);

} // namespace HyprShelld::ReplyMessage
