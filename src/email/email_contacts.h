#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <QObject>
#include <QStringList>
#include <QTimer>

namespace HyprShelld {

class EmailContacts final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool granted READ granted NOTIFY changed)
    Q_PROPERTY(QStringList candidates READ candidates NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
public:
    explicit EmailContacts(QDBusConnection connection, QObject *parent = nullptr);

    bool granted() const { return granted_; }
    QStringList candidates() const { return candidates_; }
    bool busy() const { return reading_ || !token_.isEmpty(); }
    QString error() const { return error_; }

    Q_INVOKABLE void bindProfile(const QString &profile, const QString &label, bool loadSuggestions = true);
    Q_INVOKABLE bool requestAccess();
    Q_INVOKABLE void revoke();
    Q_INVOKABLE bool pick();
    Q_INVOKABLE bool review(const QString &rawMailbox, const QString &mode);
    Q_INVOKABLE bool importCard(const QByteArray &bytes);

signals:
    void changed();
    void picked(const QString &rawMailbox);

private slots:
    void suggestionsChanged(const QDBusMessage &message);
    void emailResult(const QByteArray &result, const QDBusMessage &message);

private:
    void refresh(bool revoke = false);
    void invalidate();
    void finishReview(const QString &message = {});
    bool startReview(const QString &action, const QString &mailbox = {}, const QByteArray &card = {});
    QDBusConnection bus_;
    QTimer reviewTimeout_;
    QString profile_, label_, error_, token_, action_, reviewOwner_;
    QStringList candidates_;
    quint64 generation_ = 0;
    bool loadSuggestions_ = false;
    bool granted_ = false;
    bool reading_ = false;
};
} // namespace HyprShelld
