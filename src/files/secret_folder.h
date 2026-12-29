#pragma once

#include "document_scope.h"

#include <QElapsedTimer>
#include <QFutureWatcher>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>

namespace HyprShelld {
class FilePreferences;

class SecretFolder final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool active READ active NOTIFY changed)
    Q_PROPERTY(bool hardware READ hardware NOTIFY changed)
    Q_PROPERTY(bool tpmAvailable READ tpmAvailable NOTIFY changed)
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QVariantList items READ items NOTIFY changed)
public:
    explicit SecretFolder(FilePreferences *preferences, QObject *parent = nullptr, DocumentScope scope = {});
    ~SecretFolder() override;
    static bool shutdown();
    QString state() const { return locking_ ? QStringLiteral("pending") : view_.state; }
    bool active() const { return state() == "open" || state() == "pending"; }
    bool busy() const { return busy_; }
    bool hardware() const { return view_.hardware; }
    bool tpmAvailable() const { return view_.tpm; }
    bool available() const { return view_.available; }
    QString error() const { return view_.error; }
    QVariantList items() const { return state() == "open" ? view_.items : QVariantList{}; }
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void lock();
    Q_INVOKABLE void setDesktopVisible(bool visible);
    Q_INVOKABLE QString generateRecovery();
    Q_INVOKABLE void forgetRecovery();
    Q_INVOKABLE void create(const QString &password, const QString &recovery, bool hardware);
    Q_INVOKABLE void unlock(const QString &password, bool recovery);
    Q_INVOKABLE void changePassword(const QString &password, const QString &replacement, bool recovery);
    Q_INVOKABLE void removeVault(const QString &password, bool recovery, const QString &confirmation);
    Q_INVOKABLE void backup(const QUrl &destination);
    Q_INVOKABLE void restoreBackup(const QUrl &source, const QString &recovery);
    Q_INVOKABLE void importFile(const QUrl &source);
    Q_INVOKABLE void exportFile(const QString &name, const QUrl &destination);
    Q_INVOKABLE void removeFile(const QString &name, const QString &version);
    Q_INVOKABLE void openFile(const QString &name);
signals:
    void changed();
    void completed(const QString &operation);
    void clearSensitiveFields();

private slots:
    void preparing(bool starting);
    void tick();

private:
    struct View {
        QString state = "absent";
        QString mount;
        QString error;
        QVariantList items;
        bool available = false;
        bool hardware = false;
        bool tpm = false;
    };
    struct Request {
        QString op;
        QByteArray password{};
        QByteArray other{};
        bool option = false;
        QUrl url{};
        QString name{};
        QString version{};
    };
    static View run(View view, Request request);
    void start(Request request);
    void fail(const QString &message);
    bool eventFilter(QObject *, QEvent *) override;
    FilePreferences *preferences_;
    DocumentScope scope_;
    QFutureWatcher<View> job_;
    QTimer timer_;
    QElapsedTimer activity_;
    QByteArray recovery_;
    View view_;
    bool busy_ = false;
    bool enabled_ = false;
    bool visible_ = false;
    bool locking_ = false;
};
} // namespace HyprShelld
