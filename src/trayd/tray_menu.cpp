#include "tray_menu.h"
#include "tray_item.h"

#include <QDateTime>
#include <QDBusArgument>
#include <QDBusPendingCallWatcher>
#include <QDBusVariant>
#include <QUuid>

#include <utility>

namespace HyprShelld {
namespace {
const QString menuInterface = QStringLiteral("com.canonical.dbusmenu");
const QString nodeSignature = QStringLiteral("(ia{sv}av)");
const QStringList menuSignals = {QStringLiteral("LayoutUpdated"), QStringLiteral("ItemsPropertiesUpdated")};
const QStringList fields = {QStringLiteral("label"), QStringLiteral("visible"), QStringLiteral("enabled"),
    QStringLiteral("type"), QStringLiteral("toggle-type"), QStringLiteral("toggle-state"),
    QStringLiteral("children-display"), QStringLiteral("accessible-desc")};

QString labelFor(const QVariantMap &values)
{
    auto label = values.value(QStringLiteral("label"));
    if (label.metaType().id() != QMetaType::QString || label.toString().trimmed().isEmpty())
        label = values.value(QStringLiteral("accessible-desc"));
    if (label.metaType().id() != QMetaType::QString)
        return {};

    // DBusMenu uses a single underscore for mnemonics and a pair for a literal underscore.
    const auto text = label.toString().left(512);
    QString output;
    for (int i = 0; i < text.size(); ++i) {
        const auto ch = text.at(i);
        if (ch == u'_' && i + 1 < text.size()) {
            if (text.at(i + 1) != u'_')
                continue;
            ++i;
        }
        if (ch.category() != QChar::Other_Control && ch.category() != QChar::Other_Format)
            output.append(ch);
    }
    return output.simplified();
}

bool flag(const QVariantMap &properties, const QString &name)
{
    const auto value = properties.constFind(name);
    return value == properties.cend() || (value->metaType().id() == QMetaType::Bool && value->toBool());
}

bool readPage(const QDBusMessage &reply, int parent, QVariantList &entries,
              QSet<int> &actions, QSet<int> &submenus)
{
    if (reply.type() != QDBusMessage::ReplyMessage || reply.signature() != QStringLiteral("u(ia{sv}av)"))
        return false;
    const auto root = reply.arguments().at(1).value<QDBusArgument>();
    if (root.currentSignature() != nodeSignature)
        return false;
    int rootId;
    QVariantMap rootProperties;
    root.beginStructure();
    root >> rootId >> rootProperties;
    if (rootId != parent || !flag(rootProperties, QStringLiteral("visible"))
        || !flag(rootProperties, QStringLiteral("enabled")))
        return false;

    // Only decode one level of the application's tree, even if the exporter
    // ignored the requested depth. Children are fetched when opened.
    root.beginArray();
    QSet<int> seen;
    while (!root.atEnd()) {
        if (seen.size() >= 256 || entries.size() >= 128)
            return false;
        QDBusVariant value;
        root >> value;
        if (value.variant().metaType() != QMetaType::fromType<QDBusArgument>())
            return false;
        const auto row = value.variant().value<QDBusArgument>();
        if (row.currentSignature() != nodeSignature)
            return false;
        int id;
        QVariantMap props;
        row.beginStructure();
        row >> id >> props;
        row.beginArray();
        const bool children = !row.atEnd()
            || props.value(QStringLiteral("children-display")).toString() == QStringLiteral("submenu");
        row.endArray();
        row.endStructure();
        if (!id || id == parent || seen.contains(id))
            return false;
        seen.insert(id);
        if (!flag(props, QStringLiteral("visible")))
            continue;
        const auto label = labelFor(props);
        const bool separator = props.value(QStringLiteral("type")).toString() == QStringLiteral("separator");
        if (!separator && label.isEmpty())
            continue;
        const bool enabled = !separator && flag(props, QStringLiteral("enabled"));
        auto toggle = props.value(QStringLiteral("toggle-type")).toString();
        if (toggle != QStringLiteral("checkmark") && toggle != QStringLiteral("radio"))
            toggle.clear();
        const auto state = props.value(QStringLiteral("toggle-state"));
        const int checked = state.metaType().id() == QMetaType::Int && (state.toInt() == 0 || state.toInt() == 1)
            ? state.toInt() : -1;
        entries.append(QVariantMap{
            {QStringLiteral("Id"), id}, {QStringLiteral("Label"), label},
            {QStringLiteral("Enabled"), enabled}, {QStringLiteral("Separator"), separator},
            {QStringLiteral("HasChildren"), !separator && children},
            {QStringLiteral("ToggleType"), toggle}, {QStringLiteral("ToggleState"), checked}
        });
        if (enabled) {
            if (children)
                submenus.insert(id);
            else
                actions.insert(id);
        }
    }
    root.endArray();
    root.endStructure();
    return true;
}
} // namespace

TrayMenu::TrayMenu(TrayItem &item, const QDBusConnection &bus)
    : item_(item), bus_(bus)
{
}

TrayMenu::~TrayMenu()
{
    finish();
}

QDBusMessage TrayMenu::call(const QString &method) const
{
    auto call = QDBusMessage::createMethodCall(item_.owner, path_, menuInterface, method);
    call.setAutoStartService(false);
    return call;
}

void TrayMenu::clearPage()
{
    revision_.clear();
    actions_.clear();
    submenus_.clear();
}

void TrayMenu::setPath(const QString &path)
{
    if (path_ == path)
        return;
    const bool replacing = available();
    finish();
    clearPage();
    parents_.clear();
    for (const auto &name : menuSignals) {
        if (replacing)
            bus_.disconnect(item_.owner, path_, menuInterface, name, this, SLOT(invalidate(QDBusMessage)));
        if (!path.isEmpty())
            bus_.connect(item_.owner, path, menuInterface, name, this, SLOT(invalidate(QDBusMessage)));
    }
    path_ = path;
    if (replacing)
        emit changed();
}

void TrayMenu::invalidate(const QDBusMessage &signal)
{
    if (signal.path() != path_ || signal.service() != item_.owner)
        return;
    clearPage();
    if (pending_) {
        dirty_ = true;
        return;
    }
    emit changed();
}

void TrayMenu::finish(QVariantMap page)
{
    if (pending_) {
        pending_->disconnect(this);
        pending_->deleteLater();
        pending_ = nullptr;
    }
    if (auto reply = std::exchange(reply_, {}))
        reply(std::move(page));
}

void TrayMenu::open(int parent, std::function<void(QVariantMap)> reply)
{
    // Only open a displayed, enabled submenu, refresh the current page or go
    // back to an ancestor. AboutToShow can itself cause application work.
    const auto index = parents_.indexOf(parent);
    if (!available() || !item_.usable()
        || (parent && index < 0 && (!submenus_.contains(parent) || parents_.size() >= 16))) {
        reply({});
        return;
    }
    finish();
    if (!parent)
        parents_ = {0};
    else if (index >= 0)
        parents_.resize(index + 1);
    else
        parents_.append(parent);
    clearPage();
    reply_ = std::move(reply);
    auto about = call(QStringLiteral("AboutToShow"));
    about << parent;
    pending_ = new QDBusPendingCallWatcher(bus_.asyncCall(about, 500), this);
    connect(pending_, &QDBusPendingCallWatcher::finished, this, [this] {
        pending_->deleteLater();
        pending_ = nullptr;
        // Some exporters omit AboutToShow. GetLayout is authoritative either way.
        getLayout(false);
    });
}

void TrayMenu::getLayout(bool retry)
{
    if (!item_.usable()) {
        finish();
        return;
    }
    dirty_ = false;
    auto request = call(QStringLiteral("GetLayout"));
    request << parents_.constLast() << 1 << fields;
    pending_ = new QDBusPendingCallWatcher(bus_.asyncCall(request, 1000), this);
    connect(pending_, &QDBusPendingCallWatcher::finished, this, [this, retry] {
        const auto response = pending_->reply();
        pending_->deleteLater();
        pending_ = nullptr;
        if (dirty_ && !retry) {
            getLayout(true);
            return;
        }
        QVariantList entries;
        QSet<int> actions, submenus;
        if (dirty_ || !item_.usable()
            || !readPage(response, parents_.constLast(), entries, actions, submenus)) {
            finish();
            return;
        }
        revision_ = QUuid::createUuid().toString(QUuid::WithoutBraces);
        actions_ = std::move(actions);
        submenus_ = std::move(submenus);
        finish({{QStringLiteral("Revision"), revision_}, {QStringLiteral("Entries"), entries}});
    });
}

bool TrayMenu::activate(const QString &revision, int id)
{
    if (revision.isEmpty() || revision != revision_ || !actions_.contains(id) || !item_.usable())
        return false;
    clearPage();
    parents_.clear();
    auto event = call(QStringLiteral("Event"));
    event << id << QStringLiteral("clicked") << QVariant::fromValue(QDBusVariant(0))
          << static_cast<quint32>(QDateTime::currentMSecsSinceEpoch());
    return bus_.send(event);
}

} // namespace HyprShelld
