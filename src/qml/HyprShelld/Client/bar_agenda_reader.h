#pragma once

#include <QJsonObject>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class QProcess;

namespace HyprShelld {

class BarAgendaReader : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QStringList query READ query WRITE setQuery NOTIFY queryChanged FINAL)
    Q_PROPERTY(bool nativeDefault READ nativeDefault WRITE setNativeDefault NOTIFY nativeDefaultChanged FINAL)
    Q_PROPERTY(bool writable READ writable NOTIFY resultChanged FINAL)
    Q_PROPERTY(bool mutationBusy READ mutationBusy NOTIFY mutationChanged FINAL)
    Q_PROPERTY(QString mutationError READ mutationError NOTIFY mutationChanged FINAL)
    Q_PROPERTY(QString status READ status NOTIFY resultChanged FINAL)
    Q_PROPERTY(QStringList occupiedDays READ occupiedDays NOTIFY resultChanged FINAL)
    Q_PROPERTY(QVariantList events READ events NOTIFY resultChanged FINAL)

public:
    explicit BarAgendaReader(QObject *parent = nullptr);
    ~BarAgendaReader() override;

    QStringList query() const { return query_; }
    void setQuery(const QStringList &query);
    bool nativeDefault() const { return nativeDefault_; }
    void setNativeDefault(bool enabled);
    bool writable() const { return writable_; }
    bool mutationBusy() const { return mutationBusy_; }
    QString mutationError() const { return mutationError_; }
    Q_INVOKABLE void clearMutationError();
    Q_INVOKABLE void addEvent(const QString &day, const QString &title, bool allDay,
                              const QString &startTime, const QString &endTime);
    Q_INVOKABLE void deleteEvent(const QString &day, const QVariantMap &event, const QString &scope);
    Q_INVOKABLE void refresh();
    QString status() const { return status_; }
    QStringList occupiedDays() const { return occupiedDays_; }
    QVariantList events() const { return events_; }

signals:
    void queryChanged();
    void nativeDefaultChanged();
    void mutationChanged();
    void mutationSucceeded();
    void resultChanged();

private:
    friend class BarAgendaReaderTest;
    void start();
    void cancel();
    void finish(const QString &status, QStringList days = {}, QVariantList events = {}, bool writable = false);
    bool canEditDay(const QString &day) const;
    void submit(QJsonObject request);
    void resetEditContext();

    QString program_;
    QString editProgram_;
    bool nativeDefault_ = false;
    bool writable_ = false;
    bool mutationBusy_ = false;
    QString mutationError_;
    quint64 generation_ = 0;
    QJsonObject pendingDraft_;
    QString requestId_;
    QStringList query_;
    QString status_ = QStringLiteral("idle");
    QStringList occupiedDays_;
    QVariantList events_;
    QByteArray output_;
    QProcess *process_ = nullptr;
    QTimer debounce_;
    QTimer deadline_;
};

} // namespace HyprShelld
