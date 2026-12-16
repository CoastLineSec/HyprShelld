#include "screen_portal.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusUnixFileDescriptor>
#include <QFileInfo>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <QUuid>

namespace HyprShelld {
namespace {
const QString portal = QStringLiteral("org.freedesktop.portal.Desktop");
const QString backend = QStringLiteral("org.freedesktop.impl.portal.desktop.hyprland");
const QString desktop = QStringLiteral("/org/freedesktop/portal/desktop");
const QString screenCast = QStringLiteral("org.freedesktop.portal.ScreenCast");
const QString screenshot = QStringLiteral("org.freedesktop.portal.Screenshot");
const QString fileChooser = QStringLiteral("org.freedesktop.portal.FileChooser");
const QString requestInterface = QStringLiteral("org.freedesktop.portal.Request");
const QString sessionInterface = QStringLiteral("org.freedesktop.portal.Session");

QString token()
{
    return QStringLiteral("hsd") + QUuid::createUuid().toString(QUuid::Id128);
}

bool hasStream(const QVariant &value)
{
    const auto streams = value.value<QDBusArgument>();
    if (streams.currentSignature() != QStringLiteral("a(ua{sv})"))
        return false;
    streams.beginArray();
    const bool present = !streams.atEnd();
    streams.endArray();
    return present;
}
} // namespace

// A test owns a short-lived bus connection. Disconnecting also releases portal
// objects created after cancellation, without affecting other Settings clients.
class ScreenPortalTestRequest final : public QObject {
    Q_OBJECT
public:
    ScreenPortalTestRequest(const QString &owner, QObject *parent)
        : QObject(parent), owner_(owner),
          bus_(QDBusConnection::connectToBus(QDBusConnection::SessionBus, token()))
    {
        QTimer::singleShot(90000, this, [this] {
            emit finished(tr("Test timed out. Dismiss any picker still open."));
        });
    }

    ~ScreenPortalTestRequest() override { close(); }

    void close()
    {
        if (!bus_.isConnected())
            return;
        if (!request_.isEmpty())
            bus_.send(QDBusMessage::createMethodCall(owner_, request_, requestInterface, "Close"));
        if (!session_.isEmpty())
            bus_.send(QDBusMessage::createMethodCall(owner_, session_, sessionInterface, "Close"));
        request_.clear();
        session_.clear();
        QDBusConnection::disconnectFromBus(bus_.name());
    }

    void start(uint sources)
    {
        sources_ = sources;
        if (!bus_.isConnected())
            return fail();
        if (!sources)
            return sendRequest("Screenshot", {QString()}, {{"interactive", true}});
        const auto sessionToken = token();
        session_ = handle("session", sessionToken);
        if (!bus_.connect(owner_, session_, sessionInterface, "Closed", this, SLOT(closed())))
            return fail();
        sendRequest("CreateSession", {}, {{"session_handle_token", sessionToken}});
    }

signals:
    void finished(const QString &message, const QString &path = {});

private:
    QString handle(const QString &kind, const QString &suffix) const
    {
        return desktop + u'/' + kind + u'/' + bus_.baseService().sliced(1).replace(u'.', u'_') + u'/' + suffix;
    }

    void fail()
    {
        emit finished(sources_ ? tr("Sharing failed. Check the portal and PipeWire, then try again.")
                               : tr("Capture failed. Check the screenshot provider and try again."));
    }

    void sendRequest(const QString &method, QVariantList args, QVariantMap options)
    {
        method_ = method;
        const auto requestToken = token();
        request_ = handle("request", requestToken);
        options.insert("handle_token", requestToken);
        args.append(options);
        // A fast provider can send Response before the method reply arrives.
        acknowledged_ = false;
        responded_ = false;
        if (!bus_.connect(owner_, request_, requestInterface, "Response", this,
                          SLOT(response(uint,QVariantMap,QDBusMessage))))
            return fail();
        auto call = QDBusMessage::createMethodCall(owner_, desktop, sources_ ? screenCast : screenshot, method);
        call.setArguments(args);
        auto *pending = new QDBusPendingCallWatcher(bus_.asyncCall(call, 10000), this);
        connect(pending, &QDBusPendingCallWatcher::finished, this, [this, pending] {
            const QDBusPendingReply<QDBusObjectPath> reply = *pending;
            pending->deleteLater();
            if (reply.isError() || reply.value().path() != request_)
                return fail();
            acknowledged_ = true;
            advance();
        });
    }

