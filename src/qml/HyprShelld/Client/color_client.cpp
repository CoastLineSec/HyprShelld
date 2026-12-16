#include "color_client.h"

#include "color/color_core.h"
#include "config/color_config.h"
#include <QClipboard>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QRegularExpression>

namespace HyprShelld {
namespace {
const QString name = QStringLiteral("org.hyprshelld.Color1");
const QString path = QStringLiteral("/org/hyprshelld/Color1");
QDBusMessage request(const QString &owner, const QString &method, const QVariantList &args = {}) {
    auto message = QDBusMessage::createMethodCall(owner.isEmpty() ? name : owner, path, name, method);
    message.setArguments(args);
    return message;
}
QVariantMap project(const Colors::PalettePair &pair) {
    return {{"light", Colors::paletteToQtJson(pair.light).toVariantMap()},
            {"dark", Colors::paletteToQtJson(pair.dark).toVariantMap()}};
}
}

ColorClient::ColorClient(QObject *parent) : ColorClient(QDBusConnection::sessionBus(), parent) {}
ColorClient::ColorClient(QDBusConnection connection, QObject *parent)
    : QObject(parent), connection_(std::move(connection)), palettes_(project(Colors::defaults())) {
    auto *watcher = new QDBusServiceWatcher(name, connection_, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
        [this](const QString &, const QString &, const QString &owner) {
            ++observation_;
            cancelPreview();
            owner_ = owner;
            generationEstablished_ = false;
            available_ = false;
            status_ = QStringLiteral("unavailable");
            error_ = QStringLiteral("The color service is unavailable; keeping the last palette.");
            emit changed();
            if (!owner.isEmpty()) refresh();
        });
    connection_.connect(name, path, name, QStringLiteral("SnapshotChanged"), this, SLOT(snapshotChanged(QString,QDBusMessage)));
    connection_.connect(name, path, name, QStringLiteral("PreviewReady"), this, SLOT(previewReady(QString,QString,QDBusMessage)));
    refresh();
}

QVariantMap ColorClient::parseSnapshot(const QString &json) {
    const auto parsed = ColorSettings::parseObject(json, 512 * 1024);
    if (!parsed || parsed->value("schemaVersion").toInt() != 1
        || parsed->value("algorithmVersion").toInt() != Colors::AlgorithmVersion
        || !QRegularExpression(QStringLiteral("\\A(0|[1-9][0-9]{0,19})\\z")).match(parsed->value("generation").toString()).hasMatch()
        || !QStringList{"ready", "updating", "degraded", "unavailable"}.contains(parsed->value("status").toString())
        || !parsed->value("error").isString() || !parsed->value("sources").isObject()) return {};
    const auto pair = Colors::pairFromObject(parsed->value("palettes").toObject());
    if (!pair) return {};
    const auto status = parsed->value("status").toString();
    QStringList warnings = Colors::contrastWarnings(pair->light);
    warnings.append(Colors::contrastWarnings(pair->dark));
    return {{"valid", status == "ready"}, {"status", status}, {"error", parsed->value("error").toString()},
        {"palettes", project(*pair)}, {"sources", parsed->value("sources").toObject().toVariantMap()}, {"warnings", warnings}};
}

bool ColorClient::acceptSnapshot(const QString &json) {
    const auto value = parseSnapshot(json);
    if (value.isEmpty()) return false;
    bool generationValid = false;
    const auto generation = QJsonDocument::fromJson(json.toUtf8()).object().value("generation").toString().toULongLong(&generationValid);
    if (!generationValid || (generationEstablished_ && generation < paletteGeneration_)) return false;
    generationEstablished_ = true;
    paletteGeneration_ = generation;
    available_ = true;
    status_ = value.value("status").toString();
    error_ = value.value("error").toString();
    // A late subscriber can use the service's retained pair. A restarted
    // service initially publishes defaults, so keep an existing pair until ready.
    if (!hasSavedPalette_ || status_ == "ready") {
        palettes_ = value.value("palettes").toMap();
        sources_ = value.value("sources").toMap();
        hasSavedPalette_ = true;
    }
    // The caller binds the accepted sender before notifying consumers, which
    // may synchronously request a preview on first availability.
    return true;
}

void ColorClient::refresh() {
    const auto serial = ++observation_;
    auto *pending = new QDBusPendingCallWatcher(connection_.asyncCall(request(owner_, QStringLiteral("GetSnapshot")), 3000), this);
    connect(pending, &QDBusPendingCallWatcher::finished, this, [this, serial](QDBusPendingCallWatcher *call) {
        const QDBusPendingReply<QString> reply = *call;
        call->deleteLater();
        if (serial != observation_) return;
        if (reply.isError() || !acceptSnapshot(reply.value())) {
            available_ = false; status_ = QStringLiteral("unavailable");
            error_ = QStringLiteral("The color service could not be read; keeping the last palette.");
            emit changed(); return;
        }
        owner_ = reply.reply().service();
        if (status_ == "unavailable") cancelPreview();
        emit changed();
    });
}

void ColorClient::snapshotChanged(const QString &json, const QDBusMessage &message) {
    if (!owner_.isEmpty() && message.service() != owner_) return;
    ++observation_;
    if (!acceptSnapshot(json)) { available_ = false; status_ = QStringLiteral("unavailable"); error_ = QStringLiteral("The color service returned incompatible colors."); emit changed(); }
    else {
        owner_ = message.service();
        if (status_ == "unavailable") cancelPreview();
        emit changed();
    }
}

void ColorClient::cancelRemote(const QString &owner, const QString &id) {
    if (owner.isEmpty() || id.isEmpty()) return;
    auto call = request(owner, QStringLiteral("Cancel"), {id}); call.setAutoStartService(false);
    connection_.asyncCall(call, 3000);
}

void ColorClient::cancelPreview() {
    ++previewSerial_;
    cancelRemote(owner_, previewId_);
    previewId_.clear(); earlyPreviews_.clear(); previewBusy_ = false; previewResult_.clear();
    emit previewChanged();
}

void ColorClient::requestPreview(const QVariantMap &settings) {
    cancelPreview();
    QString error;
    const auto config = colorConfigFromJson(QString::fromUtf8(QJsonDocument::fromVariant(settings).toJson(QJsonDocument::Compact)), error);
    if (!config || !available_) {
        previewResult_ = {{"valid", false}, {"error", config ? QStringLiteral("The color service is unavailable.") : error}};
        emit previewChanged(); return;
    }
    const auto serial = previewSerial_;
    const auto owner = owner_;
    previewBusy_ = true; emit previewChanged();
    auto *pending = new QDBusPendingCallWatcher(connection_.asyncCall(request(owner, QStringLiteral("Preview"), {colorConfigToJson(*config)}), 3000), this);
    connect(pending, &QDBusPendingCallWatcher::finished, this, [this, serial, owner](QDBusPendingCallWatcher *call) {
        const QDBusPendingReply<QString> reply = *call;
        call->deleteLater();
        if (serial != previewSerial_ || owner != owner_) { if (!reply.isError()) cancelRemote(owner, reply.value()); return; }
        if (reply.isError() || reply.value().isEmpty()) {
            previewBusy_ = false;
            previewResult_ = {{"valid", false}, {"error", QStringLiteral("Color preview could not start. Retry when the service is ready.")}};
            emit previewChanged(); return;
        }
        previewId_ = reply.value();
        if (earlyPreviews_.contains(previewId_)) acceptPreview(earlyPreviews_.take(previewId_));
        earlyPreviews_.clear();
    });
}

void ColorClient::previewReady(const QString &id, const QString &json, const QDBusMessage &message) {
    if (!previewBusy_ || message.service() != owner_ || json.size() > 512 * 1024) return;
    if (previewId_.isEmpty()) { if (earlyPreviews_.size() < 8) earlyPreviews_.insert(id, json); return; }
    if (id == previewId_) acceptPreview(json);
}

void ColorClient::acceptPreview(const QString &json) {
    previewResult_ = parseSnapshot(json);
    if (previewResult_.isEmpty()) previewResult_ = {{"valid", false}, {"error", QStringLiteral("The color preview returned incompatible data.")}};
    previewBusy_ = false; previewId_.clear(); emit previewChanged();
}

void ColorClient::retry() {
    if (!available_) { refresh(); return; }
    connection_.asyncCall(request(owner_, QStringLiteral("RetrySavedSource")), 3000);
}

bool ColorClient::copyText(const QString &text) {
    if (text.isEmpty() || text.size() > 512 || !qobject_cast<QGuiApplication *>(QCoreApplication::instance())) return false;
    auto *clipboard = QGuiApplication::clipboard();
    if (!clipboard) return false;
    clipboard->setText(text);
    return true;
}

QString ColorClient::localFilePath(const QUrl &url) const {
    const auto path = url.toLocalFile();
    return url.isLocalFile() && url.host().isEmpty() && WallpaperSettings::isValidPath(path, false) ? path : QString{};
}

} // namespace HyprShelld
