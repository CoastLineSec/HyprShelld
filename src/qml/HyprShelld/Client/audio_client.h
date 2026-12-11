#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusServiceWatcher>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class QDBusPendingCallWatcher;

namespace HyprShelld {

class AudioClient final : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(bool available READ available NOTIFY stateChanged FINAL)
    Q_PROPERTY(uint volume READ volume NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool muted READ muted NOTIFY stateChanged FINAL)
    Q_PROPERTY(QVariantList outputs READ outputs NOTIFY outputsChanged FINAL)
    Q_PROPERTY(QString selectedOutput READ selectedOutput NOTIFY selectedOutputChanged FINAL)
    Q_PROPERTY(bool outputPending READ outputPending NOTIFY outputStatusChanged FINAL)
    Q_PROPERTY(QString outputError READ outputError NOTIFY outputStatusChanged FINAL)

public:
    explicit AudioClient(QObject *parent = nullptr);

    bool available() const { return available_; }
    uint volume() const { return volume_; }
    bool muted() const { return muted_; }
    QVariantList outputs() const { return outputs_; }
    QString selectedOutput() const { return selectedOutput_; }
    bool outputPending() const { return !requestedOutput_.isEmpty(); }
    QString outputError() const;

    Q_INVOKABLE bool setVolume(int percent);
    Q_INVOKABLE bool adjustVolume(int delta);
    Q_INVOKABLE bool setMuted(bool muted);
    Q_INVOKABLE bool toggleMute();
    Q_INVOKABLE bool selectOutput(const QString &token);
    Q_INVOKABLE void refreshOutputs();

signals:
    void stateChanged();
    void outputsChanged();
    void selectedOutputChanged();
    void outputStatusChanged();
    void feedbackRequested();
    void feedbackCancelled();

private slots:
    void receiveState(const QDBusMessage &message);
    void receiveOutputsChanged(const QDBusMessage &message);

private:
    enum class OutputFailure { None, Refresh, Selection };

    void changeOwner(const QString &owner);
    void fetchState();
    void publish(bool available, uint volume, bool muted, bool feedback);
    bool send(const QString &method, const QVariantList &arguments);
    void fetchOutputs();
    void publishOutputs(QVariantList outputs, const QString &selected);
    void finishSelection(OutputFailure failure);

    QDBusConnection bus_ = QDBusConnection::sessionBus();
    QDBusServiceWatcher watcher_;
    QTimer retry_;
    QString owner_;
    quint64 observation_ = 0;
    bool available_ = false;
    uint volume_ = 0;
    bool muted_ = false;

    QVariantList outputs_;
    QString selectedOutput_;
    QString requestedOutput_;
    OutputFailure outputFailure_ = OutputFailure::None;
    QTimer selectionTimeout_;
    QDBusPendingCallWatcher *outputRead_ = nullptr;
    QDBusPendingCallWatcher *outputWrite_ = nullptr;
    bool outputDirty_ = false;
};

} // namespace HyprShelld
