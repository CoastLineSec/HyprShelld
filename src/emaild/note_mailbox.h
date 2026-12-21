#pragma once

#include <QStringView>

namespace HyprShelld::Emaild {

// Fastmail and Apple Notes share a mailbox. Moving a message out of this
// tree can delete a note on another device. Match the provider's path, never
// a local display alias, a subject or an arbitrary folder named "Notes".
inline bool fastmailNotesPath(QStringView path, QStringView delimiter) {
  const auto component = [&](QStringView name) {
    return path.startsWith(name, Qt::CaseInsensitive) &&
           (path.size() == name.size() ||
            (!delimiter.isEmpty() && path.sliced(name.size()).startsWith(delimiter)));
  };
  if (component(u"INBOX") && path.size() > 5)
    path = path.sliced(5 + delimiter.size());
  return component(u"Notes");
}

} // namespace HyprShelld::Emaild
