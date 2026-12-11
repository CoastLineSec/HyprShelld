#include "audio_settings_client.h"

#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QRegularExpression>
#include <QSet>

#include <utility>

namespace HyprShelld {
namespace {
const QString output = QStringLiteral("org.hyprshelld.Audio1");
const QString microphone = QStringLiteral("org.hyprshelld.Microphone1");
const QString outputPath = QStringLiteral("/org/hyprshelld/Audio1");
const QString inputPath = QStringLiteral("/org/hyprshelld/Microphone1");

bool validLabel(const QVariant &v, int length, bool allowEmpty = false)
{
    static const QRegularExpression unsafe(QStringLiteral(R"([\p{Cc}\p{Cf}\p{Zl}\p{Zp}<>])"));
    if (v.metaType().id() != QMetaType::QString)
        return false;
    const auto text = v.toString();
    return text.size() <= length && (allowEmpty || !text.trimmed().isEmpty()) && !text.contains(unsafe);
}

bool decodeRows(const QDBusMessage &reply, bool cards, QVariantList &rows)
{
    if (reply.signature() != "aa{sv}")
        return false;
    const auto entries = qdbus_cast<QList<QVariantMap>>(reply.arguments().first());
    if (entries.size() > 128)
        return false;
    QSet<QString> tokens;
    for (const auto &row : entries) {
        const auto token = row.value("token");
        if (!validLabel(token, 128) || tokens.contains(token.toString()))
            return false;
        tokens.insert(token.toString());
        if (cards) {
            if (!validLabel(row.value("label"), 96) || row.value("disabled").typeId() != QMetaType::Bool)
                return false;
        } else {
            const auto maximum = row.value("maximum");
            if (!validLabel(row.value("originalName"), 96) || !validLabel(row.value("alias"), 96, true)
                || row.value("selected").typeId() != QMetaType::Bool || row.value("hidden").typeId() != QMetaType::Bool
                || row.value("virtualDevice").typeId() != QMetaType::Bool || maximum.typeId() != QMetaType::UInt
                || maximum.toUInt() < 100 || maximum.toUInt() > 200 || maximum.toUInt() % 5)
                return false;
        }
        rows.append(row);
    }
    return true;
}
} // namespace

AudioSettingsClient::AudioSettingsClient(QObject *parent)
    : QObject(parent), watcher_(output, bus_, QDBusServiceWatcher::WatchForOwnerChange)
{
    qDBusRegisterMetaType<QList<QVariantMap>>();
    timer_.setSingleShot(true);
    connect(&timer_, &QTimer::timeout, this, &AudioSettingsClient::readSnapshot);
    connect(&watcher_, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &, const QString &owner) {
        ownerObserved_ = true;
        owner_ = owner;
        reset();
    });
    for (const auto &signal : {"DeviceSettingsChanged", "CardsChanged", "MonoChanged"})
        bus_.connect({}, outputPath, output, QLatin1String(signal), this, SLOT(invalidate(QDBusMessage)));
    bus_.connect({}, inputPath, microphone, QStringLiteral("DeviceSettingsChanged"), this, SLOT(invalidate(QDBusMessage)));

    auto query = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"),
        QStringLiteral("/org/freedesktop/DBus"), QStringLiteral("org.freedesktop.DBus"), QStringLiteral("GetNameOwner"));
    query << output;
    auto *lookup = new QDBusPendingCallWatcher(bus_.asyncCall(query, 2000), this);
    connect(lookup, &QDBusPendingCallWatcher::finished, this, [this, lookup] {
        lookup->deleteLater();
        const QDBusPendingReply<QString> reply = *lookup;
        if (!ownerObserved_ && !reply.isError()) {
            owner_ = reply.value();
            reset();
        }
    });
}

void AudioSettingsClient::setActive(bool active)
{
    if (active_ == active)
        return;
    active_ = active;
    reset();
    emit activeChanged();
}

void AudioSettingsClient::reset()
{
    ++generation_;
    timer_.stop();
    reads_ = 0;
    dirty_ = false;
    writing_ = false;
    available_ = false;
    error_.clear();
    snapshot_ = {};
    emit changed();
    schedule();
}

void AudioSettingsClient::invalidate(const QDBusMessage &signal)
{
    if (!owner_.isEmpty() && signal.service() == owner_ && signal.signature().isEmpty())
        schedule();
}

void AudioSettingsClient::refresh()
{
    error_.clear();
    emit changed();
    schedule();
}

void AudioSettingsClient::schedule()
{
    if (!active_ || owner_.isEmpty())
        return;
    if (reads_ || writing_)
        dirty_ = true;
    else if (!timer_.isActive())
        timer_.start(0);
}

