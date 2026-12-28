#include "audio_endpoint.h"

#include <QDBusMetaType>
#include <QRegularExpression>
#include <QUuid>

#include <algorithm>
#include <limits>
#include <utility>

namespace HyprShelld {
namespace {
constexpr int initialDelay = 250;
constexpr int maximumDelay = 5000;
constexpr int maximumRequests = 32;
constexpr int maximumDevices = 128;
constexpr int maximumLabelLength = 96;

QString deviceLabel(const char *name, const char *description)
{
    static const QRegularExpression unsafe(QStringLiteral(R"([\p{Cc}\p{Cf}\p{Zl}\p{Zp}<>])"));
    auto label = QString::fromUtf8(description);
    // Pulse may synthesize a description from an internal device name.
    if (label.contains(QString::fromUtf8(name)))
        return {};
    return label.replace(unsafe, QStringLiteral(" ")).simplified();
}

QString shortenedLabel(const QString &label, const QString &suffix = {})
{
    auto text = label.left(maximumLabelLength - suffix.size());
    if (!text.isEmpty() && text.back().isHighSurrogate())
        text.chop(1);
    return text.trimmed() + suffix;
}
}

uint AudioEndpoint::DefaultDevice::percent() const
{
    if (!available())
        return 0;
    return (quint64(pa_cvolume_max(&levels)) * 100 + PA_VOLUME_NORM / 2) / PA_VOLUME_NORM;
}

double AudioEndpoint::DefaultDevice::decibels() const
{
    if (!supportsDecibels)
        return 0.0;
    const auto volume = pa_cvolume_max(&levels);
    return volume == PA_VOLUME_MUTED ? -std::numeric_limits<double>::infinity() : pa_sw_volume_to_dB(volume);
}

AudioEndpoint::AudioEndpoint(const QDBusConnection &bus, Direction direction, AudioPreferences &preferences)
    : input_(direction == Direction::Input), preferences_(preferences),
      cards_(input_ ? nullptr : std::make_unique<AudioCards>(bus, preferences)),
      mono_(input_ ? nullptr : std::make_unique<AudioMono>(bus, preferences)),
      playback_(input_ ? nullptr : std::make_unique<PlaybackMixer>(bus)), bus_(bus)
{
    qDBusRegisterMetaType<QList<QVariantMap>>();
    connect(&preferences_, &AudioPreferences::changed, this, &AudioEndpoint::devicesChanged);
    reconnect_.setSingleShot(true);
    connect(&reconnect_, &QTimer::timeout, this, &AudioEndpoint::connectBackend);
    deadline_.setSingleShot(true);
    deadline_.setInterval(3000);
    connect(&deadline_, &QTimer::timeout, this, &AudioEndpoint::retry);
    selectionDeadline_.setSingleShot(true);
    selectionDeadline_.setInterval(2000);
    connect(&selectionDeadline_, &QTimer::timeout, this, [this] {
        // Disconnect if an outstanding Pulse callback could still complete a
        // timed-out request. Otherwise retain the last confirmed route.
        if (deadline_.isActive()) {
            retry();
            return;
        }
        while (!pending_.isEmpty())
            complete(false);
        refresh();
    });
}

AudioEndpoint::~AudioEndpoint()
{
    disconnectBackend();
    if (loop_)
        pa_glib_mainloop_free(loop_);
}

bool AudioEndpoint::start(const QString &path)
{
    loop_ = pa_glib_mainloop_new(nullptr);
    if (!loop_ || !bus_.registerObject(path, this,
            QDBusConnection::ExportScriptableSlots | QDBusConnection::ExportScriptableSignals))
        return false;
    connectBackend();
    return true;
}

void AudioEndpoint::connectBackend()
{
    context_ = pa_context_new(pa_glib_mainloop_get_api(loop_), input_ ? "HyprShelld Microphone" : "HyprShelld Audio");
    if (!context_) {
        retry();
        return;
    }
    deadline_.start();
    pa_context_set_state_callback(context_, contextChanged, this);
    if (pa_context_connect(context_, nullptr, PA_CONTEXT_NOAUTOSPAWN, nullptr) < 0 && context_)
        retry();
}

void AudioEndpoint::disconnectBackend()
{
    if (playback_) {
        playback_->setContext(nullptr);
        cards_->setContext(nullptr);
        mono_->setContext(nullptr);
    }
    deadline_.stop();
    if (context_) {
        pa_context_set_state_callback(context_, nullptr, nullptr);
        pa_context_set_subscribe_callback(context_, nullptr, nullptr);
        pa_context_disconnect(context_);
        pa_context_unref(context_);
        context_ = nullptr;
    }
    dirty_ = false;
    if (!serverName_.isEmpty()) {
        serverName_.clear();
        emit devicesChanged();
    }
}

void AudioEndpoint::retry()
{
    routeRecoveryAttempts_ = 0;
    disconnectBackend();
    publish({}, {});
    while (!pending_.isEmpty())
        complete(false);
    reconnect_.start(std::clamp(reconnect_.interval() * 2, initialDelay, maximumDelay));
}

void AudioEndpoint::track(pa_operation *operation)
{
    if (!operation) {
        retry();
        return;
    }
    pa_operation_unref(operation);
    deadline_.start();
}

void AudioEndpoint::contextChanged(pa_context *context, void *data)
{
    auto &self = *static_cast<AudioEndpoint *>(data);
    if (context != self.context_)
        return;
    const auto state = pa_context_get_state(context);
    if (state == PA_CONTEXT_READY) {
        pa_context_set_subscribe_callback(context, backendChanged, data);
        const auto mask = pa_subscription_mask_t(PA_SUBSCRIPTION_MASK_SERVER
            | (self.input_ ? PA_SUBSCRIPTION_MASK_SOURCE : PA_SUBSCRIPTION_MASK_SINK | PA_SUBSCRIPTION_MASK_SINK_INPUT | PA_SUBSCRIPTION_MASK_CARD));
        self.track(pa_context_subscribe(context, mask, subscribed, data));
    } else if (!PA_CONTEXT_IS_GOOD(state)) {
        self.retry();
    }
}

void AudioEndpoint::subscribed(pa_context *context, int success, void *data)
{
    auto &self = *static_cast<AudioEndpoint *>(data);
    if (context != self.context_)
        return;
    if (!success) {
        self.retry();
        return;
    }
    self.deadline_.stop();
    self.reconnect_.setInterval(0);
    if (self.playback_) {
        self.playback_->setContext(context);
        self.cards_->setContext(context);
        self.mono_->setContext(context);
    }
    self.refresh();
}

void AudioEndpoint::backendChanged(pa_context *context, pa_subscription_event_type_t event,
                                  uint32_t index, void *data)
{
    auto &self = *static_cast<AudioEndpoint *>(data);
    if (context != self.context_)
        return;
    if ((event & PA_SUBSCRIPTION_EVENT_FACILITY_MASK) == PA_SUBSCRIPTION_EVENT_SINK_INPUT && self.playback_) {
        self.playback_->streamChanged(pa_subscription_event_type_t(event & PA_SUBSCRIPTION_EVENT_TYPE_MASK), index);
        return;
    }
    if ((event & PA_SUBSCRIPTION_EVENT_FACILITY_MASK) == PA_SUBSCRIPTION_EVENT_CARD && self.cards_) {
        self.cards_->invalidate(pa_subscription_event_type_t(event & PA_SUBSCRIPTION_EVENT_TYPE_MASK), index);
        return;
    }
    const auto facility = self.input_ ? PA_SUBSCRIPTION_EVENT_SOURCE : PA_SUBSCRIPTION_EVENT_SINK;
    if ((event & PA_SUBSCRIPTION_EVENT_FACILITY_MASK) == facility
            && (event & PA_SUBSCRIPTION_EVENT_TYPE_MASK) == PA_SUBSCRIPTION_EVENT_REMOVE) {
        // Retire the token immediately, even if the next scan sees a replacement
        // with the same Pulse index and name.
        auto devices = self.devices_;
        if (devices.removeIf([index](const Device &device) { return device.index == index; }))
            self.publish(self.current_.index == index ? DefaultDevice{} : self.current_, std::move(devices));
    }
    self.refresh();
}

// Serialize snapshots and writes. If a subscription fires during a lookup,
// discard the stale result before it can drive the OSD or the next adjustment.
void AudioEndpoint::refresh()
{
    if (deadline_.isActive()) {
        dirty_ = true;
        return;
    }
    dirty_ = false;
    snapshot_ = {};
    discovered_.clear();
    mutedInputs_.clear();
    track(pa_context_get_server_info(context_, receivedServer, this));
}

void AudioEndpoint::receivedServer(pa_context *context, const pa_server_info *info, void *data)
{
    auto &self = *static_cast<AudioEndpoint *>(data);
    if (context != self.context_)
        return;
    if (!info) {
        self.retry();
        return;
    }
    if (!self.input_) {
        static const QRegularExpression unsafe(QStringLiteral(R"([\p{Cc}\p{Cf}\p{Zl}\p{Zp}<>])"));
        auto name = shortenedLabel(QString::fromUtf8(info->server_name).replace(unsafe, QStringLiteral(" ")).simplified());
        if (name.isEmpty())
            name = tr("Pulse-compatible server");
        if (self.serverName_ != name) {
            self.serverName_ = name;
            emit self.devicesChanged();
        }
    }
    self.defaultName_ = self.input_ ? info->default_source_name : info->default_sink_name;
    self.track(self.input_ ? pa_context_get_source_info_list(context, receivedInput, data)
                           : pa_context_get_sink_info_list(context, receivedOutput, data));
}

void AudioEndpoint::collectDevice(uint32_t index, const char *name, const char *description,
                                  const pa_cvolume &volume, bool muted, bool supportsDecibels,
                                  const pa_proplist *properties, const char *driver)
{
    if (!name || !*name || index == PA_INVALID_INDEX || !pa_cvolume_valid(&volume))
        return;
    const bool selected = defaultName_ == name;
    if (discovered_.size() >= maximumDevices) {
        if (!selected)
            return;
        discovered_.removeLast();
    }

    const auto previous = std::ranges::find(std::as_const(devices_), index, &Device::index);
    const auto token = previous != devices_.cend() && previous->name == name
        ? previous->token : QUuid::createUuid().toString(QUuid::WithoutBraces);
    auto displayName = deviceLabel(name, description);
    if (displayName.isEmpty())
        displayName = input_ ? tr("Microphone") : tr("Audio output");
    auto label = shortenedLabel(displayName);
    for (int n = 2; std::ranges::contains(discovered_, label, &Device::label); ++n)
        label = shortenedLabel(displayName, QStringLiteral(" (%1)").arg(n));
    const auto property = [properties](const char *key) {
        return QByteArrayView(pa_proplist_gets(properties, key));
    };
    const auto deviceClass = property(PA_PROP_DEVICE_CLASS);
    const QByteArrayView module(driver);
    const bool softwareDevice = property("node.virtual") == "true" || deviceClass == "filter"
        || deviceClass == "abstract" || property("factory.name") == "support.null-audio-sink"
        || property("device.api") == "jack" || module.startsWith("module-null-")
        || module.startsWith("module-jack-") || module.startsWith("module-remap-")
        || module.startsWith("module-combine-") || module.startsWith("module-virtual-");
    discovered_.append({index, name, token, label, AudioPreferences::key(input_ ? "source" : "sink", name), softwareDevice});
    if (input_ && muted)
        mutedInputs_.insert(index);
    if (selected)
        snapshot_ = {index, token, volume, muted, supportsDecibels};
}

void AudioEndpoint::receivedOutput(pa_context *context, const pa_sink_info *info, int end, void *data)
{
    auto &self = *static_cast<AudioEndpoint *>(data);
    if (context != self.context_)
        return;
    if (end)
        self.finishScan(end);
    else if (info && !self.dirty_)
        self.collectDevice(info->index, info->name, info->description, info->volume, info->mute != 0,
                           info->flags & PA_SINK_DECIBEL_VOLUME, info->proplist, info->driver);
}

void AudioEndpoint::receivedInput(pa_context *context, const pa_source_info *info, int end, void *data)
{
    auto &self = *static_cast<AudioEndpoint *>(data);
    if (context != self.context_)
        return;
    if (end)
        self.finishScan(end);
    else if (info && !self.dirty_ && info->monitor_of_sink == PA_INVALID_INDEX)
        self.collectDevice(info->index, info->name, info->description, info->volume, info->mute != 0,
                           info->flags & PA_SOURCE_DECIBEL_VOLUME, info->proplist, info->driver);
}

void AudioEndpoint::finishScan(int end)
{
    if (end < 0) {
        retry();
        return;
    }
    deadline_.stop();
    if (dirty_) {
        refresh();
        return;
    }
    // A PipeWire-Pulse client connected before the policy metadata appeared
    // can keep receiving the unresolved alias even after fresh clients see a
    // real default. Reopen before issuing the first tokens for these devices.
    // A selected monitor has a concrete name and remains intentionally absent.
    if (devices_.isEmpty() && !discovered_.isEmpty() && !snapshot_.available() && pending_.isEmpty()
            && defaultName_ == (input_ ? "@DEFAULT_SOURCE@" : "@DEFAULT_SINK@")
            && routeRecoveryAttempts_ < 2) {
        ++routeRecoveryAttempts_;
        disconnectBackend();
        reconnect_.start(routeRecoveryAttempts_ == 1 ? initialDelay : 1000);
        return;
    }
    publish(snapshot_, std::move(discovered_));
    applyNext();
}

void AudioEndpoint::publish(const DefaultDevice &device, QList<Device> devices)
{
    const bool sameDevice = current_.token == device.token;
    const bool listChanged = !sameDevice || devices_ != devices;
    const bool changed = !sameDevice || current_.percent() != device.percent() || current_.muted != device.muted;
    const double gain = device.decibels();
    const bool gainChanged = current_.supportsDecibels != device.supportsDecibels || current_.decibels() != gain;
    // A zero-volume frame has no proportions. Retain the most recent
    // balance only while the same device and channel count are present.
    if (!sameDevice || device.levels.channels != current_.levels.channels
            || (device.available() && pa_cvolume_max(&device.levels) > 0))
        balance_ = device.levels;
    current_ = device;
    devices_ = std::move(devices);
    if (listChanged)
        emit devicesChanged();
    if (gainChanged)
        emit decibelsChanged(device.supportsDecibels, gain);
    if (changed)
        emit stateChanged(device.available(), device.percent(), device.muted, sameDevice && device.available());
}

void AudioEndpoint::state(bool &available, uint &level, bool &muted) const
{
    available = current_.available();
    level = current_.percent();
    muted = current_.muted;
}

void AudioEndpoint::decibels(bool &supported, double &gain) const
{
    supported = current_.supportsDecibels;
    gain = current_.decibels();
}

const AudioEndpoint::Device *AudioEndpoint::findDevice(const QString &token) const
{
    const auto device = std::ranges::find(devices_, token, &Device::token);
    return device != devices_.cend() ? &*device : nullptr;
}

bool AudioEndpoint::visible(const Device &device) const
{
    return (preferences_.showVirtual() || !device.virtualDevice)
        && !preferences_.device(device.key).value(QStringLiteral("hidden")).toBool();
}

void AudioEndpoint::devices(QStringList &tokens, QStringList &labels, QString &selected) const
{
    for (const auto &device : devices_) {
        if (!visible(device))
            continue;
        tokens.append(device.token);
        const auto alias = preferences_.device(device.key).value(QStringLiteral("alias")).toString();
        const auto base = alias.isEmpty() ? device.label : alias;
        auto label = base;
        for (int n = 2; labels.contains(label); ++n)
            label = shortenedLabel(base, QStringLiteral(" (%1)").arg(n));
        labels.append(label);
    }
    // Hiding a row never reroutes the device or changes the slider's identity.
    selected = current_.token;
}

QList<QVariantMap> AudioEndpoint::deviceSettings() const
{
    QList<QVariantMap> rows;
    for (const auto &device : devices_) {
        const auto settings = preferences_.device(device.key);
        rows.append({{QStringLiteral("token"), device.token}, {QStringLiteral("originalName"), device.label},
                     {QStringLiteral("selected"), device.token == current_.token},
                     {QStringLiteral("alias"), settings.value(QStringLiteral("alias")).toString()},
                     {QStringLiteral("hidden"), settings.value(QStringLiteral("hidden")).toBool()},
                     {QStringLiteral("maximum"), uint(settings.value(QStringLiteral("maximum")).toInt(100))},
                     {QStringLiteral("virtualDevice"), device.virtualDevice}});
    }
    return rows;
}

bool AudioEndpoint::setPreference(const QString &token, const QString &field, const QJsonValue &value)
{
    const auto *device = findDevice(token);
    if (!device) {
        sendErrorReply(QDBusError::InvalidArgs, tr("Unknown audio device."));
        return false;
    }
    if (!preferences_.setDeviceValue(device->key, field, value)) {
        sendErrorReply(QDBusError::Failed, tr("Could not save audio device preferences."));
        return false;
    }
    return true;
}

void AudioEndpoint::setDeviceAlias(const QString &token, const QString &alias)
{
    const auto name = alias.trimmed();
    if (!AudioPreferences::validAlias(alias)) {
        sendErrorReply(QDBusError::InvalidArgs, tr("Use a plain device name of up to 96 characters."));
        return;
    }
    setPreference(token, QStringLiteral("alias"), name.isEmpty() ? QJsonValue(QJsonValue::Undefined) : QJsonValue(name));
}

void AudioEndpoint::setDeviceHidden(const QString &token, bool hidden)
{
    setPreference(token, QStringLiteral("hidden"), hidden ? QJsonValue(true) : QJsonValue(QJsonValue::Undefined));
}

void AudioEndpoint::setShowVirtual(bool show)
{
    if (!preferences_.setShowVirtual(show))
        sendErrorReply(QDBusError::Failed, tr("Could not save audio device preferences."));
}

uint AudioEndpoint::outputMaximum() const
{
    const auto *device = findDevice(current_.token);
    return !input_ && device ? preferences_.device(device->key).value(QStringLiteral("maximum")).toInt(100) : 100;
}

void AudioEndpoint::setOutputMaximum(const QString &token, uint maximum)
{
    if (maximum < 100 || maximum > 200 || maximum % 5 != 0) {
        sendErrorReply(QDBusError::InvalidArgs, tr("Choose a maximum between 100 and 200 in five-point steps."));
        return;
    }
    const bool lowerLevel = !token.isEmpty() && current_.token == token && current_.percent() > maximum;
    if (lowerLevel && pending_.size() >= maximumRequests) {
        sendErrorReply(QDBusError::LimitsExceeded, tr("Too many pending audio changes."));
        return;
    }
    if (!setPreference(token, QStringLiteral("maximum"), maximum == 100
            ? QJsonValue(QJsonValue::Undefined) : QJsonValue(int(maximum))))
        return;
    if (lowerLevel)
        enqueue(Change::Limit, int(maximum));
}

void AudioEndpoint::selectDevice(const QString &token)
{
    const auto *device = findDevice(token);
    if (!device) {
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("Unknown audio device."));
        return;
    }
    enqueue(Change::Select, 0, token);
}

