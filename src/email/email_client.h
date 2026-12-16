#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <QObject>
#include <QVariantList>
#include <QVariantMap>

namespace HyprShelld {

class EmailClient final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY changed)
    Q_PROPERTY(QString notice READ notice NOTIFY changed)
    Q_PROPERTY(QVariantList profiles READ profiles NOTIFY changed)
    Q_PROPERTY(QVariantList folders READ folders NOTIFY changed)
    Q_PROPERTY(QVariantList messages READ messages NOTIFY changed)
    Q_PROPERTY(QString density READ density NOTIFY changed)
    Q_PROPERTY(QString readingPane READ readingPane NOTIFY changed)

public:
    explicit EmailClient(QObject *parent = nullptr);
    EmailClient(QDBusConnection connection, QObject *parent);

    [[nodiscard]] bool ready() const { return available_ && state_ == QStringLiteral("ready"); }
    [[nodiscard]] bool available() const { return ready() && authorityAvailable_; }
    [[nodiscard]] bool busy() const { return refreshing_ || saving_; }
    [[nodiscard]] QString errorMessage() const { return error_; }
    [[nodiscard]] QString notice() const;
    [[nodiscard]] QVariantList profiles() const { return profiles_; }
    [[nodiscard]] QVariantList folders() const { return {}; }
    [[nodiscard]] QVariantList messages() const { return {}; }
    [[nodiscard]] QString density() const;
    [[nodiscard]] QString readingPane() const;

    void start();

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void save(const QString &density, const QString &readingPane);
    Q_INVOKABLE void selectProfile(const QString &profileId);
    Q_INVOKABLE void selectFolder(const QString &profileId, const QString &folderId);
    Q_INVOKABLE void selectMessage(const QString &messageId);
    Q_INVOKABLE void openOnlineAccounts();

signals:
    void changed();
    void saved();
    void saveFailed();

private slots:
    void snapshotChanged(qulonglong revision);
    void authorityChanged(bool available);

private:
    void invalidate(const QString &message, bool saveFailed = false);
    bool applySnapshot(const QVariantMap &snapshot);
    void refreshFinished(const QDBusMessage &reply, quint64 ownerGeneration,
                         quint64 requestSerial);
    void saveFinished(const QDBusMessage &reply, quint64 ownerGeneration,
                      QVariantMap requestedPreferences);

    QDBusConnection connection_;
    quint64 ownerGeneration_ = 0;
    quint64 refreshSerial_ = 0;
    quint64 revision_ = 0;
    bool started_ = false;
    bool refreshing_ = false;
    bool refreshQueued_ = false;
    bool saving_ = false;
    bool preserveSaveError_ = false;
    bool available_ = false;
    bool authorityAvailable_ = true;
    QString state_;
    QString error_;
    QString notice_;
    QVariantMap preferences_;
    QVariantList profiles_;
};

} // namespace HyprShelld
