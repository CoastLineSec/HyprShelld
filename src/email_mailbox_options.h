#pragma once

#include <QString>

namespace HyprShelld::MailboxOptions {

inline bool validColor(const QString &slot) {
  if (slot == u"auto" || slot == u"primary" || slot == u"companion" ||
      slot == u"secondary" || slot == u"tertiary")
    return true;
  if (slot.size() != 7 || !slot.startsWith(u'#'))
    return false;
  for (const auto c : QStringView(slot).sliced(1))
    if (!(c >= u'0' && c <= u'9') && !(c >= u'a' && c <= u'f') &&
        !(c >= u'A' && c <= u'F'))
      return false;
  return true;
}

inline bool validAlias(const QString &alias) {
  if (alias.size() > 80 || alias != alias.trimmed() || !alias.isValidUtf16())
    return false;
  for (const auto ch : alias)
    if (ch.category() == QChar::Other_Control || ch.category() == QChar::Other_Format ||
        ch == QChar::LineSeparator || ch == QChar::ParagraphSeparator)
      return false;
  return true;
}

inline bool validHours(int start, int end) {
  return (start == -1 && end == -1) ||
         (start >= 0 && start < 1440 && end >= 0 && end < 1440 && start != end);
}

inline bool validLimit(int limit) {
  return limit == 16 || limit == 64 || limit == 128 || limit == 256 || limit == 512;
}

} // namespace HyprShelld::MailboxOptions
