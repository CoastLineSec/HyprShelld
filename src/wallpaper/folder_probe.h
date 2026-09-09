#pragma once

#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QTimer>

namespace HyprShelld {
struct WallpaperFolderEntry { QString path; QString fileName; QString identity; };

// One bounded, explicitly requested inventory. Images are validated separately
// against the inventory identities before either browsing or rotation uses them.
class WallpaperFolderProbe final : public QObject {
    Q_OBJECT
public:
    explicit WallpaperFolderProbe(QObject *parent = nullptr, const QString &helperExecutable = {});
    ~WallpaperFolderProbe() override;
    uint read(const QString &folder);
    void cancel();
signals:
    void finished(uint token, const QList<WallpaperFolderEntry> &entries, const QString &error);
private:
    void readOutput();
    void finish(int code, QProcess::ExitStatus status);
    void fail(const QString &error);
    QString executable_;
    QString folder_;
    QPointer<QProcess> process_;
    QTimer timer_;
    QByteArray response_;
    uint token_ = 0;
};
}
Q_DECLARE_METATYPE(HyprShelld::WallpaperFolderEntry)
