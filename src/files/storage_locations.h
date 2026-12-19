#pragma once

#include <QObject>
#include <QVariantMap>
#include <memory>

namespace HyprShelld {

class StorageLocations final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QString server READ server NOTIFY changed)
    Q_PROPERTY(QVariantList items READ items NOTIFY changed)
    Q_PROPERTY(QVariantMap prompt READ prompt NOTIFY changed)

public:
    explicit StorageLocations(QObject *parent = nullptr);
    ~StorageLocations() override;
    void setEnabled(bool enabled);
    bool busy() const;
    QString error() const;
    QString server() const;
    QVariantList items() const;
    QVariantMap prompt() const;

    Q_INVOKABLE void devices();
    Q_INVOKABLE void discover();
    Q_INVOKABLE void connectAddress(const QString &address);
    Q_INVOKABLE void connectPin(const QString &address);
    Q_INVOKABLE void activate(int id, const QString &action);
    Q_INVOKABLE void authenticate(const QString &user, const QString &domain,
                                  const QString &password, bool guest, const QString &lifetime = QStringLiteral("never"));
    Q_INVOKABLE void useSaved(const QString &id);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void close();

signals:
    void changed();
    void credentialWarning(const QString &message);
    void openRequested(const QString &path);

private:
    struct State;
    std::unique_ptr<State> d;
};

} // namespace HyprShelld
