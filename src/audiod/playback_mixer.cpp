#include "playback_mixer.h"

#include <QDBusMetaType>
#include <QRegularExpression>
#include <QSet>
#include <QUuid>

#include <algorithm>
#include <cstring>
#include <utility>

namespace HyprShelld {
namespace {
constexpr int maxStreams = 512;
constexpr int maxApplications = 128;
constexpr int maxRequests = 32;
constexpr int requestTimeoutMs = 1500;

QByteArray groupKey(const pa_sink_input_info &stream)
{
    const char *id = pa_proplist_gets(stream.proplist, PA_PROP_APPLICATION_ID);
    if (id && *id && strnlen(id, 256) < 256) {
        const QByteArray value(id);
        if (std::ranges::all_of(value, [](char c) {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')
                || c == '.' || c == '-' || c == '_';
        }))
            return "app:" + value;
    }
    return "client:" + QByteArray::number(stream.client);
}

QString appLabel(pa_proplist *properties)
{
    const char *name = pa_proplist_gets(properties, PA_PROP_APPLICATION_NAME);
    if (name && strnlen(name, 385) < 385) {
        static const QRegularExpression unsafe(QStringLiteral(R"([\p{Cc}\p{Cf}\p{Zl}\p{Zp}<>/\\])"));
        const auto label = QString::fromUtf8(name).simplified();
        if (!label.isEmpty() && label.size() <= 80 && !label.contains(unsafe))
            return label;
    }
    return PlaybackMixer::tr("Application");
}

QVariantList emptyList()
{
    return {QStringList{}, QStringList{}, QVariant::fromValue(QList<uint>{}), QVariant::fromValue(QList<bool>{})};
}
} // namespace

PlaybackMixer::PlaybackMixer(const QDBusConnection &bus) : bus_(bus)
{
    qDBusRegisterMetaType<QList<uint>>();
    qDBusRegisterMetaType<QList<bool>>();
    deadline_.setSingleShot(true);
    connect(&deadline_, &QTimer::timeout, this, [this] {
        fail(QDBusError::Failed, QStringLiteral("Playback request timed out."));
    });
    notification_.setSingleShot(true);
    notification_.setInterval(32);
    connect(&notification_, &QTimer::timeout, this, &PlaybackMixer::changed);
}

PlaybackMixer::~PlaybackMixer()
{
    cancelOperations();
}

void PlaybackMixer::cancelOperations()
{
    for (auto *operation : std::as_const(operations_)) {
        pa_operation_cancel(operation);
        pa_operation_unref(operation);
    }
    operations_.clear();
    outstanding_ = 0;
}

void PlaybackMixer::setContext(pa_context *context)
{
    if (context_ == context)
        return;
    cancelOperations();
    deadline_.stop();
    context_ = context;
    members_.clear();
    observed_.clear();
    while (!requests_.isEmpty()) {
        const auto request = requests_.dequeue();
        bus_.send(request.message.createErrorReply(QDBusError::Failed, QStringLiteral("Playback connection changed.")));
    }
    notifyChange();
}

void PlaybackMixer::notifyChange()
{
    if (!notification_.isActive())
        notification_.start();
}

void PlaybackMixer::streamChanged(pa_subscription_event_type_t event, uint32_t index)
{
    if (event != PA_SUBSCRIPTION_EVENT_CHANGE)
        members_.remove(index);
    dirty_ = true;
    notifyChange();
}

void PlaybackMixer::list(const QDBusMessage &message)
{
    enqueue(message, Action::List);
}

void PlaybackMixer::setVolume(const QDBusMessage &message, const QString &token, uint level)
{
    if (level > 100) {
        bus_.send(message.createErrorReply(QDBusError::InvalidArgs, QStringLiteral("Volume must be between 0 and 100.")));
        return;
    }
    enqueue(message, Action::Volume, token, level);
}

void PlaybackMixer::setMuted(const QDBusMessage &message, const QString &token, bool muted)
{
    enqueue(message, Action::Mute, token, uint(muted));
}

void PlaybackMixer::enqueue(const QDBusMessage &message, Action action, const QString &token, uint value)
{
    if (requests_.size() >= maxRequests) {
        bus_.send(message.createErrorReply(QDBusError::LimitsExceeded, QStringLiteral("Too many pending playback requests.")));
        return;
    }
    Request request{message, action, value, {}, QDeadlineTimer(requestTimeoutMs)};
    if (action != Action::List) {
        for (auto it = members_.cbegin(); it != members_.cend(); ++it) {
            if (it->token == token)
                request.targets.insert(it.key(), it->generation);
        }
        if (request.targets.isEmpty()) {
            bus_.send(message.createErrorReply(QDBusError::InvalidArgs, QStringLiteral("Unknown playback application.")));
            return;
        }
    } else if (!context_) {
        bus_.send(message.createReply(emptyList()));
        return;
    }
    requests_.enqueue(request);
    if (requests_.size() == 1)
        startNext();
}

void PlaybackMixer::startNext()
{
    if (requests_.isEmpty() || deadline_.isActive())
        return;
    const auto remaining = requests_.head().deadline.remainingTime();
    if (remaining <= 0) {
        fail(QDBusError::Failed, QStringLiteral("Playback request expired."));
        return;
    }
    deadline_.start(int(remaining));
    scan();
}

void PlaybackMixer::scan()
{
    dirty_ = false;
    overflow_ = false;
    observed_.clear();
    if (auto *op = pa_context_get_sink_input_info_list(context_, received, this))
        operations_.append(op);
    else
        fail(QDBusError::Failed, QStringLiteral("Could not read playback applications."));
}

void PlaybackMixer::received(pa_context *, const pa_sink_input_info *info, int end, void *data)
{
    auto &self = *static_cast<PlaybackMixer *>(data);
    if (!end) {
        if (self.dirty_ || !info || info->client == PA_INVALID_INDEX || !info->has_volume
                || !info->volume_writable || !pa_cvolume_valid(&info->volume))
            return;
        if (self.observed_.size() >= maxStreams) {
            self.overflow_ = true;
            return;
        }
        self.observed_.insert(info->index, {groupKey(*info), appLabel(info->proplist), info->volume, info->mute != 0});
        return;
    }
    pa_operation_unref(self.operations_.takeFirst());
    if (end < 0) {
        self.fail(QDBusError::Failed, QStringLiteral("Could not read playback applications."));
    } else if (self.dirty_) {
        self.scan();
    } else if (self.overflow_) {
        self.fail(QDBusError::LimitsExceeded, QStringLiteral("Too many playback streams."));
    } else {
        self.reconcile();
    }
}

void PlaybackMixer::reconcile()
{
    QHash<QByteArray, QString> tokens;
    QSet<QByteArray> nonzero;
    for (auto i = observed_.cbegin(); i != observed_.cend(); ++i) {
        const auto member = members_.constFind(i.key());
        if (member != members_.cend() && member->key == i->key)
            tokens.insert(i->key, member->token);
        if (pa_cvolume_max(&i->volume))
            nonzero.insert(i->key);
    }

    QMap<uint32_t, Member> next;
    for (auto i = observed_.cbegin(); i != observed_.cend(); ++i) {
        if (!tokens.contains(i->key)) {
            if (tokens.size() >= maxApplications) {
                fail(QDBusError::LimitsExceeded, QStringLiteral("Too many playback applications."));
                return;
            }
            tokens.insert(i->key, QUuid::createUuid().toString(QUuid::WithoutBraces));
        }
        const auto old = members_.constFind(i.key());
        const bool survived = old != members_.cend() && old->key == i->key;
        Member member{i->key, tokens.value(i->key), survived ? old->generation : ++generation_, i->volume};
        // If the whole group is silent, keep its last observed proportions.
        // A new zero-volume member has no prior contribution to restore.
        if (!nonzero.contains(i->key) && survived && old->balance.channels == i->volume.channels)
            member.balance = old->balance;
        next.insert(i.key(), member);
    }
    members_ = std::move(next);
    if (requests_.head().action == Action::List)
        replyWithList();
    else
        writeGroup();
}

void PlaybackMixer::replyWithList()
{
    struct Row { QString token, label; uint volume; bool muted; };
    QMap<QString, Row> groups;
    for (auto it = observed_.cbegin(); it != observed_.cend(); ++it) {
        const auto token = members_.value(it.key()).token;
        const uint percent = (quint64(pa_cvolume_max(&it->volume)) * 100 + PA_VOLUME_NORM / 2) / PA_VOLUME_NORM;
        auto group = groups.find(token);
        if (group == groups.end())
            groups.insert(token, {token, it->label, percent, it->muted});
        else {
            group->volume = std::max(group->volume, percent);
            group->muted &= it->muted;
        }
    }
    auto rows = groups.values();
    std::ranges::stable_sort(rows, {}, &Row::label);
    QStringList tokens, labels;
    QList<uint> volumes;
    QList<bool> muted;
    for (const auto &row : rows) {
        QString label = row.label;
        for (int n = 2; labels.contains(label); ++n)
            label = tr("%1 (%2)").arg(row.label).arg(n);
        tokens.append(row.token);
        labels.append(label);
        volumes.append(row.volume);
        muted.append(row.muted);
    }
    finish(requests_.head().message.createReply({tokens, labels, QVariant::fromValue(volumes), QVariant::fromValue(muted)}));
}

void PlaybackMixer::writeGroup()
{
    const auto &request = requests_.head();
    QList<uint32_t> indices;
    pa_volume_t peak = 0;
    for (auto it = request.targets.cbegin(); it != request.targets.cend(); ++it) {
        const auto member = members_.constFind(it.key());
        if (member != members_.cend() && member->generation == it.value()) {
            indices.append(it.key());
            peak = std::max(peak, pa_cvolume_max(&member->balance));
        }
    }
    if (indices.isEmpty()) {
        fail(QDBusError::InvalidArgs, QStringLiteral("Playback application has ended."));
        return;
    }
    writeFailed_ = false;
    for (uint32_t index : indices) {
        pa_operation *op;
        if (request.action == Action::Mute) {
            op = pa_context_set_sink_input_mute(context_, index, int(request.value), written, this);
        } else {
            auto volume = members_.value(index).balance;
            const auto target = (request.value * PA_VOLUME_NORM + 50) / 100;
            for (int c = 0; c < volume.channels; ++c)
                volume.values[c] = peak ? (quint64(volume.values[c]) * target + peak / 2) / peak : target;
            op = pa_context_set_sink_input_volume(context_, index, &volume, written, this);
        }
        if (op)
            operations_.append(op);
        else
            writeFailed_ = true;
    }
    outstanding_ = operations_.size();
    if (!outstanding_)
        fail(QDBusError::Failed, QStringLiteral("Could not change playback application."));
}

void PlaybackMixer::written(pa_context *, int success, void *data)
{
    auto &self = *static_cast<PlaybackMixer *>(data);
    self.writeFailed_ |= !success;
    if (--self.outstanding_ != 0)
        return;
    self.notifyChange();
    if (self.writeFailed_)
        self.fail(QDBusError::Failed, QStringLiteral("Playback application changed during the request."));
    else
        self.finish(self.requests_.head().message.createReply());
}

void PlaybackMixer::fail(QDBusError::ErrorType error, const QString &reason)
{
    finish(requests_.head().message.createErrorReply(error, reason));
}

void PlaybackMixer::finish(const QDBusMessage &reply)
{
    deadline_.stop();
    cancelOperations();
    observed_.clear();
    requests_.dequeue();
    bus_.send(reply);
    if (!requests_.isEmpty())
        QMetaObject::invokeMethod(this, &PlaybackMixer::startNext, Qt::QueuedConnection);
}

} // namespace HyprShelld
