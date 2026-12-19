#pragma once

#include <QDateTime>
#include <QUuid>
#include <QVariantMap>

#include <optional>

namespace HyprShelld::MailSearch {

inline constexpr int maximumMailboxes = 64;

inline bool validName(const QString &name) {
  if (name.isEmpty() || name.size() > 80 || name != name.trimmed() || !name.isValidUtf16())
    return false;
  for (const auto ch : name)
    if (ch.category() == QChar::Other_Control || ch.category() == QChar::Other_Format ||
        ch == QChar::LineSeparator || ch == QChar::ParagraphSeparator)
      return false;
  return true;
}

struct Query {
  QVariantMap fields;
  qint64 fromUtcMs = 0;
  qint64 untilUtcMs = 0;
};

// Validate at both ends of the private bus. Scope alone must never silently
// turn an empty or misspelled filter into a request for an entire mailbox.
inline std::optional<Query> parse(const QVariantMap &input) {
  using namespace Qt::StringLiterals;
  Query query;
  auto &fields = query.fields;
  bool constrained = false;
  for (const auto &key : {u"text"_s, u"exclude"_s, u"sender"_s, u"recipient"_s, u"subject"_s,
                          u"profileId"_s, u"folderId"_s, u"fromDate"_s, u"toDate"_s}) {
    const auto value = input.value(key, QString{});
    if (value.metaType().id() != QMetaType::QString)
      return {};
    const auto text = value.toString();
    if (text.size() > 256 || !text.isValidUtf16())
      return {};
    for (const auto c : text)
      if (c.category() == QChar::Other_Control || c == QChar::LineSeparator || c == QChar::ParagraphSeparator)
        return {};
    fields.insert(key, text.trimmed());
    if (key == u"profileId" || key == u"folderId") {
      const QUuid uuid(text);
      if (!text.isEmpty() && (uuid.isNull() || uuid.toString(QUuid::WithoutBraces) != text))
        return {};
    } else if (key == u"fromDate" || key == u"toDate") {
      if (text.isEmpty())
        continue;
      const auto date = QDate::fromString(text, Qt::ISODate);
      if (date < QDate(1970, 1, 1) || date.toString(Qt::ISODate) != text)
        return {};
      // Inclusive local calendar days, including 23 and 25 hour days.
      const auto boundary = (key == u"fromDate" ? date : date.addDays(1)).startOfDay();
      if (!boundary.isValid())
        return {};
      if (key == u"fromDate")
        query.fromUtcMs = qMax(qint64{0}, boundary.toMSecsSinceEpoch());
      else
        query.untilUtcMs = boundary.toMSecsSinceEpoch();
      constrained |= query.fromUtcMs != 0 || query.untilUtcMs != 0;
    } else if (!text.trimmed().isEmpty()) {
      constrained = true;
    }
  }
  for (const auto &key : {u"unread"_s, u"starred"_s, u"attachments"_s, u"includeBody"_s}) {
    const auto flag = input.value(key, key == u"includeBody");
    if (flag.metaType().id() != QMetaType::Bool)
      return {};
    fields.insert(key, flag);
    if (key != u"includeBody" && flag.toBool())
      constrained = true;
  }
  for (auto it = input.cbegin(); it != input.cend(); ++it)
    if (!fields.contains(it.key()))
      return {};
  if (!constrained || (query.untilUtcMs && query.fromUtcMs >= query.untilUtcMs)
      || (fields.value(u"profileId"_s).toString().isEmpty()
          && !fields.value(u"folderId"_s).toString().isEmpty()))
    return {};
  // Preserve the canonical form of searches saved before exclusions.
  if (fields.value(u"exclude"_s).toString().isEmpty())
    fields.remove(u"exclude"_s);
  return query;
}

} // namespace HyprShelld::MailSearch
