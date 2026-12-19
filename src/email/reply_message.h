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

// Use only complete, visible sender and recipient headers from the selected message.
[[nodiscard]] QStringList contactMailboxes(const Source &source);

// Return only a member of the selected account's verified addresses.
[[nodiscard]] QString matchingAddress(const Source &source, const QStringList &addresses);

[[nodiscard]] Result build(const QString &operation, const Source &source, const QStringList &ownAddresses);

} // namespace HyprShelld::ReplyMessage
