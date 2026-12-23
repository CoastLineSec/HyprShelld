#pragma once

#include <QHash>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

#include <memory>

namespace HyprShelld {

// One metadata-only observer shared by all bars in a shell process.
class CaptureMonitor : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY enabledChanged)
    Q_PROPERTY(bool compositorLive READ compositorLive WRITE setCompositorLive NOTIFY compositorLiveChanged)
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(bool active READ active NOTIFY changed)
    Q_PROPERTY(QStringList applications READ applications NOTIFY changed)
    Q_PROPERTY(bool devicesAvailable READ devicesAvailable NOTIFY changed)
    Q_PROPERTY(QStringList microphoneApplications READ microphoneApplications NOTIFY changed)
    Q_PROPERTY(QStringList cameraApplications READ cameraApplications NOTIFY changed)

public:
    explicit CaptureMonitor(QObject *parent = nullptr);
    ~CaptureMonitor() override;

    bool enabled() const { return enabled_; }
    bool compositorLive() const { return compositorLive_; }
    bool available() const { return available_; }
    bool active() const { return !activity_.screen.isEmpty(); }
    const QStringList &applications() const { return activity_.screen; }

    bool devicesAvailable() const { return devicesAvailable_; }
    const QStringList &microphoneApplications() const { return activity_.microphone; }
    const QStringList &cameraApplications() const { return activity_.camera; }

    void setEnabled(bool enabled);
    void setCompositorLive(bool live);

    Q_INVOKABLE void captureChanged(bool started, const QString &kind);

signals:
    void enabledChanged();
    void compositorLiveChanged();
    void changed();

private:
    struct Activity {
        QStringList screen;
        QStringList microphone;
        QStringList camera;
        bool operator==(const Activity &) const = default;
    };
    class Graph;
    void connectGraph();
    void disconnectGraph();
    void update();

    std::unique_ptr<Graph> graph_;
    QTimer retry_;
    QTimer startup_;
    QHash<QString, int> captures_;
    Activity activity_;
    bool devicesAvailable_ = false;
    bool enabled_ = false;
    bool compositorLive_ = false;
    bool available_ = false;
};

} // namespace HyprShelld
