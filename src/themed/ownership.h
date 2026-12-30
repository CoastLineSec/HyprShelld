#pragma once

#include <QString>

namespace HyprShelld {
// A write-ahead record makes both setting and resetting a key recoverable.
// No prior user value (empty) is different from a saved "default".
struct Ownership {
  QString backend;
  QString previous;
  QString last;
  QString pending;
  bool restoring = false;
  bool overridden = false;

  bool load(const QString &identity);
  bool save() const;
  bool settle(const QString &current);
  bool owns(const QString &current) const;
};
} // namespace HyprShelld