    void advance()
    {
        if (!acknowledged_ || !responded_ || request_.isEmpty())
            return;
        request_.clear();
        if (code_ == 1)
            return emit finished(tr("The portal request was cancelled."));
        if (code_ != 0)
            return fail();
        if (method_ == "Screenshot") {
            const QUrl uri(results_.value("uri").toString(), QUrl::StrictMode);
            const QString path = uri.toLocalFile();
            if (!uri.isValid() || !uri.isLocalFile() || !uri.authority().isEmpty()
                || !path.startsWith(u'/') || !QFileInfo(path).isFile() || QFileInfo(path).size() <= 0)
                return fail();
            return emit finished(tr("Screenshot saved by the portal. This file may be temporary."), path);
        }

        const auto session = QVariant::fromValue(QDBusObjectPath(session_));
        if (method_ == "CreateSession") {
            // The public ScreenCast contract returns session_handle as a string.
            if (results_.value("session_handle").toString() != session_)
                return fail();
            return sendRequest("SelectSources", {session}, {{"types", sources_}, {"multiple", false}});
        }
        if (method_ == "SelectSources")
            return sendRequest("Start", {session, QString()}, {});
        if (!hasStream(results_.value("streams")))
            return fail();
        auto open = QDBusMessage::createMethodCall(owner_, desktop, screenCast, "OpenPipeWireRemote");
        open << QDBusObjectPath(session_) << QVariantMap{};
        auto *pending = new QDBusPendingCallWatcher(bus_.asyncCall(open, 10000), this);
        connect(pending, &QDBusPendingCallWatcher::finished, this, [this, pending] {
            const QDBusPendingReply<QDBusUnixFileDescriptor> reply = *pending;
            pending->deleteLater();
            if (reply.isError() || !reply.value().isValid())
                return fail();
            // Verify handoff only. Never connect a video consumer or retain a node.
            emit finished(tr("PipeWire connection received. The sharing test has ended."));
        });
    }

private slots:
    void closed()
    {
        session_.clear();
        emit finished(tr("The portal ended the sharing session."));
    }

    void response(uint code, const QVariantMap &results, const QDBusMessage &message)
    {
        if (message.path() != request_ || responded_)
            return;
        responded_ = true;
        code_ = code;
        results_ = results;
        advance();
    }

private:
    const QString owner_;
    QDBusConnection bus_;
    QString request_, session_, method_;
    QVariantMap results_;
    uint sources_ = 0;
    uint code_ = 0;
    bool acknowledged_ = false;
    bool responded_ = false;
};

ScreenPortal::ScreenPortal(QObject *parent)
    : QObject(parent), watcher_(portal, QDBusConnection::sessionBus(),
                               QDBusServiceWatcher::WatchForOwnerChange, this)
{
    watcher_.addWatchedService(backend);
    connect(&watcher_, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &name, const QString &oldOwner, const QString &newOwner) {
        if (!active_)
            return;
        if (name == backend) {
            hyprland_ = !newOwner.isEmpty();
            emit changed();
        } else if (!oldOwner.isEmpty()) {
            const bool testing = busy();
            reset();
            if (testing)
                status_ = tr("The desktop portal stopped. Check again before retrying.");
            emit changed();
        } else if (!checking() && !connected()) {
            refresh();
        }
    });
}

ScreenPortal::~ScreenPortal()
{
    reset();
}

void ScreenPortal::reset()
{
    ++generation_;
    if (request_) {
        request_->disconnect(this);
        request_->close();
        request_->deleteLater();
        request_ = nullptr;
    }
    owner_.clear();
    status_.clear();
    capturePath_.clear();
    sources_ = 0;
    pending_ = 0;
    chooser_ = capture_ = hyprland_ = false;
}

