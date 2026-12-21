#pragma once

#include <QDBusConnection>
#include <QDBusServiceWatcher>

namespace HyprShelld {
class NoteSync;

class NoteAccountsClient final : public QObject {
    Q_OBJECT
public:
    NoteAccountsClient(NoteSync &sync, const QDBusConnection &bus);

private slots:
    void invalidate();

private:
    void send(quint64 token, const QString &account, const QString &generation, const QByteArray &request);
    NoteSync &sync_;
    QDBusConnection bus_;
    QDBusServiceWatcher watcher_;
    QString owner_;
    bool activationPending_ = false;
};
} // namespace HyprShelld
