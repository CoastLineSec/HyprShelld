#include "portal_area_provider.h"

#include "area_catalog.h"

#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusReply>
#include <QDBusServiceWatcher>
#include <QDBusVariant>
#include <QPointer>
#include <QUuid>
#include <utility>

namespace HyprShelld {
namespace {
const QString portal = QStringLiteral("org.freedesktop.portal.Desktop");
const QString desktop = QStringLiteral("/org/freedesktop/portal/desktop");
const QString location = QStringLiteral("org.freedesktop.portal.Location");
const QString session = QStringLiteral("org.freedesktop.portal.Session");
const QString request = QStringLiteral("org.freedesktop.portal.Request");

QString token()
{
    return QUuid::createUuid().toString(QUuid::Id128);
}

QString handlePath(const QDBusConnection &bus, const QString &kind, const QString &handle)
{
    return desktop + u'/' + kind + u'/' + bus.baseService().sliced(1).replace(u'.', u'_') + u'/' + handle;
}

void closeHandle(const QDBusConnection &bus, const QString &owner, const QString &path, const QString &interface)
{
    auto close = QDBusMessage::createMethodCall(owner, path, interface, QStringLiteral("Close"));
    close.setAutoStartService(false);
    bus.call(close, QDBus::NoBlock);
}

} // namespace

// Each acquisition gets its own signal receiver and unpredictable portal objects.
// A response queued for a previous acquisition cannot update a subsequent one.
class PortalAreaRequest final : public QObject {
    Q_OBJECT
public:
    PortalAreaRequest(QDBusConnection bus, QString owner, PluginPermissionService::AreaResult result,
                      QObject *parent)
        : QObject(parent), bus_(std::move(bus)), owner_(std::move(owner)), result_(std::move(result)),
          ownerWatcher_(portal, bus_, QDBusServiceWatcher::WatchForOwnerChange, this)
    {
        connect(&ownerWatcher_, &QDBusServiceWatcher::serviceOwnerChanged, this,
                [this](const QString &, const QString &oldOwner, const QString &) {
            if (oldOwner == owner_) complete({});
        });
    }

    void start()
    {
        if (!bus_.connect(owner_, sessionPath_, session, QStringLiteral("Closed"), this, SLOT(closed(QVariantMap)))
            || !bus_.connect(owner_, requestPath_, request, QStringLiteral("Response"), this,
                             SLOT(response(uint,QVariantMap)))
            || !bus_.connect(owner_, desktop, location, QStringLiteral("LocationUpdated"), this,
                             SLOT(updated(QDBusObjectPath,QVariantMap)))) {
            complete({});
            return;
        }
        auto create = QDBusMessage::createMethodCall(owner_, desktop, location, QStringLiteral("CreateSession"));
        create << QVariantMap{{QStringLiteral("session_handle_token"), sessionToken_},
                              {QStringLiteral("accuracy"), 2u}}; // Portal accuracy CITY.
        sessionPending_ = true;
        expectHandle(create, sessionPath_, session, [this] {
            auto begin = QDBusMessage::createMethodCall(owner_, desktop, location, QStringLiteral("Start"));
            begin << QVariant::fromValue(QDBusObjectPath(sessionPath_)) << QString()
                  << QVariantMap{{QStringLiteral("handle_token"), requestToken_}};
            startSent_ = true;
            expectHandle(begin, requestPath_, request, [this] {
                startAcknowledged_ = true;
                tryComplete();
            });
        });
    }

    void cancel()
    {
        result_ = {};
        if (startSent_ && !sawResponse_)
            closeHandle(bus_, owner_, requestPath_, request);
        if (sessionPending_)
            closeHandle(bus_, owner_, sessionPath_, session);
        startSent_ = sessionPending_ = false;
    }

private slots:
    void closed(const QVariantMap &)
    {
        sessionPending_ = false;
        complete({});
    }

    void response(uint code, const QVariantMap &)
    {
        if (!result_ || !startSent_ || sawResponse_) return;
        sawResponse_ = true;
        if (code != 0) {
            complete({});
            return;
        }
        tryComplete();
    }

