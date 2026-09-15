#pragma once
#include "system_store.h"
#include <QDBusConnection>
#include <QDBusContext>
#include <QObject>
#include <QTimer>
#include <QThread>

namespace HyprShelld::Login {
class SystemService final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.Login1")
    Q_PROPERTY(QString SnapshotJson READ snapshotJson)
public:
    using Authorizer = std::function<bool(const QString &, const QString &)>;
    SystemService(SystemStore &, QDBusConnection, SystemStore::Sanitizer,
                  Authorizer = {}, QObject *parent = nullptr);
    ~SystemService() override;
    QString snapshotJson() const;
    static bool authorize(QDBusConnection, const QString &sender, const QString &action);
public slots:
    QString Inspect();
    QString Enroll(const QString &mode, const QString &expectedRevision);
    QString Revoke(const QString &expectedRevision);
    QString Publish(const QString &profileJson, const HyprShelld::Login::LoginAssets &assets,
                    bool automatic, const QString &expectedRevision);
    QString Enable(const QString &expectedRevision);
    QString Restore(const QString &expectedRevision);
signals:
    Q_SCRIPTABLE void Changed(const QString &snapshotJson);
    void activity();
private:
    qint64 caller(const QString &sender = {}) const;
    QString finish(const SystemResult &, qint64 caller);
    bool admin(const QString &action, qint64 caller);
    SystemStore &store_;
    QDBusConnection bus_;
    SystemStore::Sanitizer sanitizer_;
    Authorizer authorizer_;
    bool busy_ = false;
    QThread *worker_ = nullptr;
};
void registerSystemTypes();
bool sanitizeSystemImage(const QByteArray &source, QByteArray &result);
} // namespace HyprShelld::Login
