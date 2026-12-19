#pragma once

#include <QByteArray>
#include <QList>
#include <QString>

namespace HyprShelld::EmailMime {

inline constexpr qsizetype maxBytes = 40 * 1024 * 1024;

struct Attachment {
    QString name;
    QByteArray data;
};

// Only fields visible to message readers belong here. The delivery envelope
// and the draft's private attachment identifiers stay with the caller.
struct Content {
    QString to;
    QString cc;
    QString subject;
    QString plainBody;
    QString inReplyTo;
    QString references;
    QList<Attachment> attachments;
    QString formatting;
    // A validated iTIP reply is an alternative body, never a file upload.
    QByteArray calendarReply;
};

[[nodiscard]] bool appendContent(QByteArray &message, const Content &content, const QByteArray &boundary);

} // namespace HyprShelld::EmailMime
