#pragma once

#include <QString>
#include <QStringList>

namespace HyprShelld::Organization {

inline constexpr qsizetype groupLimit = 50;
inline constexpr qsizetype selectionLimit = 100;

inline bool classification(QStringView action) {
  return action == u"junk" || action == u"not-junk";
}

inline bool validAction(QStringView action) {
  return action == u"archive" || action == u"move" || action == u"trash" ||
         action == u"restore" || action == u"undo" || classification(action);
}

// Only physical folders and the supported Gmail label operations are
// presented as destinations. A search view is not a writable mailbox.
inline QString role(QStringView adapter, QStringView server, QStringView special) {
  if (adapter == u"gmail-api") {
    if (server == u"INBOX") return QStringLiteral("inbox");
    if (server == u"SPAM") return QStringLiteral("junk");
    if (server == u"TRASH") return QStringLiteral("trash");
    if (server == u"SENT") return QStringLiteral("gmailSent");
    if (server == u"hyprshelld_archive") return QStringLiteral("gmailArchive");
    if (server.startsWith(u"Label_")) return QStringLiteral("label");
    return {};
  }
  if (special == u"none") return QStringLiteral("folder");
  if (special == u"inbox" || special == u"archive" || special == u"sent" ||
      special == u"trash" || special == u"junk")
    return special.toString();
  return {};
}

inline bool allows(QStringView action, QStringView from, QStringView to) {
  if (from.isEmpty() || to.isEmpty())
    return false;
  if (action == u"undo") return from != u"junk" && to != u"junk"; // Requires the engine's receipt.
  if (action == u"restore") return from == u"trash" && to == u"inbox";
  if (from == u"trash") return false;
  // Classification is an explicit provider decision. A generic move must
  // not double as a spam report, nor silently release mail from Junk.
  if (action == u"not-junk") return from == u"junk" && to == u"inbox";
  if (action == u"junk")
    return to == u"junk" && (from == u"inbox" || from == u"folder" ||
        from == u"archive" || from == u"gmailArchive" || from == u"label");
  if (from == u"junk" || to == u"junk") return false;
  if (action == u"trash") return to == u"trash";
  if (action == u"archive")
    return (to == u"archive" && from != u"archive") ||
           (to == u"gmailArchive" && from == u"inbox");
  return action == u"move" && from != u"gmailSent" &&
         (to == u"inbox" || to == u"folder" || to == u"label");
}

} // namespace HyprShelld::Organization
