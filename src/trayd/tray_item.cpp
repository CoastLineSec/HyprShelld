#include "tray_item.h"

#include "config/config_values.h"

#include <QBuffer>
#include <QDBusArgument>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QImage>
#include <QRegularExpression>
#include <QtEndian>
#include <QUuid>

namespace HyprShelld {
namespace {
const QString itemInterface = QStringLiteral("org.kde.StatusNotifierItem");
const QString properties = QStringLiteral("org.freedesktop.DBus.Properties");

QString text(const QVariantMap &values, const QString &key, int limit)
{
    const auto value = values.value(key);
    if (value.metaType().id() != QMetaType::QString)
        return {};
    return value.toString().left(limit).simplified();
}

QString toolTip(const QVariant &value)
{
    const auto data = value.value<QDBusArgument>();
    if (data.currentSignature() != QStringLiteral("(sa(iiay)ss)"))
        return {};
    QString ignored, title, description;
    data.beginStructure();
    data >> ignored;
    data.asVariant(); // The tooltip's separate icon is not displayed.
    data >> title >> description;
    data.endStructure();

    const auto plain = [](const QString &input) {
        static const QRegularExpression markup(QStringLiteral(R"(<[/?!]?[A-Za-z][^<>]*>)"));
        static const QRegularExpression controls(QStringLiteral(R"([\p{Cc}\p{Cf}])"));
        auto text = input.left(1024).simplified();
        text.remove(markup).remove(controls);
        text.replace(QStringLiteral("&amp;"), QStringLiteral("&"));
        return text.simplified();
    };
    title = plain(title);
    description = plain(description);
    if (title.isEmpty())
        return description;
    if (description.isEmpty() || title == description)
        return title;
    return (title + u'\n' + description).left(1024);
}

QByteArray pixmap(const QVariant &value)
{
    const auto images = value.value<QDBusArgument>();
    if (images.currentSignature() != QStringLiteral("a(iiay)"))
        return {};
    // Prefer a crisp source for HiDPI icons and bound both conversion and output.
    QSize size;
    QByteArray argb;
    images.beginArray();
    for (int i = 0; i < 32 && !images.atEnd(); ++i) {
        int w, h;
        QByteArray bytes;
        images.beginStructure();
        images >> w >> h;
        if (w <= 0 || h <= 0 || w > 512 || h > 512) {
            images.endStructure();
            continue;
        }
        images >> bytes;
        images.endStructure();
        if (bytes.size() != w * h * 4)
            continue;
        if (argb.isEmpty() || qAbs(qMax(w, h) - 64) < qAbs(qMax(size.width(), size.height()) - 64)) {
            size = QSize(w, h);
            argb = std::move(bytes);
        }
    }
    images.endArray();
    if (argb.isEmpty())
        return {};
    QImage image(size, QImage::Format_ARGB32);
    if (image.isNull())
        return {};
    qFromBigEndian<quint32>(argb.constData(), size.width() * size.height(), image.bits());
    if (size.width() > 96 || size.height() > 96)
        image = image.scaled(96, 96, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    QByteArray png;
    QBuffer output(&png);
    if (!output.open(QIODevice::WriteOnly) || !image.save(&output, "PNG") || png.size() > 65536)
        return {};
    return png;
}

QString menuPath(const QVariantMap &values)
{
    const auto path = values.value(QStringLiteral("Menu")).value<QDBusObjectPath>().path();
    if (path.size() > 1024 || path == QStringLiteral("/") || path == QStringLiteral("/NO_DBUSMENU"))
        return {};
    return path;
}

QString themeIcon(const QVariantMap &values, const QString &key)
{
    // A name is a theme lookup, never an application-supplied file or URL.
    static const QRegularExpression pattern(QStringLiteral(R"(\A[A-Za-z0-9_+.-]{1,255}\z)"));
    const auto icon = text(values, key, 256);
    return !icon.startsWith('.') && pattern.match(icon).hasMatch() ? icon : QString{};
}

QVariantMap metadata(const QVariantMap &values)
{
    // Truncating or collapsing spaces would merge distinct saved application IDs.
    const auto id = values.value(QStringLiteral("Id"));
    if (id.metaType().id() != QMetaType::QString || !ConfigValues::isValidTrayId(id.toString()))
        return {};

    auto status = text(values, QStringLiteral("Status"), 32);
    if (status != QStringLiteral("NeedsAttention") && status != QStringLiteral("Passive"))
        status = QStringLiteral("Active");
    QString icon;
    QByteArray png;
    if (status == QStringLiteral("NeedsAttention")) {
        icon = themeIcon(values, QStringLiteral("AttentionIconName"));
        png = pixmap(values.value(QStringLiteral("AttentionIconPixmap")));
    }
    if (icon.isEmpty() && png.isEmpty()) {
        icon = themeIcon(values, QStringLiteral("IconName"));
        png = pixmap(values.value(QStringLiteral("IconPixmap")));
    }
    const auto onlyMenu = values.value(QStringLiteral("ItemIsMenu"));
    return {
        {QStringLiteral("Id"), id},
        {QStringLiteral("Title"), text(values, QStringLiteral("Title"), 512)},
        {QStringLiteral("IconName"), icon},
        {QStringLiteral("IconPng"), png},
        {QStringLiteral("ToolTip"), toolTip(values.value(QStringLiteral("ToolTip")))},
        {QStringLiteral("HasMenu"), !menuPath(values).isEmpty()},
        {QStringLiteral("Status"), status},
        {QStringLiteral("ItemIsMenu"), onlyMenu.metaType().id() == QMetaType::Bool && onlyMenu.toBool()}
    };
}
} // namespace

TrayItem::TrayItem(const QDBusConnection &bus, QString serviceName, QString objectPath,
                   QString uniqueOwner, QObject *parent)
    : QObject(parent)
    , service(std::move(serviceName))
    , path(std::move(objectPath))
    , owner(std::move(uniqueOwner))
    , token(QUuid::createUuid().toString(QUuid::WithoutBraces))
    , bus_(bus)
    , ownerWatch_(service, bus_, QDBusServiceWatcher::WatchForOwnerChange)
    , menu_(*this, bus_)
{
    connect(&ownerWatch_, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &old, const QString &) {
                if (old == owner)
                    emit expired();
            });
    debounce_.setSingleShot(true);
    debounce_.setInterval(75);
    connect(&debounce_, &QTimer::timeout, this, &TrayItem::refresh);
}

bool TrayItem::current() const
{
    return bus_.isConnected() && bus_.interface()->serviceOwner(service).value() == owner;
}

void TrayItem::start()
{
    // Subscribe before the first read so an update during GetAll isn't lost.
    for (const auto &name : {QStringLiteral("NewTitle"), QStringLiteral("NewIcon"), QStringLiteral("NewToolTip"),
                             QStringLiteral("NewStatus"), QStringLiteral("NewAttentionIcon")}) {
        bus_.connect(owner, path, itemInterface, name, this, SLOT(invalidate()));
    }
    bus_.connect(owner, path, itemInterface, QStringLiteral("NewMenu"), this, SLOT(invalidateMenu()));
    bus_.connect(owner, path, properties, QStringLiteral("PropertiesChanged"),
                 this, SLOT(propertiesChanged(QString,QVariantMap,QStringList)));
    if (!current()) {
        emit expired();
        return;
    }
    refresh();
}

void TrayItem::propertiesChanged(const QString &interface, const QVariantMap &changed,
                                 const QStringList &invalidated)
{
    if (interface != itemInterface)
        return;
    if (changed.contains(QStringLiteral("Menu")) || invalidated.contains(QStringLiteral("Menu")))
        invalidateMenu();
    else
        invalidate();
}

void TrayItem::invalidateMenu()
{
    ++registrationVersion_;
    menu_.setPath({});
    invalidate();
}

void TrayItem::reregister()
{
    // The owner can recreate its object at the same path with different actions.
    invalidateMenu();
}

void TrayItem::invalidate()
{
    if (pending_)
        dirty_ = true;
    else if (!debounce_.isActive())
        debounce_.start();
}

void TrayItem::refresh()
{
    auto call = QDBusMessage::createMethodCall(owner, path, properties, QStringLiteral("GetAll"));
    call.setAutoStartService(false);
    call << itemInterface;
    pending_ = true;
    auto *read = new QDBusPendingCallWatcher(bus_.asyncCall(call, 2000), this);
    connect(read, &QDBusPendingCallWatcher::finished, this, [this, read, version = registrationVersion_] {
        const QDBusPendingReply<QVariantMap> reply = *read;
        read->deleteLater();
        pending_ = false;
        if (version != registrationVersion_) {
            dirty_ = false;
            invalidate();
            return;
        }
        const auto next = reply.isError() ? QVariantMap{} : metadata(reply.value());
        if (next.isEmpty()) {
            if (!reply.isError() || validatedVersion_ != version
                || reply.error().type() == QDBusError::UnknownObject) {
                emit expired();
                return;
            }
        } else {
            validatedVersion_ = version;
            menu_.setPath(menuPath(reply.value()));
            if (next != data_) {
                const bool first = !ready();
                data_ = next;
                emit changed(first);
            }
        }
        if (dirty_) {
            dirty_ = false;
            invalidate();
        }
    });
}

bool TrayItem::activate(int x, int y, bool context) const
{
    if (!usable() || (context ? data_.value(QStringLiteral("HasMenu")).toBool()
                              : data_.value(QStringLiteral("ItemIsMenu")).toBool()))
        return false;
    // Never route a queued click to a replacement owner of a well-known name.
    const auto method = context ? QStringLiteral("ContextMenu") : QStringLiteral("Activate");
    auto call = QDBusMessage::createMethodCall(owner, path, itemInterface, method);
    call.setAutoStartService(false);
    call << x << y;
    return bus_.send(call);
}
} // namespace HyprShelld
