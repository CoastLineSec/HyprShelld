#include "system_service.h"
#include <QDBusArgument>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QJsonDocument>
#include <QElapsedTimer>
#include <QScopeGuard>
#include <memory>

namespace HyprShelld::Login {
namespace {
struct Subject { QString kind; QVariantMap details; };
QDBusArgument &operator<<(QDBusArgument &argument, const Subject &subject) {
    argument.beginStructure(); argument << subject.kind << subject.details; argument.endStructure(); return argument;
}
const QDBusArgument &operator>>(const QDBusArgument &argument, Subject &subject) {
    argument.beginStructure(); argument >> subject.kind >> subject.details; argument.endStructure(); return argument;
}
QString json(const QJsonObject &object) { return QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact)); }
}
void registerSystemTypes() {
    qDBusRegisterMetaType<LoginAssets>();
    qDBusRegisterMetaType<Subject>();
    qDBusRegisterMetaType<QMap<QString, QString>>();
}
SystemService::SystemService(SystemStore &store, QDBusConnection bus, SystemStore::Sanitizer sanitizer,
                             Authorizer authorizer, QObject *parent)
    : QObject(parent), store_(store), bus_(std::move(bus)), sanitizer_(std::move(sanitizer)), authorizer_(std::move(authorizer)) {
    registerSystemTypes();
    if (!authorizer_) authorizer_ = [this](const auto &sender, const auto &action) { return authorize(bus_, sender, action); };
}
QString SystemService::snapshotJson() const { return json(store_.snapshot()); }
SystemService::~SystemService() {
    if (worker_) { worker_->disconnect(this); worker_->wait(); delete worker_; }
}
qint64 SystemService::caller(const QString &explicitSender) const {
    const auto sender = explicitSender.isEmpty() && calledFromDBus() ? message().service() : explicitSender;
    if (!sender.startsWith(u':')) return -1;
    auto request = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"),
        QStringLiteral("org.freedesktop.DBus"), QStringLiteral("GetConnectionUnixUser"));
    request.setArguments({sender});
    const auto reply = bus_.call(request, QDBus::Block, 1000);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().size() != 1
        || reply.arguments()[0].metaType() != QMetaType::fromType<uint>()) return -1;
    return reply.arguments()[0].toUInt();
}
bool SystemService::authorize(QDBusConnection bus, const QString &sender, const QString &action) {
    auto request = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.PolicyKit1"),
        QStringLiteral("/org/freedesktop/PolicyKit1/Authority"), QStringLiteral("org.freedesktop.PolicyKit1.Authority"),
        QStringLiteral("CheckAuthorization"));
    const Subject subject{QStringLiteral("system-bus-name"), {{QStringLiteral("name"), sender}}};
    request.setArguments({QVariant::fromValue(subject), action, QVariant::fromValue(QMap<QString, QString>{}), uint(1), QString()});
    request.setInteractiveAuthorizationAllowed(true);
    const auto reply = bus.call(request, QDBus::BlockWithGui, 45000);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().size() != 1
        || reply.arguments()[0].metaType() != QMetaType::fromType<QDBusArgument>()) return false;
    const auto argument = reply.arguments()[0].value<QDBusArgument>();
    if (argument.currentSignature() != QStringLiteral("(bba{ss})")) return false;
    bool allowed = false, challenge = false;
    QMap<QString, QString> details;
    argument.beginStructure(); argument >> allowed >> challenge >> details; argument.endStructure();
    return allowed;
}
bool SystemService::admin(const QString &action, qint64 uid) {
    return uid >= 0 && authorizer_(message().service(), action) && caller() == uid;
}
QString SystemService::finish(const SystemResult &result, qint64 uid) {
    emit activity();
    if (!result) {
        if (calledFromDBus()) sendErrorReply(QStringLiteral("org.hyprshelld.Login1.Error.") + result.error,
            QStringLiteral("The login operation could not be completed."));
        return {};
    }
    emit Changed(snapshotJson());
    return json(store_.snapshot(uid));
}
QString SystemService::Inspect() {
    const auto uid = caller();
    emit activity();
    if (uid < 0) return finish({QStringLiteral("Denied")}, uid);
    return json(store_.snapshot(uid));
}
QString SystemService::Enroll(const QString &mode, const QString &revision) {
    const auto uid = caller();
    if (busy_) return finish({QStringLiteral("Busy")}, uid);
    busy_ = true; const auto clearBusy = qScopeGuard([this] { busy_ = false; }); emit activity();
    if (!admin(QStringLiteral("org.hyprshelld.login.enroll"), uid)) return finish({QStringLiteral("Denied")}, uid);
    return finish(store_.enroll(uint(uid), mode, revision), uid);
}
QString SystemService::Revoke(const QString &revision) {
    const auto uid = caller();
    if (busy_) return finish({QStringLiteral("Busy")}, uid);
    busy_ = true; const auto clearBusy = qScopeGuard([this] { busy_ = false; }); emit activity();
    if (!admin(QStringLiteral("org.hyprshelld.login.revoke"), uid)) return finish({QStringLiteral("Denied")}, uid);
    return finish(store_.revoke(revision), uid);
}
QString SystemService::Publish(const QString &profileJson, const LoginAssets &assets, bool automatic, const QString &revision) {
    const auto uid = caller();
    if (uid < 0) return finish({QStringLiteral("Denied")}, uid);
    if (busy_) return finish({QStringLiteral("Busy")}, uid);
    const auto bytes = profileJson.toUtf8();
    if (const auto valid = store_.validatePublication(uint(uid), bytes, assets, automatic, revision); !valid) return finish(valid, uid);
    busy_ = true; emit activity();
    const auto request = message();
    setDelayedReply(true);
    struct Prepared { LoginAssets images; bool valid = true; };
    const auto prepared = std::make_shared<Prepared>();
    worker_ = QThread::create([prepared, assets, sanitize = sanitizer_] {
        QElapsedTimer deadline; deadline.start();
        qsizetype total = 0;
        for (const auto &source : assets) {
            QByteArray clean;
            if (deadline.elapsed() >= 30000 || !sanitize(source, clean) || deadline.elapsed() >= 30000
                || clean.isEmpty() || clean.size() > 8 * 1024 * 1024) { prepared->valid = false; return; }
            total += clean.size();
            if (total > 64 * 1024 * 1024) { prepared->valid = false; return; }
            prepared->images.append(std::move(clean));
        }
    });
    connect(worker_, &QThread::finished, this, [this, prepared, request, uid, bytes, assets, automatic, revision] {
        worker_->deleteLater(); worker_ = nullptr;
        SystemResult result;
        if (caller(request.service()) != uid) result = {QStringLiteral("Denied")};
        else if (!prepared->valid) result = {QStringLiteral("Unavailable")};
        else {
            qsizetype index = 0;
            result = store_.publish(uint(uid), bytes, assets, automatic, revision,
                [&prepared, &index](const QByteArray &, QByteArray &output) {
                    if (index >= prepared->images.size()) return false;
                    output = prepared->images[index++]; return true;
                });
        }
        busy_ = false; emit activity();
        if (result) {
            emit Changed(snapshotJson());
            bus_.send(request.createReply(QVariantList{json(store_.snapshot(uid))}));
        } else bus_.send(request.createErrorReply(QStringLiteral("org.hyprshelld.Login1.Error.") + result.error,
            QStringLiteral("The login operation could not be completed.")));
    });
    worker_->start();
    return {};
}
QString SystemService::Enable(const QString &revision) {
    const auto uid = caller();
    if (busy_) return finish({QStringLiteral("Busy")}, uid);
    busy_ = true; const auto clearBusy = qScopeGuard([this] { busy_ = false; }); emit activity();
    if (!admin(QStringLiteral("org.hyprshelld.login.enable"), uid)) return finish({QStringLiteral("Denied")}, uid);
    return finish(store_.enable(revision), uid);
}
QString SystemService::Restore(const QString &revision) {
    const auto uid = caller();
    if (busy_) return finish({QStringLiteral("Busy")}, uid);
    busy_ = true; const auto clearBusy = qScopeGuard([this] { busy_ = false; }); emit activity();
    if (!admin(QStringLiteral("org.hyprshelld.login.restore"), uid)) return finish({QStringLiteral("Denied")}, uid);
    return finish(store_.restore(revision), uid);
}
} // namespace HyprShelld::Login