void AudioEndpoint::setLevel(uint level)
{
    if (level > outputMaximum()) {
        sendErrorReply(QDBusError::InvalidArgs, tr("Level exceeds the current device maximum."));
        return;
    }
    enqueue(Change::Level, int(level));
}

void AudioEndpoint::adjustLevel(int delta)
{
    if (delta == 0 || delta < -100 || delta > 100) {
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("Adjust by 1 to 100 percentage points."));
        return;
    }
    enqueue(Change::Adjust, delta);
}

void AudioEndpoint::setMuted(bool muted)
{
    enqueue(Change::Mute, muted);
}

void AudioEndpoint::toggleMute()
{
    enqueue(Change::Toggle);
}

void AudioEndpoint::enqueue(Change change, int value, const QString &token)
{
    if (change != Change::Select && !current_.available()) {
        sendErrorReply(QDBusError::Failed, QStringLiteral("No audio device is available."));
        return;
    }
    if (pending_.size() >= maximumRequests) {
        sendErrorReply(QDBusError::LimitsExceeded, QStringLiteral("Too many pending audio changes."));
        return;
    }
    setDelayedReply(true);
    pending_.enqueue({message(), change == Change::Select ? token : current_.token,
                      change, value, input_ && current_.muted});
    if (pending_.size() == 1) {
        if (change == Change::Select)
            selectionDeadline_.start();
        refresh();
    }
}