QDBusMessage AudioSettingsClient::request(bool input, const QString &method, const QVariantList &args) const
{
    auto msg = QDBusMessage::createMethodCall(owner_, input ? inputPath : outputPath, input ? microphone : output, method);
    msg.setAutoStartService(false);
    msg.setArguments(args);
    return msg;
}

void AudioSettingsClient::readSnapshot()
{
    if (writing_)
        return;
    failed_ = false;
    dirty_ = false;
    candidate_ = {};
    const auto read = [this](Read field, bool input, const QString &method) {
        ++reads_;
        auto *call = new QDBusPendingCallWatcher(bus_.asyncCall(request(input, method), 3000), this);
        connect(call, &QDBusPendingCallWatcher::finished, this, [this, call, field, generation = generation_] {
            call->deleteLater();
            if (generation == generation_)
                receive(field, call->reply());
        });
    };
    read(Read::Outputs, false, QStringLiteral("GetDeviceSettings"));
    read(Read::Inputs, true, QStringLiteral("GetDeviceSettings"));
    read(Read::Cards, false, QStringLiteral("GetCards"));
    read(Read::Virtual, false, QStringLiteral("GetShowVirtualDevices"));
    read(Read::Server, false, QStringLiteral("GetServerName"));
    read(Read::Mono, false, QStringLiteral("GetMono"));
}

void AudioSettingsClient::receive(Read field, const QDBusMessage &reply)
{
    switch (field) {
    case Read::Outputs: failed_ |= !decodeRows(reply, false, candidate_.outputs); break;
    case Read::Inputs: failed_ |= !decodeRows(reply, false, candidate_.inputs); break;
    case Read::Cards: failed_ |= !decodeRows(reply, true, candidate_.cards); break;
    case Read::Server:
        failed_ |= reply.signature() != "s" || !validLabel(reply.arguments().value(0), 128, true);
        candidate_.serverName = reply.arguments().value(0).toString();
        break;
    case Read::Virtual:
        failed_ |= reply.signature() != "b";
        candidate_.showVirtualDevices = reply.arguments().value(0).toBool();
        break;
    case Read::Mono:
        failed_ |= reply.signature() != "bb";
        candidate_.monoAvailable = reply.arguments().value(0).toBool();
        candidate_.monoEnabled = candidate_.monoAvailable && reply.arguments().value(1).toBool();
        break;
    }
    if (--reads_)
        return;
    if (dirty_ || writing_) {
        schedule();
        return;
    }
    if (failed_) {
        snapshot_ = {};
        available_ = false;
        error_ = tr("Could not read audio settings.");
        emit changed();
    } else if (!available_ || snapshot_ != candidate_) {
        if (!available_)
            error_.clear();
        available_ = true;
        snapshot_ = std::move(candidate_);
        emit changed();
    }
}

bool AudioSettingsClient::write(bool input, const QString &method, const QVariantList &args)
{
    if (!active_ || !available_ || writing_ || owner_.isEmpty())
        return false;
    writing_ = true;
    error_.clear();
    emit changed();
    auto *call = new QDBusPendingCallWatcher(bus_.asyncCall(request(input, method, args), 6000), this);
    connect(call, &QDBusPendingCallWatcher::finished, this, [this, call, generation = generation_] {
        call->deleteLater();
        if (generation != generation_)
            return;
        writing_ = false;
        if (call->isError() || !call->reply().signature().isEmpty())
            error_ = tr("Could not apply this audio setting. Check the device and try again.");
        emit changed();
        schedule();
    });
    return true;
}

bool AudioSettingsClient::setDeviceAlias(bool input, const QString &token, const QString &alias)
{
    return write(input, QStringLiteral("SetDeviceAlias"), {token, alias});
}

bool AudioSettingsClient::setDeviceHidden(bool input, const QString &token, bool hidden)
{
    return write(input, QStringLiteral("SetDeviceHidden"), {token, hidden});
}

bool AudioSettingsClient::setOutputMaximum(const QString &token, int maximum)
{
    return maximum >= 100 && maximum <= 200 && maximum % 5 == 0
        && write(false, QStringLiteral("SetOutputMaximum"), {token, uint(maximum)});
}

bool AudioSettingsClient::setShowVirtualDevices(bool show)
{
    return write(false, QStringLiteral("SetShowVirtualDevices"), {show});
}

bool AudioSettingsClient::setCardEnabled(const QString &token, bool enabled)
{
    return write(false, QStringLiteral("SetCardEnabled"), {token, enabled});
}

bool AudioSettingsClient::setMonoEnabled(bool enabled)
{
    return monoAvailable() && write(false, QStringLiteral("SetMono"), {enabled});
}

} // namespace HyprShelld
