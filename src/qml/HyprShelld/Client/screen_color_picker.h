#pragma once

#include <QColor>
#include <QObject>
#include <QProcess>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {

class ScreenColorPicker : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY changed)
public:
    explicit ScreenColorPicker(QObject *parent = nullptr);
    ScreenColorPicker(QObject *parent, const QString &executable, int timeoutMilliseconds);
    ~ScreenColorPicker() override;

    bool busy() const { return process_.state() != QProcess::NotRunning; }
    QString errorMessage() const { return errorMessage_; }
    Q_INVOKABLE bool start();
    Q_INVOKABLE void cancel();

signals:
    void changed();
    void picked(const QColor &color);
    void cancelled();
    void failed(const QString &message);

private:
    enum class StopReason { None, Cancelled, Timeout, ExcessOutput };
    void drain();
    void finish(int exitCode, QProcess::ExitStatus status);
    void fail(const QString &message);

    QProcess process_;
    QTimer deadline_;
    QString executable_;
    QString errorMessage_;
    QByteArray output_;
    qsizetype errorBytes_ = 0;
    StopReason stopReason_ = StopReason::None;
    bool completed_ = true;
};

} // namespace HyprShelld
