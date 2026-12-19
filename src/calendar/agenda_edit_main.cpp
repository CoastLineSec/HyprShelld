#include "calendar_controller.h"
#include "application/calendar_app_preference.h"
#include "application/first_party_application_gate.h"
#include "application/mail_calendar_preferences.h"

#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>

#include <array>
#include <cstdio>

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    if (argc != 1) return 2;

    // Event titles stay off the process command line. Read one bounded record.
    std::array<char, 16385> input{};
    const auto length = std::fread(input.data(), 1, input.size(), stdin);
    if (length == input.size() || std::ferror(stdin)) return 2;
    const auto request = QJsonDocument::fromJson(QByteArray::fromRawData(input.data(), qsizetype(length)));
    if (!request.isObject()) return 2;

    const auto action = request.object().toVariantMap();
    const bool automatic = action.value(QStringLiteral("action")).toString() == QStringLiteral("addMail");
    const auto error = HyprShelld::CalendarController::applyLocalAgendaAction(action, [automatic] {
        const auto availability = HyprShelld::readCalendardAvailability(QDBusConnection::sessionBus());
        return availability.available && availability.enabled && HyprShelld::calendardIsDefault()
            && (!automatic || HyprShelld::automaticMailCalendarAllowed());
    });
    const auto response = QJsonDocument(QJsonObject{{"ok", error.isEmpty()}, {"error", error}}).toJson(QJsonDocument::Compact);
    return std::puts(response.constData()) == EOF ? 1 : 0;
}
