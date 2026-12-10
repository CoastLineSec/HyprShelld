#pragma once

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace SharedCalendarFixture {

inline const QString accountId = QStringLiteral("be13cfcf-1d50-49f9-ae5b-9b1bfbc946ad");
inline QJsonObject account() {
    return {{"id", accountId}, {"provider", "nextcloud"}, {"server", "https://cloud.example.test"},
        {"identity", "user-123"}, {"displayName", "Example User"}, {"status", "saved"},
        {"lastChecked", "2026-09-15T16:30:00.000Z"}, {"busy", false}, {"removalPending", false}};
}
inline QString snapshot(QJsonArray accounts = {account()}, bool busy = false) {
    return QString::fromUtf8(QJsonDocument(QJsonObject{{"version", 1}, {"storeState", "ready"},
        {"errorCode", ""}, {"accounts", accounts}, {"busy", busy}}).toJson(QJsonDocument::Compact));
}
inline QJsonObject calendarAccount(const QString &provider = "icloud") {
    auto row = account();
    const QString server = provider == "icloud" ? "https://caldav.icloud.com"
        : provider == "yahoo" ? "https://caldav.calendar.yahoo.com"
        : provider == "fastmail" ? "https://caldav.fastmail.com" : "https://dav.example.test";
    const QString origin = provider == "icloud" ? "https://p12-caldav.icloud.com" : server;
    row.insert("provider", provider); row.insert("server", server);
    row.insert("identity", origin + "/principal/user/"); row.insert("calendarOnly", true);
    row.insert("calendarStatus", "saved");
    row.insert("calendar", QJsonObject{{"server", server}, {"principal", origin + "/principal/user/"},
        {"home", origin + "/home/user/"}, {"lastChecked", "2026-09-20T12:00:00.000Z"},
        {"calendars", QJsonArray{QJsonObject{{"url", origin + "/home/user/personal/"}, {"displayName", "Personal"}, {"password", "PRIVATE_SENTINEL"}}}},
        {"credentialGeneration", "PRIVATE_SENTINEL"}});
    return row;
}
inline QString calendarSnapshot(QJsonArray accounts = {calendarAccount()}) {
    auto object = QJsonDocument::fromJson(snapshot(accounts).toUtf8()).object();
    object.insert("caldavAvailable", true);
    return QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact));
}
inline QJsonObject sharedSource() {
    return {{"sourceUid", "46f1b1cf-26d8-49a4-a06b-dddc9e85d3bb"}, {"accountId", accountId},
        {"accountName", "Example User"}, {"displayName", "Personal"}, {"provider", "icloud"},
        {"url", "https://p12-caldav.icloud.com/home/user/personal/"}, {"loginName", "person@example.test"},
        {"syncState", "active:98b4dc5a-fd48-493e-b756-31a6d92cbd87"}, {"retained", false},
        {"status", "active"}, {"errorCode", ""}, {"password", "PRIVATE_SENTINEL"}};
}
inline QJsonObject sharedSnapshot() {
    auto row = calendarAccount();
    row.insert("calendarSharing", QJsonObject{{"enabled", true}, {"status", "active"}, {"errorCode", ""},
        {"credentialGeneration", "PRIVATE_SENTINEL"}});
    auto object = QJsonDocument::fromJson(calendarSnapshot({row}).toUtf8()).object();
    object.insert("calendarSharingAvailable", true);
    object.insert("calendarSources", QJsonArray{sharedSource()});
    return object;
}

} // namespace SharedCalendarFixture
