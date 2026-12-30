#pragma once

#include <QObject>

struct _GSettings;

namespace HyprShelld {
// The empty user value means absence, distinct from an explicit "default".
class DesktopPreference final : public QObject {
  Q_OBJECT
public:
  ~DesktopPreference() override;
  static bool gtkRoute();
  bool open();
  bool writable() const;
  QString value() const;
  QString userValue() const;
  QString backend() const;
  bool write(const QString &value);

signals:
  void changed();

private:
  _GSettings *settings_ = nullptr;
};
} // namespace HyprShelld
