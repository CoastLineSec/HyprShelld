#pragma once

#include <QObject>
#include <QProcess>
#include <QTimer>

struct _GSettings;

namespace HyprShelld {

class HourCyclePublisher final : public QObject {
  Q_OBJECT
public:
  explicit HourCyclePublisher(QObject *parent = nullptr);
  ~HourCyclePublisher() override;

  bool writable();
  QString status(bool enabled, const QString &cycle);
  void publish(const QString &cycle);
  void stop();

signals:
  void changed();

private:
  bool available();
  QString observed() const;
  void backendChanged();
  void finished(bool success);

  _GSettings *settings_ = nullptr;
  QProcess writer_;
  QTimer deadline_;
  QTimer settle_;
  QString target_;
  QString pending_;
  bool failed_ = false;
};

} // namespace HyprShelld