    void updated(const QDBusObjectPath &handle, const QVariantMap &fields)
    {
        if (!result_ || !startSent_ || handle.path() != sessionPath_ || area_) return;
        const auto lat = fields.value(QStringLiteral("Latitude"));
        const auto lon = fields.value(QStringLiteral("Longitude"));
        const auto accuracy = fields.value(QStringLiteral("Accuracy"));
        area_ = QString{};
        if (lat.metaType().id() == QMetaType::Double && lon.metaType().id() == QMetaType::Double
            && accuracy.metaType().id() == QMetaType::Double) {
            area_ = approximateAreaLabel(lat.toDouble(), lon.toDouble(), accuracy.toDouble());
        }
        tryComplete();
    }

private:
    void expectHandle(const QDBusMessage &call, const QString &path, const QString &interface,
                      std::function<void()> accepted)
    {
        // Keep the reply watcher alive when the panel closes while the portal
        // is creating an object. Close that exact handle again if it arrives late.
        auto *watcher = new QDBusPendingCallWatcher(bus_.asyncCall(call, 10000));
        connect(watcher, &QDBusPendingCallWatcher::finished, watcher,
                [guard = QPointer(this), watcher, bus = bus_, owner = owner_, path, interface,
                 accepted = std::move(accepted)] {
            const QDBusPendingReply<QDBusObjectPath> reply = *watcher;
            watcher->deleteLater();
            const bool matches = !reply.isError() && reply.value().path() == path;
            if (!guard || !guard->result_) {
                if (matches) closeHandle(bus, owner, path, interface);
                return;
            }
            if (!matches) guard->complete({});
            else accepted();
        });
    }

    void tryComplete()
    {
        if (sawResponse_ && startAcknowledged_ && area_) {
            const auto owner = bus_.interface() ? bus_.interface()->serviceOwner(portal).value() : QString{};
            complete(owner == owner_ ? *area_ : QString{});
        }
    }

    void complete(QString area)
    {
        if (!result_) return;
        auto result = std::exchange(result_, {});
        cancel();
        result(std::move(area));
    }

    QDBusConnection bus_;
    QString owner_;
    PluginPermissionService::AreaResult result_;
    QDBusServiceWatcher ownerWatcher_;
    const QString sessionToken_ = token();
    const QString requestToken_ = token();
    const QString sessionPath_ = handlePath(bus_, QStringLiteral("session"), sessionToken_);
    const QString requestPath_ = handlePath(bus_, QStringLiteral("request"), requestToken_);
    bool sessionPending_ = false;
    bool startSent_ = false;
    bool startAcknowledged_ = false;
    bool sawResponse_ = false;
    std::optional<QString> area_;
};

PortalAreaProvider::PortalAreaProvider(QDBusConnection bus) : bus_(std::move(bus)) {}

PortalAreaProvider::~PortalAreaProvider()
{
    cancel();
}

bool PortalAreaProvider::available() const
{
    if (!hasOfflineAreaCatalog() || !bus_.isConnected()) return false;
    // This metadata probe on explicit use may activate the desktop portal.
    // Session creation waits until the user has given permission.
    auto call = QDBusMessage::createMethodCall(portal, desktop, QStringLiteral("org.freedesktop.DBus.Properties"),
                                               QStringLiteral("Get"));
    call << location << QStringLiteral("version");
    const QDBusReply<QDBusVariant> reply = bus_.call(call, QDBus::Block, 1000);
    const auto version = reply.value().variant();
    return reply.isValid() && version.metaType().id() == QMetaType::UInt && version.toUInt() >= 1;
}

void PortalAreaProvider::locate(PluginPermissionService::AreaResult result)
{
    cancel();
    const auto owner = bus_.interface() ? bus_.interface()->serviceOwner(portal).value() : QString{};
    if (owner.isEmpty()) {
        result({});
        return;
    }
    request_ = new PortalAreaRequest(bus_, owner, [this, result = std::move(result)](QString area) {
        std::exchange(request_, nullptr)->deleteLater();
        result(std::move(area));
    }, this);
    request_->start();
}

void PortalAreaProvider::cancel()
{
    if (auto *request = std::exchange(request_, nullptr)) {
        request->cancel();
        request->deleteLater();
    }
}

} // namespace HyprShelld

#include "portal_area_provider.moc"