void AudioEndpoint::applyNext()
{
    while (!pending_.isEmpty()) {
        auto &request = pending_.head();
        if (request.change == Change::Select) {
            const auto device = std::ranges::find(std::as_const(devices_), request.token, &Device::token);
            if (device == devices_.cend()) {
                complete(false);
                continue;
            }
            if (request.acknowledged) {
                if (current_.token != request.token)
                    return;
                // Another mixer can change mute independently during routing.
                complete(!request.preserveMute || current_.muted);
                continue;
            }
            if (!selectionDeadline_.isActive())
                selectionDeadline_.start();
            // Muting a destination and changing the default are separate sound
            // server operations. Verify its mute before exposing it as default.
            request.preserveMute = request.preserveMute
                || (input_ && (current_.muted || mutedInputs_.contains(device->index)));
            if (request.preserveMute && !mutedInputs_.contains(device->index)) {
                if (!protectionRequested_) {
                    protectionRequested_ = true;
                    track(pa_context_set_source_mute_by_index(context_, device->index, true, protectionFinished, this));
                }
                return;
            }
            track(input_ ? pa_context_set_default_source(context_, device->name.constData(), writeFinished, this)
                         : pa_context_set_default_sink(context_, device->name.constData(), writeFinished, this));
            return;
        }
        if (request.token != current_.token) {
            complete(false);
            continue;
        }
        if (request.acknowledged) {
            // finishScan has published the post-write state for this device.
            complete(true);
            continue;
        }

        if (request.change == Change::Mute || request.change == Change::Toggle) {
            const bool muted = request.change == Change::Toggle ? !current_.muted : bool(request.value);
            track(input_ ? pa_context_set_source_mute_by_index(context_, current_.index, muted, writeFinished, this)
                         : pa_context_set_sink_mute_by_index(context_, current_.index, muted, writeFinished, this));
        } else {
            int target = request.value;
            const auto maximum = int(outputMaximum());
            if (request.change == Change::Limit) {
                if (current_.percent() <= uint(maximum)) {
                    complete(true);
                    continue;
                }
                target = maximum;
            } else if (request.change == Change::Level && target > maximum) {
                complete(false);
                continue;
            } else if (request.change == Change::Adjust) {
                const int level = int(current_.percent());
                if (target > 0 && level >= maximum) {
                    complete(true);
                    continue;
                }
                target = std::clamp(level + target, 0, maximum);
            }
            auto channels = balance_;
            pa_cvolume_scale(&channels, (unsigned(target) * PA_VOLUME_NORM + 50) / 100);
            track(input_ ? pa_context_set_source_volume_by_index(context_, current_.index, &channels, writeFinished, this)
                         : pa_context_set_sink_volume_by_index(context_, current_.index, &channels, writeFinished, this));
        }
        return;
    }
}

void AudioEndpoint::protectionFinished(pa_context *context, int success, void *data)
{
    auto &self = *static_cast<AudioEndpoint *>(data);
    if (context != self.context_)
        return;
    self.deadline_.stop();
    if (!success)
        self.complete(false);
    self.refresh();
}

void AudioEndpoint::writeFinished(pa_context *context, int success, void *data)
{
    auto &self = *static_cast<AudioEndpoint *>(data);
    if (context != self.context_)
        return;
    self.deadline_.stop();
    // A caller may read GetState as soon as its write returns. Wait for
    // the next stable scan before replying, without replaying the write.
    if (success)
        self.pending_.head().acknowledged = true;
    else
        self.complete(false);
    self.refresh();
}

void AudioEndpoint::complete(bool success)
{
    selectionDeadline_.stop();
    protectionRequested_ = false;
    const auto request = pending_.dequeue().message;
    bus_.send(success ? request.createReply()
                      : request.createErrorReply(QDBusError::Failed, QStringLiteral("Audio device is unavailable.")));
}

} // namespace HyprShelld
