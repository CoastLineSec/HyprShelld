#include "application_lifecycle.h"
#include "application/session_bus_peer.h"
#include "application/mail_event_history.h"
#include <QDBusConnectionInterface>
#include <QDBusReply>
#include <QFutureWatcher>
#include <QtConcurrentRun>
#include "application_preferences.h"
#include "accounts_handoff.h"
#include "calendar/calendar_controller.h"
#include "qml/HyprShelld/Client/accounts_client.h"
#include <QCoreApplication>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QTextStream>

namespace {
QString showOriginalMail(const QDBusConnection &bus, const QString &key)
{
    using namespace HyprShelld;
    QString error;
    if (!launchFirstPartyApplication(FirstPartyApplication::Emaild, bus, error))
        return error;
    QDeadlineTimer deadline(6000);
    QString owner;
    while (bus.interface() && !deadline.hasExpired()) {
        owner = bus.interface()->serviceOwner(QString::fromLatin1(emaildBus)).value();
        if (!owner.isEmpty())
            break;
        QThread::msleep(60);
    }
    if (!isSessionBusPeer(bus, owner, firstPartyApplicationDescriptor(FirstPartyApplication::Emaild).systemdUnit,
                          HYPRSHELLD_EMAIL_PATH))
        return QObject::tr("Could not verify Emaild. Check that it is enabled.");
    auto call = QDBusMessage::createMethodCall(owner, QStringLiteral("/org/hyprshelld/EmailApp1/Launcher"),
        QStringLiteral("org.hyprshelld.Email.Launcher"), QStringLiteral("OpenCalendarMail"));
    call.setAutoStartService(false);
    call << key;
    const QDBusReply<bool> reply = bus.call(call, QDBus::Block, 12000);
    return reply.isValid() && reply.value() ? QString{}
        : QObject::tr("Cannot open the original email. Check account access and finish any open draft.");
}
}

int main(int argc, char **argv)
{
    // The user-facing executable follows the same fixed coordinator/systemd
    // launch path as its desktop entry. --run-service is still enablement-gated.
    const bool run = argc == 2 && QByteArray(argv[1]) == "--run-service";
    if (!run) {
        QCoreApplication app(argc, argv);
        if (argc == 2 && QByteArray(argv[1]) == "--help") {
            QTextStream(stdout) << "Calendard — HyprShelld calendar\nUsage: hyprshelld-calendard [--open-date YYYY-MM-DD]\n";
            return 0;
        }
        const bool openDate = argc == 3 && QByteArray(argv[1]) == "--open-date";
        if (argc != 1 && !openDate) { QTextStream(stderr) << "Unknown Calendard argument.\n"; return 2; }
        const auto date = openDate ? QString::fromLocal8Bit(argv[2]) : QString{};
        if (openDate && !HyprShelld::isCalendardDate(date)) {
            QTextStream(stderr) << "Expected a date in YYYY-MM-DD format between 1900 and 9999.\n";
            return 2;
        }
        QString error;
        const auto bus = QDBusConnection::sessionBus();
        if (openDate ? HyprShelld::launchCalendardDate(bus, date, error) : HyprShelld::launchCalendard(bus, error))
            return 0;
        QTextStream(stderr) << error << Qt::endl;
        return 1;
    }
    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("io.github.CoastLineSec.HyprShelld.Calendard"));
    app.setApplicationDisplayName(QStringLiteral("Calendard"));
    app.setDesktopFileName(QStringLiteral("io.github.CoastLineSec.HyprShelld.Calendard"));
    app.setOrganizationName(QStringLiteral("CoastLineSec"));
    QQuickStyle::setStyle(QStringLiteral("Basic"));
    auto connection = QDBusConnection::sessionBus();
    if (!connection.isConnected()) return 1;
    HyprShelld::ApplicationAvailabilityObserver availability(connection);
    HyprShelld::CalendarController calendar;
    HyprShelld::AccountsClient accounts;
    HyprShelld::CalendarAccountsHandoff accountHandoff(&accounts, &calendar);
    calendar.setMutationsAllowed(false);
    QObject::connect(&calendar, &HyprShelld::CalendarController::mailChangeCommitted, &calendar,
        [&calendar](const QVariantMap &proposal, bool removed) {
            if (!HyprShelld::recordMailEvent(proposal, removed))
                calendar.mailLinkError(QObject::tr("The calendar changed, but the local email link could not be updated."));
        });
    auto *opening = new QFutureWatcher<QString>(&calendar);
    QObject::connect(opening, &QFutureWatcher<QString>::finished, &calendar, [opening, &calendar] {
        if (!opening->result().isEmpty())
            calendar.mailLinkError(opening->result());
    });
    QObject::connect(&calendar, &HyprShelld::CalendarController::originalEmailRequested, &calendar,
        [connection, opening](const QString &key) {
            if (!opening->isRunning())
                opening->setFuture(QtConcurrent::run(showOriginalMail, connection, key));
        });
    HyprShelld::CalendarApplicationPreferences preferences(&availability);
    HyprShelld::CalendarApplicationLifecycle lifecycle(&availability);
    lifecycle.setBusyProbe([&] { return calendar.busy() || preferences.busy(); });
    QObject::connect(&calendar, &HyprShelld::CalendarController::busyChanged,
        &lifecycle, &HyprShelld::CalendarApplicationLifecycle::reconcileWindow, Qt::QueuedConnection);
    QObject::connect(&preferences, &HyprShelld::CalendarApplicationPreferences::changed,
        &lifecycle, &HyprShelld::CalendarApplicationLifecycle::reconcileWindow, Qt::QueuedConnection);
    if (!connection.registerObject(QString::fromLatin1(HyprShelld::calendardPath), &lifecycle,
            QDBusConnection::ExportAllSlots)
        || !connection.registerService(QString::fromLatin1(HyprShelld::calendardBus))) {
        QString error;
        return HyprShelld::launchCalendard(connection, error) ? 0 : 1;
    }
    QQmlApplicationEngine engine;
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    bool loaded = false;
    QObject::connect(&availability, &HyprShelld::ApplicationAvailabilityObserver::changed, &app, [&] {
        calendar.setMutationsAllowed(availability.state().available && availability.state().enabled);
        if (loaded || !availability.state().available) return;
        if (!availability.state().enabled) {
            QTextStream(stderr) << availability.state().error << Qt::endl; app.exit(1); return;
        }
        loaded = true;
        engine.setInitialProperties({{QStringLiteral("calendar"), QVariant::fromValue(&calendar)},
            {QStringLiteral("preferences"), QVariant::fromValue(&preferences)}});
        engine.loadFromModule("HyprShelld.Calendard", "Main");
        if (engine.rootObjects().isEmpty()) { app.exit(1); return; }
        lifecycle.setWindow(engine.rootObjects().first());
        accounts.setActive(true);
        calendar.initialize();
    });
    QTimer::singleShot(15000, &app, [&] {
        if (!loaded) { QTextStream(stderr) << availability.state().error << Qt::endl; app.exit(1); }
    });
    availability.start();
    return app.exec();
}