void ScreenPortal::setActive(bool active)
{
    if (active_ == active)
        return;
    active_ = active;
    if (active_) {
        refresh();
    } else {
        reset();
        emit changed();
    }
}

void ScreenPortal::refresh()
{
    if (!active_ || checking() || busy())
        return;
    reset();
    const auto bus = QDBusConnection::sessionBus();
    // Let the public portal activate the user's selected providers. No backend
    // calls, no permission requests and no stream creation during discovery.
    pending_ = 3;
    emit changed();
    for (const auto &interface : {screenCast, screenshot, fileChooser}) {
        auto get = QDBusMessage::createMethodCall(portal, desktop, "org.freedesktop.DBus.Properties", "GetAll");
        get << interface;
        auto *call = new QDBusPendingCallWatcher(bus.asyncCall(get, 8000), this);
        connect(call, &QDBusPendingCallWatcher::finished, this, [this, call, interface, generation = generation_] {
            const QDBusPendingReply<QVariantMap> reply = *call;
            call->deleteLater();
            if (generation != generation_)
                return;
            if (!reply.isError()) {
                const auto properties = reply.value();
                const uint version = properties.value("version").toUInt();
                if (interface == screenCast && version > 0)
                    sources_ = properties.value("AvailableSourceTypes").toUInt() & 3u; // Monitor or window.
                if (interface == screenshot)
                    capture_ = version >= 2; // interactive option
                if (interface == fileChooser)
                    chooser_ = version > 0;
            }
            if (--pending_ == 0)
                resolveOwners();
        });
    }
}

void ScreenPortal::resolveOwners()
{
    // GetAll may have activated the frontend. Pin requests to its unique owner
    // and observe the backend without starting it or inferring routing.
    pending_ = 2;
    for (const auto &name : {portal, backend}) {
        auto query = QDBusMessage::createMethodCall("org.freedesktop.DBus", "/org/freedesktop/DBus",
                                                   "org.freedesktop.DBus", "GetNameOwner");
        query << name;
        auto *call = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(query, 2000), this);
        connect(call, &QDBusPendingCallWatcher::finished, this, [this, call, name, generation = generation_] {
            const QDBusPendingReply<QString> reply = *call;
            call->deleteLater();
            if (generation != generation_)
                return;
            const bool present = !reply.isError() && reply.value().startsWith(u':');
            if (name == backend)
                hyprland_ = present;
            else if (present)
                owner_ = reply.value();
            if (--pending_ == 0)
                emit changed();
        });
    }
}

void ScreenPortal::testSharing()
{
    begin(true);
}

void ScreenPortal::testCapture()
{
    begin(false);
}

void ScreenPortal::begin(bool share)
{
    if (!active_ || checking() || busy() || !connected() || !(share ? sharingAvailable() : captureAvailable()))
        return;
    capturePath_.clear();
    // XDPH can silently fall back to a full desktop if its region helper is missing.
    if (!share && (QStandardPaths::findExecutable("slurp").isEmpty()
                   || QStandardPaths::findExecutable("grim").isEmpty())) {
        status_ = tr("Install grim and slurp before testing interactive capture.");
        emit changed();
        return;
    }
    status_ = share ? tr("Waiting for the sharing portal…") : tr("Waiting for the screenshot portal…");
    request_ = new ScreenPortalTestRequest(owner_, this);
    connect(request_, &ScreenPortalTestRequest::finished, this, &ScreenPortal::finish);
    request_->start(share ? sources_ : 0);
    emit changed();
}

void ScreenPortal::finish(const QString &message, const QString &path)
{
    if (!request_)
        return;
    request_->disconnect(this);
    request_->close();
    request_->deleteLater();
    request_ = nullptr;
    status_ = message;
    capturePath_ = path;
    emit changed();
}

void ScreenPortal::cancel()
{
    finish(tr("Test cancelled. Dismiss any picker still open."));
}

} // namespace HyprShelld

#include "screen_portal.moc"
