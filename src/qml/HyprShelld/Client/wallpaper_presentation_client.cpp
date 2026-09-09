#include "wallpaper_presentation_client.h"
#include "wallpaper/transition_policy.h"
#include "config/wallpaper_config.h"
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusReply>
#include <QDBusServiceWatcher>
#include <QJsonObject>
#include <QRegularExpression>
#include <cmath>

namespace HyprShelld {
WallpaperPresentationClient::WallpaperPresentationClient(QObject *parent)
    : WallpaperPresentationClient(QDBusConnection::sessionBus(), parent) {}
WallpaperPresentationClient::WallpaperPresentationClient(QDBusConnection connection, QObject *parent, const QString &helper)
    : QObject(parent), connection_(std::move(connection)), images_(nullptr, helper) {
    deadline_.setSingleShot(true);
    retirement_.setSingleShot(true);
    connect(&deadline_, &QTimer::timeout, this, [this] {
        fail(request_.value("token").toString(), QStringLiteral("Wallpaper presentation timed out; the static renderer is retained."));
    });
    connect(&retirement_, &QTimer::timeout, this, [this] {
        const auto token = request_.value("token").toString();
        clear();
        emit Finished(token, true, {});
    });
    connect(&images_, &WallpaperTransitionImages::finished, this, [this](uint token, bool valid, const QString &message) {
        if (token != preparationToken_ || request_.isEmpty()) return;
        if (!valid) { fail(request_.value("token").toString(), message); return; }
        emit imagesChanged();
    });
    auto *watcher = new QDBusServiceWatcher(wallpaperCoordinatorService, connection_,
        QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
        [this](const QString &, const QString &, const QString &owner) {
            clear(); coordinatorOwner_ = owner;
        });
}
WallpaperPresentationClient::~WallpaperPresentationClient() {
    clear();
    if (started_) {
        connection_.unregisterObject(wallpaperPresentationPath);
        connection_.unregisterService(wallpaperPresentationService);
    }
}
bool WallpaperPresentationClient::start() {
    if (started_) return true;
    if (!connection_.interface()) return false;
    coordinatorOwner_ = connection_.interface()->serviceOwner(wallpaperCoordinatorService).value();
    if (!connection_.registerService(wallpaperPresentationService)) return false;
    if (!connection_.registerObject(wallpaperPresentationPath, this,
        QDBusConnection::ExportScriptableSlots | QDBusConnection::ExportScriptableSignals)) {
        connection_.unregisterService(wallpaperPresentationService); return false;
    }
    started_ = true; return true;
}
bool WallpaperPresentationClient::authorized() const {
    return started_ && calledFromDBus() && !coordinatorOwner_.isEmpty()
        && message().service() == coordinatorOwner_;
}
bool WallpaperPresentationClient::current(const QString &token) const {
    return !token.isEmpty() && token == request_.value("token").toString();
}
void WallpaperPresentationClient::clear() {
    deadline_.stop(); retirement_.stop();
    ++preparationToken_; images_.discard();
    ready_ = running_ = false;
    request_.clear(); emit requestChanged(); emit imagesChanged();
}
bool WallpaperPresentationClient::Prepare(const QString &json) {
    if (!authorized()) return false;
    const auto parsed = Components::parseStrictJsonObject(json.toUtf8(), {.maximumBytes = 32768, .maximumDepth = 2});
    if (!parsed) return false;
    const auto &object = *parsed.value;
    if (object.size() != 12 || !QRegularExpression("^[a-f0-9]{32}$").match(object.value("token").toString()).hasMatch()
        || !WallpaperSettings::isValidConnector(object.value("output").toString())) return false;
    for (const auto *field : {"oldPath", "newPath"})
        if (!WallpaperSettings::isValidPath(object.value(field).toString(), false)) return false;
    for (const auto *field : {"oldFit", "newFit"})
        if (!QStringList{"cover", "contain", "tile"}.contains(object.value(field).toString())) return false;
    if (!QStringList{"crossfade", "slide", "wipe", "zoom", "circle"}.contains(object.value("effect").toString())
        || !QStringList{"left", "right", "up", "down"}.contains(object.value("direction").toString())
        || !object.value("durationMs").isDouble() || object.value("durationMs").toDouble() != object.value("durationMs").toInt()
        || object.value("durationMs").toInt() < 100 || object.value("durationMs").toInt() > 2000) return false;
    for (const auto *field : {"width", "height"})
        if (!object.value(field).isDouble() || object.value(field).toDouble() != object.value(field).toInt()
            || object.value(field).toInt() < 1 || object.value(field).toInt() > 32768) return false;
    if (!object.value("scale").isDouble() || !std::isfinite(object.value("scale").toDouble())
        || object.value("scale").toDouble() < 0.1 || object.value("scale").toDouble() > 10) return false;
    clear(); request_ = object.toVariantMap(); deadline_.start(15000); emit requestChanged(); return true;
}
void WallpaperPresentationClient::prepareImages(const QString &token, int width, int height, double scale) {
    if (!current(token) || ready_ || running_) return;
    if (width != request_.value("width").toInt() || height != request_.value("height").toInt()
        || scale != request_.value("scale").toDouble()) {
        fail(token, QStringLiteral("The presentation geometry no longer matches the native output.")); return;
    }
    preparationToken_ = images_.prepare(request_.value("oldPath").toString(), request_.value("oldFit").toString(),
        request_.value("newPath").toString(), request_.value("newFit").toString(), QSize(width, height), scale);
}
void WallpaperPresentationClient::prepared(const QString &token) {
    if (!current(token) || ready_ || images_.oldImage().isEmpty() || images_.newImage().isEmpty()) return;
    if (!images_.sourcesCurrent()) { fail(token, QStringLiteral("Wallpaper sources changed during preparation.")); return; }
    ready_ = true; deadline_.start(6500); emit Ready(token, true, {});
}
bool WallpaperPresentationClient::Begin(const QString &token) {
    if (!authorized() || !current(token) || !ready_ || running_) return false;
    if (!images_.sourcesCurrent()) { fail(token, QStringLiteral("Wallpaper sources changed before animation.")); return false; }
    running_ = true; deadline_.start(5000); emit beginRequested(token); return true;
}
void WallpaperPresentationClient::completed(const QString &token) {
    if (!current(token) || !running_ || retirement_.isActive()) return;
    // Practical settling allowance, NOT a hyprpaper presentation receipt.
    // No animation/frame polling runs during this static endpoint hold.
    retirement_.start(500);
}
void WallpaperPresentationClient::fail(const QString &token, const QString &reason) {
    if (!current(token)) return;
    const bool hadReady = ready_;
    clear();
    if (hadReady) emit Finished(token, false, reason.left(4096));
    else emit Ready(token, false, reason.left(4096));
}
void WallpaperPresentationClient::Cancel(const QString &token) {
    if (authorized() && current(token)) clear();
}
}
