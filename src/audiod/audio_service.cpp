#include "audio_service.h"

#include <algorithm>

namespace HyprShelld {
namespace {
constexpr int initialDelay = 250;
constexpr int maximumDelay = 5000;
constexpr int maximumRequests = 32;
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
    publish({});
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
    if ((event & PA_SUBSCRIPTION_EVENT_FACILITY_MASK) == PA_SUBSCRIPTION_EVENT_SINK) {
        const auto type = event & PA_SUBSCRIPTION_EVENT_TYPE_MASK;
        if (type == PA_SUBSCRIPTION_EVENT_CHANGE && self.current_.available() && self.current_.index != index)
            return;
        if (type == PA_SUBSCRIPTION_EVENT_REMOVE && self.current_.index == index)
            self.publish({});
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
    track(pa_context_get_sink_info_by_name(context_, "@DEFAULT_SINK@", receivedOutput, this));
}

void AudioService::receivedOutput(pa_context *context, const pa_sink_info *info, int end, void *data)
{
    auto &self = *static_cast<AudioService *>(data);
    if (context != self.context_)
        return;
    if (!end) {
        if (info && pa_cvolume_valid(&info->volume))
            self.snapshot_ = {info->index, info->volume, info->mute != 0};
        return;
    }
    self.deadline_.stop();
    if (self.dirty_) {
        self.refresh();
        return;
    }
    self.publish(end > 0 ? self.snapshot_ : Output{});
    self.applyNext();
}

void AudioService::publish(const Output &output)
{
    const bool sameOutput = current_.index == output.index;
    const bool changed = !sameOutput || current_.percent() != output.percent() || current_.muted != output.muted;
    // A zero-volume frame has no proportions. Retain the most recent
    // balance only while the same output and channel count are present.
    if (!sameOutput || output.levels.channels != current_.levels.channels
            || (output.available() && pa_cvolume_max(&output.levels) > 0))
        balance_ = output.levels;
    current_ = output;
    if (changed)
        emit StateChanged(output.available(), output.percent(), output.muted, sameOutput && output.available());
}

void AudioService::GetState(bool &available, uint &volume, bool &muted) const
{
    available = current_.available();
    volume = current_.percent();
    muted = current_.muted;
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

void AudioService::enqueue(Change change, int value)
{
    if (!current_.available()) {
        sendErrorReply(QDBusError::Failed, QStringLiteral("No audio output is available."));
        return;
    }
    if (pending_.size() >= maximumRequests) {
        sendErrorReply(QDBusError::LimitsExceeded, QStringLiteral("Too many pending audio changes."));
        return;
    }
    setDelayedReply(true);
    pending_.enqueue({message(), current_.index, change, value});
    if (pending_.size() == 1)
        refresh();
}

void AudioService::applyNext()
{
    while (!pending_.isEmpty()) {
        const auto &request = pending_.head();
        if (request.output != current_.index) {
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
    self.complete(success != 0);
    self.refresh();
}

void AudioService::complete(bool success)
{
    const auto request = pending_.dequeue().message;
    bus_.send(success ? request.createReply()
                      : request.createErrorReply(QDBusError::Failed, QStringLiteral("Audio output is unavailable.")));
}

} // namespace HyprShelld
