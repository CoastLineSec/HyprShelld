#pragma once

#include "camel_imap_adapter.h"
#include "email_thread.h"

#include <QRegularExpression>

#pragma push_macro("signals")
#undef signals
#include <camel/camel.h>
#pragma pop_macro("signals")

#include <memory>
#include <utility>

namespace HyprShelld::Emaild::HeaderParsing {

constexpr qsizetype maxHeader = 8192;

inline QString line(QString value) {
  for (auto &c : value) {
    if (c.category() == QChar::Other_Control || c == QChar::LineSeparator ||
        c == QChar::ParagraphSeparator)
      c = u' ';
  }
  return value.trimmed();
}

// A structured address is one mailbox. Never reinterpret a display name or
// a second address embedded in the email field as an additional recipient.
inline QString mailbox(QString name, const QString &email) {
  static const QRegularExpression invalid(
      QStringLiteral(R"([\s\p{C}\p{Z}<>:;,\\()\[\]"])"));
  if (email.size() > maxHeader || name.size() > maxHeader ||
      email.count(u'@') != 1 || email.startsWith(u'@') ||
      email.endsWith(u'@') || email.contains(invalid))
    return {};
  name = line(name);
  if (name.isEmpty() || name == email)
    return email;
  static const QRegularExpression special(
      QStringLiteral(R"([<>@.:;,\\()\[\]"])"));
  if (name.contains(special)) {
    name.replace(u'\\', QStringLiteral("\\\\"));
    name.replace(u'"', QStringLiteral("\\\""));
    name = u'"' + name + u'"';
  }
  return name + u" <" + email + u'>';
}

// Parse address syntax before decoding encoded words. A comma inside an
// encoded display name must never split the mailbox into two recipients.
inline bool addresses(const QString &value, QStringList &list, bool repaired = false) {
  std::unique_ptr<CamelInternetAddress, decltype(&g_object_unref)> decoded(
      camel_internet_address_new(), g_object_unref);
  const int count = camel_address_decode(CAMEL_ADDRESS(decoded.get()),
                                         value.toUtf8().constData());
  if (count < 0 || list.size() + count > 256)
    return false;
  for (int i = 0; i < count; ++i) {
    const char *name = nullptr;
    const char *email = nullptr;
    if (!camel_internet_address_get(decoded.get(), i, &name, &email))
      return false;
    const auto address = QString::fromUtf8(email);
    const auto text = repaired && address.contains(QChar::ReplacementCharacter)
                        ? QString{} : mailbox(QString::fromUtf8(name), address);
    if (text.size() > maxHeader)
      return false;
    // A malformed Reply-To must not silently redirect a reply to From.
    list.append(text.isEmpty() ? QStringLiteral("<>") : text);
  }
  return true;
}

inline void appendReference(QStringList &ids, const QString &id) {
  if (!EmailThread::validId(id) || ids.contains(id))
    return;
  ids.append(id);
  qsizetype length = ids.size() - 1; // Separators between IDs.
  for (const auto &item : std::as_const(ids))
    length += item.size();
  while (ids.size() > 32 || length > 4096)
    length -= ids.takeFirst().size() + 1;
}

inline void references(QStringList &ids, const QString &value) {
  static const QRegularExpression reference(QStringLiteral(R"(<[^<>\s]+>)"));
  auto matches = reference.globalMatch(value);
  while (matches.hasNext())
    appendReference(ids, matches.next().captured());
}

inline bool withinBounds(const ImapEnvelopeMetadata &message) {
  qsizetype total = 0;
  for (const auto *list :
       {&message.to, &message.cc, &message.replyTo, &message.references}) {
    if (list->size() > 256)
      return false;
    for (const auto &value : *list)
      total += value.size();
  }
  return total <= 32 * 1024 && message.recipients.size() <= 256 &&
         message.subject.size() <= maxHeader &&
         message.sender.size() <= maxHeader &&
         message.rfcMessageId.size() <= maxHeader;
}

// Preserve complete reply targets independently of the display summary. Do
// not let a display-side truncation turn a mailbox into a different address.
inline void boundIncoming(ImapEnvelopeMetadata &message) {
  if (message.subject.size() > maxHeader) {
    message.subject.truncate(maxHeader);
    if (message.subject.back().isHighSurrogate())
      message.subject.chop(1);
  }
  if (!message.subject.isValidUtf16())
    message.subject.clear();
  for (auto *value : {&message.sender, &message.rfcMessageId})
    if (value->size() > maxHeader || !value->isValidUtf16())
      value->clear();

  qsizetype remaining = 32 * 1024;
  for (auto *list : {&message.replyTo, &message.to, &message.cc}) {
    qsizetype length = 0;
    for (const auto &value : std::as_const(*list))
      length += value.size();
    const auto reserve = (list == &message.replyTo ? 2 : list == &message.to ? 1 : 0)
                           * EmailThread::omittedRecipients.size();
    if (list->size() > 256 || length > remaining - reserve) {
      *list = {EmailThread::omittedRecipients};
      length = EmailThread::omittedRecipients.size();
    }
    remaining -= length;
  }
  for (const auto &id : std::as_const(message.references))
    remaining -= id.size();
  if (remaining < 0)
    message.references.clear();

  qsizetype size = 0;
  for (const auto &value : std::as_const(message.recipients))
    size += value.size() + 2;
  if (size > maxHeader + 2 || message.recipients.size() > 256 ||
      message.to.contains(EmailThread::omittedRecipients) ||
      message.cc.contains(EmailThread::omittedRecipients))
    message.recipients.clear();
}

// Common allowlist for RFC 5322 fields from IMAP and Gmail. Ignore any extra
// fields returned by a server, including blind recipients.
struct MimeHeaders {
  ImapEnvelopeMetadata &message;
  QStringList inReplyTo;

