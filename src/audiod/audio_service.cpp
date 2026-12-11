#include "audio_service.h"

#include <QRegularExpression>
#include <QUuid>

#include <algorithm>
#include <utility>

namespace HyprShelld {
namespace {
constexpr int initialDelay = 250;
constexpr int maximumDelay = 5000;
constexpr int maximumRequests = 32;
constexpr int maximumOutputs = 128;
constexpr int maximumLabelLength = 96;

QString outputLabel(const pa_sink_info &info)
{
    static const QRegularExpression unsafe(QStringLiteral(R"([\p{Cc}\p{Cf}\p{Zl}\p{Zp}<>])"));
    auto label = QString::fromUtf8(info.description);
    // Pulse may synthesize a description from an internal device name.
    if (label.contains(QString::fromUtf8(info.name)))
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

uint AudioService::Output::percent() const
{
    if (!available())
        return 0;
    return (quint64(pa_cvolume_max(&levels)) * 100 + PA_VOLUME_NORM / 2) / PA_VOLUME_NORM;
}

AudioService::AudioService(const QDBusConnection &bus)
    : bus_(bus)
{
    reconnect_.setSingleShot(true);
    connect(&reconnect_, &QTimer::timeout, this, &AudioService::connectBackend);
    deadline_.setSingleShot(true);
    deadline_.setInterval(3000);
    connect(&deadline_, &QTimer::timeout, this, &AudioService::retry);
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

AudioService::~AudioService()
{
    disconnectBackend();
    if (loop_)
        pa_glib_mainloop_free(loop_);
}

bool AudioService::start()
{
    loop_ = pa_glib_mainloop_new(nullptr);
    if (!loop_ || !bus_.registerObject(QStringLiteral("/org/hyprshelld/Audio1"), this,
            QDBusConnection::ExportScriptableSlots | QDBusConnection::ExportScriptableSignals)
            || !bus_.registerService(QStringLiteral("org.hyprshelld.Audio1")))
        return false;
    connectBackend();
    return true;
}

void AudioService::connectBackend()
{
    context_ = pa_context_new(pa_glib_mainloop_get_api(loop_), "HyprShelld Audio");
    if (!context_) {
        retry();
        return;
    }
    deadline_.start();
    pa_context_set_state_callback(context_, contextChanged, this);
    if (pa_context_connect(context_, nullptr, PA_CONTEXT_NOAUTOSPAWN, nullptr) < 0 && context_)
        retry();
}

void AudioService::disconnectBackend()
{
    deadline_.stop();
    if (context_) {
        pa_context_set_state_callback(context_, nullptr, nullptr);
        pa_context_set_subscribe_callback(context_, nullptr, nullptr);
        pa_context_disconnect(context_);
        pa_context_unref(context_);
        context_ = nullptr;
    }
    dirty_ = false;
}

void AudioService::retry()
{
    disconnectBackend();
    publish({}, {});
    while (!pending_.isEmpty())
        complete(false);
    reconnect_.start(std::clamp(reconnect_.interval() * 2, initialDelay, maximumDelay));
}

void AudioService::track(pa_operation *operation)
{
    if (!operation) {
        retry();
        return;
    }
    pa_operation_unref(operation);
    deadline_.start();
}

void AudioService::contextChanged(pa_context *context, void *data)
{
    auto &self = *static_cast<AudioService *>(data);
    if (context != self.context_)
        return;
    const auto state = pa_context_get_state(context);
    if (state == PA_CONTEXT_READY) {
        pa_context_set_subscribe_callback(context, backendChanged, data);
        constexpr auto mask = pa_subscription_mask_t(PA_SUBSCRIPTION_MASK_SERVER | PA_SUBSCRIPTION_MASK_SINK);
        self.track(pa_context_subscribe(context, mask, subscribed, data));
    } else if (!PA_CONTEXT_IS_GOOD(state)) {
        self.retry();
    }
}

void AudioService::subscribed(pa_context *context, int success, void *data)
{
    auto &self = *static_cast<AudioService *>(data);
    if (context != self.context_)
        return;
    if (!success) {
        self.retry();
        return;
    }
    self.deadline_.stop();
    self.reconnect_.setInterval(0);
    self.refresh();
}

void AudioService::backendChanged(pa_context *context, pa_subscription_event_type_t event,
                                  uint32_t index, void *data)
{
    auto &self = *static_cast<AudioService *>(data);
    if (context != self.context_)
        return;
    if ((event & PA_SUBSCRIPTION_EVENT_FACILITY_MASK) == PA_SUBSCRIPTION_EVENT_SINK
            && (event & PA_SUBSCRIPTION_EVENT_TYPE_MASK) == PA_SUBSCRIPTION_EVENT_REMOVE) {
        // Retire the token immediately, even if the next scan sees a replacement
        // with the same Pulse index and name.
        auto outputs = self.outputs_;
        if (outputs.removeIf([index](const Device &device) { return device.index == index; }))
            self.publish(self.current_.index == index ? Output{} : self.current_, std::move(outputs));
    }
    self.refresh();
}

// Serialize snapshots and writes. If a subscription fires during a lookup,
// discard the stale result before it can drive the OSD or the next adjustment.
void AudioService::refresh()
{
    if (deadline_.isActive()) {
        dirty_ = true;
        return;
    }
    dirty_ = false;
    snapshot_ = {};
    discovered_.clear();
    track(pa_context_get_server_info(context_, receivedServer, this));
}

void AudioService::receivedServer(pa_context *context, const pa_server_info *info, void *data)
{
    auto &self = *static_cast<AudioService *>(data);
    if (context != self.context_)
        return;
    if (!info) {
        self.retry();
        return;
    }
    self.defaultName_ = info->default_sink_name;
    self.track(pa_context_get_sink_info_list(context, receivedOutput, data));
}

void AudioService::collectOutput(const pa_sink_info &info)
{
    if (!info.name || !*info.name || info.index == PA_INVALID_INDEX || !pa_cvolume_valid(&info.volume))
        return;
    const bool selected = defaultName_ == info.name;
    if (discovered_.size() >= maximumOutputs) {
        if (!selected)
            return;
        discovered_.removeLast();
    }

    const auto previous = std::ranges::find(std::as_const(outputs_), info.index, &Device::index);
    const auto token = previous != outputs_.cend() && previous->name == info.name
        ? previous->token : QUuid::createUuid().toString(QUuid::WithoutBraces);
    auto description = outputLabel(info);
    if (description.isEmpty())
        description = tr("Audio output");
    auto label = shortenedLabel(description);
    for (int n = 2; std::ranges::contains(discovered_, label, &Device::label); ++n)
        label = shortenedLabel(description, QStringLiteral(" (%1)").arg(n));
    discovered_.append({info.index, info.name, token, label});
    if (selected)
        snapshot_ = {info.index, token, info.volume, info.mute != 0};
}

void AudioService::receivedOutput(pa_context *context, const pa_sink_info *info, int end, void *data)
{
    auto &self = *static_cast<AudioService *>(data);
    if (context != self.context_)
        return;
    if (!end) {
        if (info && !self.dirty_)
            self.collectOutput(*info);
        return;
    }
    if (end < 0) {
        self.retry();
        return;
    }
    self.deadline_.stop();
    if (self.dirty_) {
        self.refresh();
        return;
    }
    self.publish(self.snapshot_, std::move(self.discovered_));
    self.applyNext();
}

void AudioService::publish(const Output &output, QList<Device> outputs)
{
    const bool sameOutput = current_.token == output.token;
    const bool outputsChanged = !sameOutput || outputs_ != outputs;
    const bool changed = !sameOutput || current_.percent() != output.percent() || current_.muted != output.muted;
    // A zero-volume frame has no proportions. Retain the most recent
    // balance only while the same output and channel count are present.
    if (!sameOutput || output.levels.channels != current_.levels.channels
            || (output.available() && pa_cvolume_max(&output.levels) > 0))
        balance_ = output.levels;
    current_ = output;
    outputs_ = std::move(outputs);
    if (outputsChanged)
        emit OutputsChanged();
    if (changed)
        emit StateChanged(output.available(), output.percent(), output.muted, sameOutput && output.available());
}

void AudioService::GetState(bool &available, uint &volume, bool &muted) const
{
    available = current_.available();
    volume = current_.percent();
    muted = current_.muted;
}

void AudioService::GetOutputs(QStringList &tokens, QStringList &labels, QString &selected) const
{
    for (const auto &device : outputs_) {
        tokens.append(device.token);
        labels.append(device.label);
    }
    selected = current_.token;
}

void AudioService::SetDefaultOutput(const QString &token)
{
    if (!std::ranges::contains(outputs_, token, &Device::token)) {
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("Unknown audio output."));
        return;
    }
    enqueue(Change::SetDefaultOutput, 0, token);
}

void AudioService::SetVolume(uint volume)
{
    if (volume > 100) {
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("Volume must be between 0 and 100."));
        return;
    }
    enqueue(Change::SetVolume, int(volume));
}

void AudioService::AdjustVolume(int delta)
{
    if (delta == 0 || delta < -100 || delta > 100) {
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("Adjust volume by 1 to 100 percentage points."));
        return;
    }
    enqueue(Change::AdjustVolume, delta);
}

void AudioService::SetMuted(bool muted)
{
    enqueue(Change::SetMuted, muted);
}

void AudioService::ToggleMute()
{
    enqueue(Change::ToggleMute);
}

void AudioService::enqueue(Change change, int value, const QString &token)
{
    if (change != Change::SetDefaultOutput && !current_.available()) {
        sendErrorReply(QDBusError::Failed, QStringLiteral("No audio output is available."));
        return;
    }
    if (pending_.size() >= maximumRequests) {
        sendErrorReply(QDBusError::LimitsExceeded, QStringLiteral("Too many pending audio changes."));
        return;
    }
    setDelayedReply(true);
    pending_.enqueue({message(), change == Change::SetDefaultOutput ? token : current_.token, change, value});
    if (pending_.size() == 1) {
        if (change == Change::SetDefaultOutput)
            selectionDeadline_.start();
        refresh();
    }
}

void AudioService::applyNext()
{
    while (!pending_.isEmpty()) {
        const auto &request = pending_.head();
        if (request.change == Change::SetDefaultOutput) {
            const auto output = std::ranges::find(std::as_const(outputs_), request.token, &Device::token);
            if (output == outputs_.cend()) {
                complete(false);
                continue;
            }
            if (selectionAcknowledged_) {
                if (current_.token != request.token)
                    return;
                complete(true);
                continue;
            }
            if (!selectionDeadline_.isActive())
                selectionDeadline_.start();
            track(pa_context_set_default_sink(context_, output->name.constData(), writeFinished, this));
            return;
        }
        if (request.token != current_.token) {
            complete(false);
            continue;
        }

        if (request.change == Change::SetMuted || request.change == Change::ToggleMute) {
            const bool muted = request.change == Change::ToggleMute ? !current_.muted : bool(request.value);
            track(pa_context_set_sink_mute_by_index(context_, current_.index, muted, writeFinished, this));
        } else {
            int target = request.value;
            if (request.change == Change::AdjustVolume) {
                const int level = int(current_.percent());
                if (target > 0 && level >= 100) {
                    complete(true);
                    continue;
                }
                target = std::clamp(level + target, 0, 100);
            }
            auto channels = balance_;
            pa_cvolume_scale(&channels, (unsigned(target) * PA_VOLUME_NORM + 50) / 100);
            track(pa_context_set_sink_volume_by_index(context_, current_.index, &channels, writeFinished, this));
        }
        return;
    }
}

void AudioService::writeFinished(pa_context *context, int success, void *data)
{
    auto &self = *static_cast<AudioService *>(data);
    if (context != self.context_)
        return;
    self.deadline_.stop();
    // PipeWire-Pulse can acknowledge selection before its policy manager
    // changes the route. Keep later writes queued until a scan confirms it.
    if (success && self.pending_.head().change == Change::SetDefaultOutput)
        self.selectionAcknowledged_ = true;
    else
        self.complete(success != 0);
    self.refresh();
}

void AudioService::complete(bool success)
{
    selectionDeadline_.stop();
    selectionAcknowledged_ = false;
    const auto request = pending_.dequeue().message;
    bus_.send(success ? request.createReply()
                      : request.createErrorReply(QDBusError::Failed, QStringLiteral("Audio output is unavailable.")));
}

} // namespace HyprShelld
