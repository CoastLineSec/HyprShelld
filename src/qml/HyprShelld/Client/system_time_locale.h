#pragma once

#include <QDBusConnection>
#include <QMap>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {

class SystemTimeLocale : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY changed FINAL)
    Q_PROPERTY(bool busy READ busy NOTIFY changed FINAL)
    Q_PROPERTY(bool ready READ ready NOTIFY changed FINAL)
    Q_PROPERTY(bool inherited READ inherited NOTIFY changed FINAL)
    Q_PROPERTY(QString currentLocale READ currentLocale NOTIFY changed FINAL)
    Q_PROPERTY(QString errorText READ errorText NOTIFY changed FINAL)
    Q_PROPERTY(QVariantList choices READ choices NOTIFY changed FINAL)

public:
    explicit SystemTimeLocale(QObject *parent = nullptr);
    SystemTimeLocale(QDBusConnection bus, QString localeProgram, QObject *parent = nullptr);

    bool active() const { return active_; }
    void setActive(bool active);
    bool busy() const { return phase_ != Phase::Idle; }
    bool ready() const { return active_ && ready_; }
    bool inherited() const { return !state_.contains("LC_TIME") && state_.contains("LANG"); }
    QString currentLocale() const { return state_.value("LC_TIME", state_.value("LANG")); }
    QString errorText() const { return error_; }
    QVariantList choices() const { return choices_; }

    Q_INVOKABLE bool isCurrent(const QString &value) const;
    Q_INVOKABLE void apply(const QString &value);
    Q_INVOKABLE void refresh();

signals:
    void changed();
    void applied();

private slots:
    void systemChanged(const QString &interface, const QVariantMap &values, const QStringList &invalidated);

private:
    enum class Phase { Idle, Loading, Checking, Writing, Verifying };
    void load(Phase phase);
    void read();
    void write();
    void finish(const QString &error = {});

    QDBusConnection bus_;
    QString localeProgram_;
    Phase phase_ = Phase::Idle;
    quint64 generation_ = 0;
    bool active_ = false;
    bool ready_ = false;
    bool invalidated_ = false;
    QMap<QString, QString> state_;
    QVariantList choices_;
    QString target_;
    QString error_;
};

} // namespace HyprShelld
