#pragma once

#include <QDBusConnection>
#include <QObject>
#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {

class LoginClient final : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY changed)
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(bool requestPending READ requestPending NOTIFY changed)
    Q_PROPERTY(QString revisionToken READ revisionToken NOTIFY changed)
    Q_PROPERTY(QString enrolledUid READ enrolledUid NOTIFY changed)
    Q_PROPERTY(bool callerEnrolled READ callerEnrolled NOTIFY changed)
    Q_PROPERTY(QString mode READ mode NOTIFY changed)
    Q_PROPERTY(bool enabled READ enabled NOTIFY changed)
    Q_PROPERTY(bool restoreAvailable READ restoreAvailable NOTIFY changed)
    Q_PROPERTY(QString activationState READ activationState NOTIFY changed)
    Q_PROPERTY(bool published READ published NOTIFY changed)
    Q_PROPERTY(QString publicationSerial READ publicationSerial NOTIFY changed)
    Q_PROPERTY(QString publishedAt READ publishedAt NOTIFY changed)
    Q_PROPERTY(QString publishedProfileJson READ publishedProfileJson NOTIFY changed)
    Q_PROPERTY(QVariantMap publishedAppearance READ publishedAppearance NOTIFY changed)
    Q_PROPERTY(QString publicationStatus READ publicationStatus NOTIFY changed)
    Q_PROPERTY(QString publicationRevision READ publicationRevision NOTIFY changed)
    Q_PROPERTY(QString publicationError READ publicationError NOTIFY changed)
    Q_PROPERTY(QString errorText READ errorText NOTIFY changed)
public:
    explicit LoginClient(QObject *parent = nullptr);
    LoginClient(QDBusConnection system, QDBusConnection session, QObject *parent);
    bool active() const { return active_; }
    void setActive(bool value);
    bool available() const { return available_; }
    bool requestPending() const { return pending_; }
    QString revisionToken() const { return snapshot_.value("revision").toString(); }
    QString enrolledUid() const { return snapshot_.value("enrolledUid").toString(); }
    bool callerEnrolled() const { return available_ && snapshot_.value("callerEnrolled").toBool(); }
    QString mode() const { return snapshot_.value("mode", QStringLiteral("off")).toString(); }
    bool enabled() const { return snapshot_.value("enabled").toBool(); }
    bool restoreAvailable() const { return available_ && snapshot_.value("restoreAvailable").toBool(); }
    QString activationState() const { return snapshot_.value("activationState", QStringLiteral("disabled")).toString(); }
    bool published() const { return snapshot_.value("published").toBool(); }
    QString publicationSerial() const { return snapshot_.value("publicationSerial").toString(); }
    QString publishedAt() const { return snapshot_.value("publishedAt").toString(); }
    QString publishedProfileJson() const { return snapshot_.value("profileJson").toString(); }
    QVariantMap publishedAppearance() const { return appearance_; }
    QString publicationStatus() const { return publicationStatus_; }
    QString publicationRevision() const { return publicationRevision_; }
    QString publicationError() const { return publicationError_; }
    QString errorText() const { return error_; }
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void enroll(const QString &mode, const QString &expectedRevision);
    Q_INVOKABLE void revoke(const QString &expectedRevision);
    Q_INVOKABLE void enableLogin(const QString &expectedRevision);
    Q_INVOKABLE void restoreLogin(const QString &expectedRevision);
    Q_INVOKABLE void publishNow();
signals:
    void changed();
    void operationFinished(bool success);
private slots:
    void systemChanged(const QString &);
    void publicationChanged(const QString &);
private:
    bool acceptSnapshot(const QString &);
    void refreshPublication();
    void admin(const QString &method, const QVariantList &arguments, const QString &expectedRevision);
    void unavailable();
    QDBusConnection system_;
    QDBusConnection session_;
    QTimer timer_;
    QVariantMap snapshot_;
    QVariantMap appearance_;
    bool active_ = false;
    bool available_ = false;
    bool pending_ = false;
    bool publicationRequest_ = false;
    bool inspecting_ = false;
    bool inspectingPublication_ = false;
    quint64 generation_ = 0;
    quint64 requestSerial_ = 0;
    quint64 inspection_ = 0;
    quint64 publicationGeneration_ = 0;
    quint64 publicationInspection_ = 0;
    QString publicationStatus_ = QStringLiteral("unavailable");
    QString publicationRevision_;
    QString publicationError_;
    QString error_;
};

} // namespace HyprShelld
