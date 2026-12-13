#pragma once

#include <QDBusConnection>
#include <QDBusContext>
#include <QDBusMessage>
#include <QDBusObjectPath>

namespace HyprShelld {

class BluetoothAgent final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.bluez.Agent1")

public:
    explicit BluetoothAgent(QDBusConnection bus, QObject *parent = nullptr);
    ~BluetoothAgent() override;
    void start(const QString &owner, const QString &devicePath);
    void stop();
    bool respond(bool accept, const QString &value);
    QString prompt() const { return prompt_; }
    QString code() const { return code_; }

signals:
    void ready();
    void failed(const QString &userMessage);
    void changed();

public slots:
    Q_SCRIPTABLE void Release();
    Q_SCRIPTABLE void Cancel();
    Q_SCRIPTABLE QString RequestPinCode(const QDBusObjectPath &device);
    Q_SCRIPTABLE uint RequestPasskey(const QDBusObjectPath &device);
    Q_SCRIPTABLE void RequestConfirmation(const QDBusObjectPath &device, uint passkey);
    Q_SCRIPTABLE void RequestAuthorization(const QDBusObjectPath &device);
    Q_SCRIPTABLE void DisplayPinCode(const QDBusObjectPath &device, const QString &pin);
    Q_SCRIPTABLE void DisplayPasskey(const QDBusObjectPath &device, uint passkey, ushort entered);
    Q_SCRIPTABLE void AuthorizeService(const QDBusObjectPath &device, const QString &uuid);

private:
    bool fromBluez() const;
    void request(const QDBusObjectPath &device, const QString &kind, const QString &code = {});
    void clearPrompt();
    void closeAgent(bool unregister);

    QDBusConnection bus_;
    QString owner_, devicePath_, agentPath_;
    bool registered_ = false;
    QDBusMessage pending_;
    QString prompt_, code_;
};

} // namespace HyprShelld
