#pragma once

#include <QDate>
#include <QDateTime>
#include <QObject>
#include <QThread>
#include <QTimer>
#include <QVariantList>

#include <functional>
#include <memory>

namespace HyprShelld {

class CalendarController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool ready READ ready NOTIFY readyChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY errorMessageChanged)
    Q_PROPERTY(QString notice READ notice NOTIFY noticeChanged)
    Q_PROPERTY(QVariantList events READ events NOTIFY eventsChanged)
    Q_PROPERTY(QVariantList calendars READ calendars NOTIFY calendarsChanged)
    Q_PROPERTY(QStringList timeZones READ timeZones CONSTANT)
    Q_PROPERTY(QString systemTimeZone READ systemTimeZone CONSTANT)
public:
    explicit CalendarController(QObject *parent = nullptr);
    ~CalendarController() override;
    bool ready() const { return m_ready; }
    bool busy() const { return m_busy; }
    QString errorMessage() const { return m_error; }
    QString notice() const { return m_notice; }
    QVariantList events() const { return m_events; }
    QVariantList calendars() const { return m_calendars; }
    QStringList timeZones() const;
    QString systemTimeZone() const;

    Q_INVOKABLE void initialize();
    Q_INVOKABLE void refreshRange(QDate start, QDate exclusiveEnd);
    Q_INVOKABLE void reviewMailEvent(const QVariantMap &draft);
    Q_INVOKABLE void saveEvent(const QVariantMap &draft);
    Q_INVOKABLE void deleteEvent(const QString &uid, const QString &expectedRevision);
    Q_INVOKABLE void deleteEvent(const QString &sourceId, const QString &uid, const QString &expectedRevision);
    Q_INVOKABLE void deleteEvent(const QVariantMap &event);
    Q_INVOKABLE QVariantMap draftForTimes(const QVariantMap &event, QDateTime start, QDateTime end) const;
    Q_INVOKABLE void clearError();
    Q_INVOKABLE void viewOriginalEmail(const QString &uid);
    void mailLinkError(const QString &error) { setError(error); }
    void setMutationsAllowed(bool allowed);
    // Synchronous entry point for the private agenda helper. The callback
    // verifies current desktop and component authority immediately before a write.
    static QString applyLocalAgendaAction(const QVariantMap &action, const std::function<bool()> &authorized);
    // The application supplies only the Accounts client's validated, nonsecret
    // snapshot. Neither account credentials nor source selection come from QML.
    void setAccountSources(const QVariantList &sources);
    void setAccountSourcesAvailable(bool available);

signals:
    void originalEmailRequested(const QString &key);
    void readyChanged();
    void busyChanged();
    void errorMessageChanged();
    void noticeChanged();
    void eventsChanged();
    void calendarsChanged();
    // A failed lookup emits two empty maps, with the reason in errorMessage.
    void mailEventReviewed(const QVariantMap &draft, const QVariantMap &existing);
    void mailChangeCommitted(const QVariantMap &event, bool removed);
    void eventSaved(const QString &uid);
    void eventDeleted(const QString &uid);

private:
    struct Request;
    struct Result;
    struct Cancellation;
    struct WorkerState;
    void submit(int operation, const QVariantMap &draft = {});
    void complete(const Result &result);
    void setError(const QString &message);
    void setNotice(const QString &message);
    void invalidateAccountRows();
    bool writableSource(const QString &sourceId) const;
    static Result execute(const Request &request, Cancellation *cancellation, WorkerState *state);

    QThread m_thread;
    QObject *m_worker = nullptr;
    WorkerState *m_workerState = nullptr;
    std::shared_ptr<Cancellation> m_cancellation;
    QTimer m_deadline;
    QTimer m_refresh;
    QDate m_start;
    QDate m_end;
    QVariantList m_events;
    QVariantList m_calendars;
    QVariantList m_accountSources;
    QString m_error;
    QString m_notice;
    quint64 m_sourcesGeneration = 0;
    bool m_accountSourcesAvailable = false;
    bool m_initialized = false;
    bool m_ready = false;
    bool m_busy = false;
    bool m_refreshPending = false;
    bool m_mutationsAllowed = true;
    bool m_mutationError = false;
};

}
