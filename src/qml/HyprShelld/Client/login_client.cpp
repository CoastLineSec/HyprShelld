#include "login_client.h"
#include "component/strict_json.h"
#include "login/profile.h"

#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusReply>
#include <QDBusServiceWatcher>
#include <QDateTime>
#include <QJsonObject>
#include <QJsonDocument>
#include <QUrl>

namespace HyprShelld {
namespace {
const QString loginService = QStringLiteral("org.hyprshelld.Login1");
const QString loginPath = QStringLiteral("/org/hyprshelld/Login1");
const QString configService = QStringLiteral("org.hyprshelld.Config1");
const QString publicationPath = QStringLiteral("/org/hyprshelld/Config1/Login");
const QString publicationInterface = QStringLiteral("org.hyprshelld.LoginPublication1");

bool decimal(const QString &text)
{
    if (text.isEmpty() || text.size() > 20 || (text.size() > 1 && text.front() == u'0')) return false;
    for (const auto ch : text) if (ch < u'0' || ch > u'9') return false;
    bool ok = false;
    text.toULongLong(&ok);
    return ok;
}
bool plain(const QString &text, qsizetype maximum)
{
    if (text.size() > maximum) return false;
    for (const auto ch : text) if (!ch.isPrint()) return false;
    return true;
}
QString operationError(const QDBusMessage &reply)
{
    if (reply.errorName().endsWith(QStringLiteral(".Denied")))
        return LoginClient::tr("Administrator authorization was declined or is unavailable. No action was retried.");
    if (reply.errorName().endsWith(QStringLiteral(".Conflict")))
        return LoginClient::tr("Login settings changed. Review the current state before trying again.");
    if (reply.errorName().endsWith(QStringLiteral(".Busy")))
        return LoginClient::tr("Another login change is being processed. Wait for its status to settle, then try again.");
    if (reply.errorName().endsWith(QStringLiteral(".InvalidArgument")))
        return LoginClient::tr("The login request was rejected. Refresh the current settings before trying again.");
    return LoginClient::tr("The login change could not be confirmed. Refresh its status before trying again; it was not retried automatically.");
}
}

LoginClient::LoginClient(QObject *parent)
    : LoginClient(QDBusConnection::systemBus(), QDBusConnection::sessionBus(), parent) {}

LoginClient::LoginClient(QDBusConnection system, QDBusConnection session, QObject *parent)
    : QObject(parent), system_(std::move(system)), session_(std::move(session))
{
    timer_.setInterval(3000);
    connect(&timer_, &QTimer::timeout, this, &LoginClient::refresh);
    auto *systemWatcher = new QDBusServiceWatcher(loginService, system_, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(systemWatcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
        [this](const QString &, const QString &, const QString &) {
            ++generation_;
            ++inspection_;
            inspecting_ = false;
            if (pending_ && !publicationRequest_) {
                ++requestSerial_;
                pending_ = false;
                error_ = tr("The login service changed during the request. Check the current state before trying again.");
                emit operationFinished(false);
            }
            unavailable();
            if (active_) refresh();
        });
    auto *configWatcher = new QDBusServiceWatcher(configService, session_, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(configWatcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
        [this](const QString &, const QString &, const QString &) {
            ++publicationGeneration_;
            ++publicationInspection_;
            inspectingPublication_ = false;
            publicationStatus_ = QStringLiteral("unavailable");
            publicationRevision_.clear();
            publicationError_.clear();
            if (pending_ && publicationRequest_) {
                ++requestSerial_;
                pending_ = false;
                error_ = tr("The appearance publisher changed during the request. Check publication status before trying again.");
                emit operationFinished(false);
            }
            emit changed();
            if (active_) refreshPublication();
        });
    system_.connect(loginService, loginPath, loginService, QStringLiteral("Changed"), this, SLOT(systemChanged(QString)));
    session_.connect(configService, publicationPath, publicationInterface, QStringLiteral("SnapshotChanged"), this, SLOT(publicationChanged(QString)));
}

void LoginClient::setActive(bool value)
{
    if (active_ == value) return;
    active_ = value;
    if (value) { timer_.start(); refresh(); }
    else timer_.stop();
    emit changed();
}

void LoginClient::unavailable()
{
    available_ = false;
    snapshot_.clear();
    appearance_.clear();
    emit changed();
}

bool LoginClient::acceptSnapshot(const QString &json)
{
    const auto bytes = json.size() <= 320 * 1024 ? json.toUtf8() : QByteArray{};
    const auto parsed = Components::parseStrictJsonObject(bytes, {.maximumBytes = 320 * 1024, .maximumDepth = 2});
    const auto object = parsed ? *parsed.value : QJsonObject{};
    const auto mode = object.value("mode").toString();
    const auto owner = object.value("enrolledUid").toString();
    const auto state = object.value("activationState").toString();
    const auto profile = object.value("profileJson").toString();
    bool valid = parsed && QString::fromUtf8(bytes) == json && object.size() == 12
        && object.value("version") == QJsonValue(1)
        && object.value("revision").isString() && decimal(object.value("revision").toString())
        && object.value("enrolledUid").isString() && (owner.isEmpty() || decimal(owner))
        && (mode == u"off" || mode == u"automatic" || mode == u"manual")
        && (state == u"disabled" || state == u"enabled" || state == u"conflict")
        && object.value("profileJson").isString() && profile.size() <= Login::maximumProfileBytes
        && object.value("publicationSerial").isString() && decimal(object.value("publicationSerial").toString())
        && object.value("publishedAt").isString() && plain(object.value("publishedAt").toString(), 40);
    for (const auto *key : {"callerEnrolled", "enabled", "restoreAvailable", "published"})
        valid = valid && object.value(QLatin1String(key)).isBool();
    valid = valid && ((mode == u"off") == owner.isEmpty())
        && (!object.value("callerEnrolled").toBool() || !owner.isEmpty())
        && (object.value("enabled").toBool() == (state == u"enabled"))
        && (object.value("published").toBool() == !profile.isEmpty());
    QVariantMap appearance;
    if (valid && !profile.isEmpty()) {
        QString error;
        const auto publicProfile = Login::decodeProfile(profile.toUtf8(), error);
        const auto date = QDateTime::fromString(object.value("publishedAt").toString(), Qt::ISODateWithMs);
        valid = publicProfile.has_value() && date.isValid()
            && object.value("publicationSerial").toString() != u"0";
        if (valid) {
            const auto effectiveMode = Login::modeFor(*publicProfile, QDateTime::currentDateTime());
            appearance = QJsonDocument::fromJson(Login::encodeProfile(*publicProfile)).object().toVariantMap();
            appearance.insert("effectiveMode", effectiveMode);
            appearance.insert("palette", Colors::paletteToQml(effectiveMode == u"light"
                ? publicProfile->palettes.light : publicProfile->palettes.dark).toVariantMap());
            const auto assignment = publicProfile->outputs.value(QString{});
            const auto index = effectiveMode == u"light" ? assignment.lightAsset : assignment.darkAsset;
            // Bind to the inspected immutable generation, not the moving public symlink.
            const auto source = index >= 0 ? QUrl::fromLocalFile(QStringLiteral("/var/lib/hyprshelld/login/profile-%1/%2.png")
                .arg(object.value("publicationSerial").toString(), publicProfile->assetDigests[index])) : QUrl{};
            appearance.insert("wallpaperSource", source);
            appearance.insert("wallpaperFit", assignment.fit);
        }
    }
    if (!valid) { unavailable(); return false; }
    snapshot_ = object.toVariantMap();
    appearance_ = appearance;
    available_ = true;
    emit changed();
    return true;
}

void LoginClient::refresh()
{
    refreshPublication();
    if (inspecting_ || pending_) return;
    inspecting_ = true;
    const auto generation = generation_;
    const auto inspection = ++inspection_;
    auto message = QDBusMessage::createMethodCall(loginService, loginPath, loginService, QStringLiteral("Inspect"));
    // This starts only the optional short-lived inspector, never a login manager.
    message.setInteractiveAuthorizationAllowed(false);
    auto *watcher = new QDBusPendingCallWatcher(system_.asyncCall(message, 2500), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, generation, inspection] {
        const QDBusReply<QString> reply(watcher->reply());
        watcher->deleteLater();
        if (generation != generation_ || inspection != inspection_) return;
        inspecting_ = false;
        if (!reply.isValid() || !acceptSnapshot(reply.value())) unavailable();
    });
}

void LoginClient::systemChanged(const QString &)
{
    // Global notifications cannot establish whether this caller is enrolled.
    if (active_ && !pending_) refresh();
}

void LoginClient::refreshPublication()
{
    if (inspectingPublication_) return;
    inspectingPublication_ = true;
    const auto generation = publicationGeneration_;
    const auto inspection = ++publicationInspection_;
    auto message = QDBusMessage::createMethodCall(configService, publicationPath, publicationInterface, QStringLiteral("GetSnapshot"));
    // Config1 is independently owned; polling this page does not start the shell.
    message.setAutoStartService(false);
    auto *watcher = new QDBusPendingCallWatcher(session_.asyncCall(message, 1500), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, generation, inspection] {
        const QDBusReply<QString> reply(watcher->reply());
        watcher->deleteLater();
        if (generation != publicationGeneration_ || inspection != publicationInspection_) return;
        inspectingPublication_ = false;
        publicationChanged(reply.isValid() ? reply.value() : QString{});
    });
}

void LoginClient::publicationChanged(const QString &json)
{
    ++publicationInspection_;
    inspectingPublication_ = false;
    const auto bytes = json.size() <= 4096 ? json.toUtf8() : QByteArray{};
    const auto parsed = Components::parseStrictJsonObject(bytes, {.maximumBytes = 4096, .maximumDepth = 2});
    const auto object = parsed ? *parsed.value : QJsonObject{};
    const auto status = object.value("status").toString();
    const auto revision = object.value("configRevision").toString();
    const auto error = object.value("error").toString();
    const QStringList statuses{QStringLiteral("disabled"), QStringLiteral("preparing"), QStringLiteral("publishing"),
        QStringLiteral("published"), QStringLiteral("pending"), QStringLiteral("error")};
    if (!parsed || QString::fromUtf8(bytes) != json || object.size() != 4 || object.value("version") != QJsonValue(1)
        || !statuses.contains(status) || !object.value("configRevision").isString()
        || (!revision.isEmpty() && !decimal(revision)) || !object.value("error").isString() || !plain(error, 1024)) {
        publicationStatus_ = QStringLiteral("unavailable");
        publicationRevision_.clear();
        publicationError_.clear();
    } else {
        publicationStatus_ = status;
        publicationRevision_ = revision;
        publicationError_ = error;
    }
    emit changed();
}

void LoginClient::admin(const QString &method, const QVariantList &arguments, const QString &expectedRevision)
{
    if (pending_ || !available_) return;
    if (!decimal(expectedRevision) || expectedRevision != revisionToken()) {
        error_ = tr("Login settings changed while confirmation was open. Review them and confirm again.");
        emit changed();
        emit operationFinished(false);
        return;
    }
    pending_ = true;
    publicationRequest_ = false;
    const auto request = ++requestSerial_;
    error_.clear();
    ++inspection_;
    inspecting_ = false;
    emit changed();
    const auto generation = generation_;
    auto message = QDBusMessage::createMethodCall(loginService, loginPath, loginService, method);
    message.setArguments(arguments);
    message.setInteractiveAuthorizationAllowed(true);
    auto *watcher = new QDBusPendingCallWatcher(system_.asyncCall(message, 120000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, generation, request] {
        const auto message = watcher->reply();
        const QDBusReply<QString> reply(message);
        watcher->deleteLater();
        if (generation != generation_ || request != requestSerial_) return;
        pending_ = false;
        const bool success = reply.isValid() && acceptSnapshot(reply.value());
        if (!success) error_ = operationError(message);
        emit changed();
        emit operationFinished(success);
        refresh();
    });
}

void LoginClient::enroll(const QString &mode, const QString &expectedRevision)
{
    if (mode != u"automatic" && mode != u"manual") return;
    admin(QStringLiteral("Enroll"), {mode, expectedRevision}, expectedRevision);
}
void LoginClient::revoke(const QString &expectedRevision)
{
    if (enrolledUid().isEmpty()) return;
    admin(QStringLiteral("Revoke"), {expectedRevision}, expectedRevision);
}
void LoginClient::enableLogin(const QString &expectedRevision)
{
    if (enabled() || activationState() == u"conflict") return;
    admin(QStringLiteral("Enable"), {expectedRevision}, expectedRevision);
}
void LoginClient::restoreLogin(const QString &expectedRevision)
{
    if (!restoreAvailable()) return;
    admin(QStringLiteral("Restore"), {expectedRevision}, expectedRevision);
}

void LoginClient::publishNow()
{
    if (pending_ || !callerEnrolled() || publicationStatus_ == u"preparing" || publicationStatus_ == u"publishing") return;
    pending_ = true;
    publicationRequest_ = true;
    const auto request = ++requestSerial_;
    error_.clear();
    emit changed();
    const auto generation = publicationGeneration_;
    auto message = QDBusMessage::createMethodCall(configService, publicationPath, publicationInterface, QStringLiteral("PublishNow"));
    message.setAutoStartService(false);
    auto *watcher = new QDBusPendingCallWatcher(session_.asyncCall(message, 2500), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, generation, request] {
        const auto reply = watcher->reply();
        watcher->deleteLater();
        if (request != requestSerial_) return;
        pending_ = false;
        const bool success = generation == publicationGeneration_ && reply.type() == QDBusMessage::ReplyMessage && reply.arguments().isEmpty();
        if (!success) error_ = tr("Appearance publication could not be requested. The previous public appearance is retained.");
        emit changed();
        emit operationFinished(success);
        refresh();
    });
}

} // namespace HyprShelld
