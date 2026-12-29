#pragma once

#include "document_scope.h"

#include <QObject>
#include <QPointer>
#include <QSet>
#include <QVariantList>

#include <atomic>
#include <memory>

class QDBusMessage;

namespace HyprShelld {
class DocumentOpener final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged FINAL)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged FINAL)
    Q_PROPERTY(QVariantList applications READ applications NOTIFY applicationsChanged FINAL)
public:
    explicit DocumentOpener(QObject *parent = nullptr, DocumentScope scope = {});
    ~DocumentOpener() override;
    void setEnabled(bool enabled);
    static bool isDirectoryHandler();
    bool busy() const { return bool(cancelled_) || !pendingPanes_.isEmpty(); }
    Q_INVOKABLE QObject *createPane(QObject *owner);
    QString error() const { return error_; }
    QVariantList applications() const { return applications_; }

    Q_INVOKABLE void open(const QString &path);
    Q_INVOKABLE void choose(const QString &path);
    Q_INVOKABLE void launch(const QString &id);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void clearError();

signals:
    void busyChanged();
    void enabledChanged(bool enabled);
    void errorChanged();
    void applicationsChanged();
    void choicesReady();
    void launchFinished(bool success);
    void opened(const QString &path);

private:
    enum class Action { Open, Choose, Launch };
    void start(Action action, QString path, QString id = {});
    void activateViewer(const QDBusMessage &message, const QString &path);
    void resetChoice();

    DocumentScope scope_;
    QPointer<DocumentOpener> sharedOpener_;
    QSet<DocumentOpener *> pendingPanes_;
    bool enabled_ = false;
    std::shared_ptr<std::atomic_bool> cancelled_;
    QString error_;
    QVariantList applications_;
    QString path_;
    QList<quint64> identity_;
};
} // namespace HyprShelld
