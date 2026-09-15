#pragma once

#include <QFutureWatcher>
#include <QPointer>
#include <QQuickItem>
#include <QQuickWindow>
#include <QtQml/qqmlregistration.h>

#include <memory>

namespace HyprShelld {

struct LoginStartupContext;

// This is an advisory queued-frame acknowledgement, not a presentation receipt.
class LoginStartupReporter : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QQuickItem *surface READ surface WRITE setSurface NOTIFY surfaceChanged)
    Q_PROPERTY(QString outputName READ outputName WRITE setOutputName NOTIFY outputNameChanged)

public:
    explicit LoginStartupReporter(QObject *parent = nullptr);
    LoginStartupReporter(QObject *parent, const QByteArray &runtimeDirectory,
                         const QByteArray &instanceSignature);
    ~LoginStartupReporter() override;

    QQuickItem *surface() const { return surface_; }
    void setSurface(QQuickItem *surface);
    QString outputName() const { return outputName_; }
    void setOutputName(const QString &name);
    bool waitingForFrame() const { return bool(frameConnection_); }

signals:
    void surfaceChanged();
    void outputNameChanged();
    void contextChecked(bool available);
    void finished(bool delivered);

private:
    void observeSurface();
    void observeWindow();
    void queuedFrame(quint64 generation);
    void disconnectWindow();

    QPointer<QQuickItem> surface_;
    QPointer<QQuickWindow> window_;
    QString outputName_;
    QMetaObject::Connection surfaceWindowConnection_;
    QMetaObject::Connection surfaceDestroyedConnection_;
    QMetaObject::Connection frameConnection_;
    QMetaObject::Connection windowDestroyedConnection_;
    quint64 windowGeneration_ = 0;
    bool attempted_ = false;
    std::shared_ptr<LoginStartupContext> context_;
    QFutureWatcher<std::shared_ptr<LoginStartupContext>> discovery_;
    QFutureWatcher<bool> delivery_;
};

} // namespace HyprShelld
