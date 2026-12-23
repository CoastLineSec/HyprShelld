#pragma once

#include <QFutureWatcher>
#include <QSet>
#include <QSocketNotifier>
#include <QString>
#include <QTimer>

#include <functional>
#include <memory>

struct sd_login_monitor;

namespace HyprShelld {

struct UsbCameraSample {
    bool available = false;
    bool hasDevices = false;
    // A single UVC function can expose both video and metadata nodes.
    QList<QSet<QString>> active;
};

struct UsbCameraSource {
    enum class Access { Denied, Metadata, Capture };
    std::function<QByteArray()> activeSeat;
    std::function<UsbCameraSample(const QByteArray &)> sample;

    static UsbCameraSource local();
    static UsbCameraSample inspect(const QString &videoClass,
        const std::function<Access(const QString &)> &permitted);
};

class UsbCameraMonitor final : public QObject {
    Q_OBJECT

public:
    explicit UsbCameraMonitor(UsbCameraSource source);
    ~UsbCameraMonitor() override;

    void setEnabled(bool enabled);
    bool available() const { return sample_.available; }
    void receiversStopped(const QSet<QString> &paths);
    int unmatched(const QSet<QString> &pipeWirePaths) const;

signals:
    void changed();

private:
    void check();
    void clear();
    void publish(UsbCameraSample sample);

    UsbCameraSource source_;
    UsbCameraSample sample_;
    QTimer timer_;
    QFutureWatcher<UsbCameraSample> worker_;
    sd_login_monitor *login_ = nullptr;
    std::unique_ptr<QSocketNotifier> notifier_;
    QByteArray seat_;
    bool enabled_ = false;
    bool pending_ = false;
    bool stale_ = false;
};

} // namespace HyprShelld
