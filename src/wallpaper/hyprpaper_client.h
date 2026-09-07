#pragma once

#include <QObject>
#include <QString>

#include <memory>

namespace HyprShelld {

// Only the exact companion PID reported by systemd may receive wallpaper
// requests. Readiness means protocol support, not that a frame was displayed.
class HyprpaperClient final : public QObject {
    Q_OBJECT

public:
    enum class FitMode { Cover, Contain, Tile };
    Q_ENUM(FitMode)

    explicit HyprpaperClient(QObject *parent = nullptr,
                            const QString &helperExecutable = {});
    ~HyprpaperClient() override;

    void connectToServer(const QString &socketPath, qint64 expectedPid);
    void disconnectFromServer();
    void refreshStatus();
    [[nodiscard]] bool isReady() const;
    [[nodiscard]] qint64 peerPid() const;

    void apply(quint64 requestToken, const QString &monitor,
               const QString &absolutePath, FitMode fit);

signals:
    void readyChanged(bool ready);
    void connectionFailed(const QString &reason);
    void requestFinished(quint64 requestToken, bool success,
                         const QString &reason);
    void activeWallpaper(const QString &monitor, const QString &path);

private:
    struct Private;
    std::unique_ptr<Private> d;
};

} // namespace HyprShelld
