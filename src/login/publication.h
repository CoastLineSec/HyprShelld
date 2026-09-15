#pragma once

#include "profile.h"
#include "configd/config_store.h"
#include <QDBusConnection>
#include <QDBusContext>
#include <QDBusMessage>
#include <QObject>
#include <QProcess>
#include <QTimer>
#include <functional>

namespace HyprShelld::Login {

// Lives in independently activatable configd. No shell startup, preferences
// writer, rotation timer, or pre-login user-bus dependency is introduced.
class Publication final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.LoginPublication1")
public:
    Publication(QDBusConnection session, QDBusConnection system, QString imageWorker, QObject *parent = nullptr);
    ~Publication() override;
    void setInputs(const ConfigState &, const QString &effectiveMode);
    void start();

public slots:
    QString GetSnapshot() const;
    void PublishNow();

signals:
    void SnapshotChanged(const QString &snapshot);

private slots:
    void colorsChanged(const QString &, const QDBusMessage &);
    void wallpaperChanged(const QString &, const QDBusMessage &);
    void systemChanged(const QString &, const QDBusMessage &);
    void ownerChanged(const QString &, const QString &, const QString &);

private:
    void schedule(bool manual = false);
    void begin();
    void inspectFinished(quint64, const QJsonObject &);
    void colorsFinished(quint64, const QJsonObject &);
    void prepare(quint64, const QJsonObject &wallpaper = {});
    void nextAsset(quint64);
    void publish(quint64);
    void updateStatus(const QString &status, const QString &error = {});
    void finish(const QString &status, const QString &error = {});
    void callJson(const QDBusConnection &, const QString &service, const QString &path,
        const QString &interface, const QString &method, const QVariantList &, bool autoStart,
        quint64 serial, std::function<void(quint64, const QJsonObject &)>);

    QDBusConnection session_;
    QDBusConnection system_;
    QString imageWorker_;
    ConfigState inputs_;
    QString mode_;
    bool started_ = false;
    bool ready_ = false;
    bool busy_ = false;
    bool queued_ = false;
    bool manual_ = false;
    bool jobManual_ = false;
    quint64 serial_ = 0;
    quint64 jobSerial_ = 0;
    QString systemRevision_;
    QString snapshot_;
    Profile profile_;
    QList<QByteArray> assets_;
    QStringList paths_;
    QMap<QString, int> pathIndexes_;
    QProcess worker_;
    QTimer debounce_;
    QTimer workerDeadline_;
    QTimer jobDeadline_;
    QByteArray workerBytes_;
    QString lastPublishedKey_;
    QString machinePolicy_;
    QJsonObject colorSources_;
};
}