  // Only ordinary incoming metadata may be salvaged. Sent verification
  // uses add() directly, including its original size and syntax checks.
  bool addIncoming(QStringView name, QString value, bool clipped = false,
                   bool repaired = false) {
    if (name == u"bcc")
      return true;
    QStringList *list = name == u"to" ? &message.to
                        : name == u"cc" ? &message.cc
                        : name == u"reply-to" ? &message.replyTo : nullptr;
    if (list && list->contains(EmailThread::omittedRecipients))
      return true;
    if (value.contains(u'\n') || value.contains(u'\r')) {
      static const QRegularExpression fold(QStringLiteral("\\r?\\n[ \\t]+"));
      value.replace(fold, QStringLiteral(" "));
      if (value.contains(u'\r') || value.contains(u'\n'))
        return false;
    }
    if (name == u"subject" && value.size() > maxHeader) {
      value.truncate(maxHeader);
      if (value.back().isHighSurrogate())
        value.chop(1);
    }
    if ((clipped && name != u"subject") || !value.isValidUtf16() ||
        !add(name, std::move(value), repaired) || (list && list->size() > 256)) {
      if (list)
        *list = {EmailThread::omittedRecipients};
      else if (name == u"from")
        message.sender.clear();
    }
    return true;
  }

  bool add(QStringView name, QString value, bool repaired = false) {
    if (name == u"bcc")
      return true;
    if (value.size() > maxHeader || value.contains(QChar::Null))
      return false;
    static const QRegularExpression fold(QStringLiteral("\\r?\\n[ \\t]+"));
    value.replace(fold, QStringLiteral(" "));
    if (value.contains(u'\r') || value.contains(u'\n'))
      return false;
    value = value.trimmed();
    if (name == u"from" || name == u"to" || name == u"cc" ||
        name == u"reply-to") {
      QStringList list;
      if (!value.isEmpty() && !addresses(value, list, repaired))
        return false;
      if (name == u"from") {
        message.sender = list.join(u", ");
      } else if (name == u"reply-to") {
        if (list.isEmpty())
          list.append(QStringLiteral("<>"));
        message.replyTo.append(list);
      } else if (!list.isEmpty()) {
        const auto merged = list.join(u", ");
        if (merged.size() > maxHeader)
          return false;
        message.recipients.append(merged);
        (name == u"to" ? message.to : message.cc).append(list);
      }
    } else if (name == u"subject") {
      std::unique_ptr<char, decltype(&g_free)> decoded(
          camel_header_decode_string(value.toUtf8().constData(), "UTF-8"),
          g_free);
      message.subject =
          line(decoded ? QString::fromUtf8(decoded.get()) : value);
    } else if (name == u"message-id") {
      message.rfcMessageId = line(value);
    } else if (name == u"references") {
      references(message.references, value);
    } else if (name == u"in-reply-to") {
      references(inReplyTo, value);
    } else if (name == u"date" && !message.internalDateUtcMs) {
      const auto date = QDateTime::fromString(value, Qt::RFC2822Date);
      if (date.isValid() && date.toMSecsSinceEpoch() > 0)
        message.internalDateUtcMs = date.toMSecsSinceEpoch();
    }
    return true;
  }

  void finish() {
    if (message.references.isEmpty() && inReplyTo.size() == 1)
      message.references = inReplyTo;
  }
};

} // namespace HyprShelld::Emaild::HeaderParsing
