#include "audio_cards.h"

#include <QRegularExpression>
#include <QUuid>
#include <algorithm>

namespace HyprShelld {

AudioCards::AudioCards(const QDBusConnection &bus, AudioPreferences &preferences)
    : bus_(bus), preferences_(preferences)
{
    deadline_.setSingleShot(true);
    deadline_.setInterval(2200);
    connect(&deadline_, &QTimer::timeout, this, [this] {
        clearOperation(true);
        finish(false);
        if (!cards_.isEmpty()) {
            cards_.clear();
            emit changed();
        }
    });
}

AudioCards::~AudioCards()
{
    clearOperation(true);
}

void AudioCards::clearOperation(bool cancel)
{
    if (!operation_)
        return;
    if (cancel)
        pa_operation_cancel(operation_);
    pa_operation_unref(operation_);
    operation_ = nullptr;
}

void AudioCards::setContext(pa_context *context)
{
    if (context == context_)
        return;
    clearOperation(true);
    deadline_.stop();
    finish(false);
    context_ = context;
    cards_.clear();
    emit changed();
    if (context_)
        refresh();
}

void AudioCards::invalidate(pa_subscription_event_type_t event, uint32_t index)
{
    if (event == PA_SUBSCRIPTION_EVENT_REMOVE) {
        const auto card = std::ranges::find(cards_, index, &Card::index);
        if (card != cards_.end()) {
            if (pending_ && pending_->token == card->token) {
                clearOperation(true);
                finish(false);
            }
            cards_.erase(card);
            emit changed();
        }
    }
    refresh();
}

void AudioCards::refresh()
{
    if (operation_) {
        dirty_ = true;
        return;
    }
    dirty_ = false;
    snapshot_.clear();
    if (context_)
        operation_ = pa_context_get_card_info_list(context_, received, this);
    if (operation_) {
        if (!deadline_.isActive())
            deadline_.start();
    } else {
        finish(false);
    }
}

void AudioCards::received(pa_context *, const pa_card_info *info, int end, void *data)
{
    auto &self = *static_cast<AudioCards *>(data);
    if (!end) {
        if (info && !self.dirty_ && self.snapshot_.size() < 128)
            self.collect(*info);
        return;
    }
    self.clearOperation(false);
    if (end < 0) {
        self.snapshot_.clear();
        self.finish(false);
    } else if (self.dirty_) {
        self.refresh();
        return;
    }
    if (self.cards_ != self.snapshot_) {
        self.cards_ = self.snapshot_;
        emit self.changed();
    }
    self.reconcile();
    if (!self.pending_ && !self.operation_)
        self.deadline_.stop();
}

void AudioCards::collect(const pa_card_info &card)
{
    if (!card.name || !card.active_profile2 || !card.active_profile2->name || !card.profiles2)
        return;
    const QByteArray active(card.active_profile2->name);
    const QByteArray saved = preferences_.device(AudioPreferences::key("card", card.name))
        .value(QStringLiteral("profile")).toString().toUtf8();
    QByteArray best;
    unsigned priority = 0;
    bool hasOff = false, canRestore = false;
    for (unsigned i = 0; i < card.n_profiles; ++i) {
        const auto *profile = card.profiles2[i];
        if (!profile || !profile->name || !profile->available)
            continue;
        if (qstrcmp(profile->name, "off") == 0)
            hasOff = true;
        else if (profile->n_sinks) {
            canRestore |= saved == profile->name;
            // A card with no plugged-in port may still advertise pro-audio.
            // Only restore that profile when it was previously selected.
            if (qstrcmp(profile->name, "pro-audio") != 0 && (best.isEmpty() || profile->priority > priority)) {
                best = profile->name;
                priority = profile->priority;
            }
        }
    }
    if (best.isEmpty() && active == "pro-audio")
        best = active;
    if (!hasOff || (!canRestore && best.isEmpty()) || (active != "off" && !card.active_profile2->n_sinks))
        return;
    const auto old = std::ranges::find(cards_, card.index, &Card::index);
    const auto token = old != cards_.end() && old->name == card.name
        ? old->token : QUuid::createUuid().toString(QUuid::WithoutBraces);
    const char *description = pa_proplist_gets(card.proplist, PA_PROP_DEVICE_DESCRIPTION);
    static const QRegularExpression unsafe(QStringLiteral(R"([\p{Cc}\p{Cf}\p{Zl}\p{Zp}<>])"));
    auto label = QString::fromUtf8(description).replace(unsafe, QStringLiteral(" ")).simplified().left(96);
    if (label.isEmpty() || label.contains(QString::fromUtf8(card.name)))
        label = tr("Sound card");
    const auto base = label;
    for (int n = 2; std::ranges::contains(snapshot_, label, &Card::label); ++n) {
        const auto suffix = QStringLiteral(" (%1)").arg(n);
        label = base.left(96 - suffix.size()).trimmed() + suffix;
    }
    snapshot_.append({card.index, card.name, active, canRestore ? saved : best, token, label});
}

QList<QVariantMap> AudioCards::rows()
{
    if (context_ && !operation_ && !pending_)
        refresh();
    QList<QVariantMap> rows;
    for (const auto &card : cards_)
        rows.append({{QStringLiteral("token"), card.token}, {QStringLiteral("label"), card.label},
                     {QStringLiteral("disabled"), card.active == "off"}});
    return rows;
}

void AudioCards::setEnabled(const QDBusMessage &request, const QString &token, bool enabled)
{
    if (pending_ || !std::ranges::contains(cards_, token, &Card::token)) {
        bus_.send(request.createErrorReply(pending_ ? QDBusError::Failed : QDBusError::InvalidArgs,
                                           tr("The sound card is busy or unavailable.")));
        return;
    }
    pending_ = Switch{request, token, enabled, {}};
    deadline_.start();
    refresh();
}

void AudioCards::reconcile()
{
    if (!pending_)
        return;
    const auto card = std::ranges::find(cards_, pending_->token, &Card::token);
    if (card == cards_.end()) {
        finish(false);
        return;
    }
    if (!pending_->target.isEmpty()) {
        if (card->active == pending_->target)
            finish(true);
        return;
    }
    if ((card->active != "off") == pending_->enabled) {
        finish(true);
        return;
    }
    if (!pending_->enabled && !preferences_.setDeviceValue(AudioPreferences::key("card", card->name),
                                                           QStringLiteral("profile"), QString::fromUtf8(card->active))) {
        finish(false);
        return;
    }
    pending_->target = pending_->enabled ? card->restore : QByteArrayLiteral("off");
    operation_ = pa_context_set_card_profile_by_index(context_, card->index, pending_->target.constData(), written, this);
    if (!operation_)
        finish(false);
}

void AudioCards::written(pa_context *, int success, void *data)
{
    auto &self = *static_cast<AudioCards *>(data);
    self.clearOperation(false);
    if (!success)
        self.finish(false);
    self.refresh();
}

void AudioCards::finish(bool ok)
{
    if (!pending_)
        return;
    const auto request = pending_->request;
    pending_.reset();
    bus_.send(ok ? request.createReply()
                 : request.createErrorReply(QDBusError::Failed, tr("Could not confirm the sound card profile.")));
}

} // namespace HyprShelld
