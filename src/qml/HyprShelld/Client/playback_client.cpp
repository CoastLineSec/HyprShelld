#include "playback_client.h"

#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>

namespace HyprShelld {
namespace {
const QString service = QStringLiteral("org.hyprshelld.Audio1");
const QString path = QStringLiteral("/org/hyprshelld/Audio1");
}

PlaybackClient::PlaybackClient(QObject *parent)
    : QAbstractListModel(parent), watcher_(service, bus_, QDBusServiceWatcher::WatchForOwnerChange)
{
    qDBusRegisterMetaType<QList<uint>>();
    qDBusRegisterMetaType<QList<bool>>();
    connect(&watcher_, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &, const QString &owner) { changeOwner(owner); });
    bus_.connect({}, path, service, QStringLiteral("PlaybackApplicationsChanged"),
                 this, SLOT(receiveChange(QDBusMessage)));
    auto query = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"),
        QStringLiteral("/org/freedesktop/DBus"), QStringLiteral("org.freedesktop.DBus"),
        QStringLiteral("GetNameOwner"));
    query << service;
    auto *lookup = new QDBusPendingCallWatcher(bus_.asyncCall(query, 2000), this);
    connect(lookup, &QDBusPendingCallWatcher::finished, this, [this, lookup] {
        lookup->deleteLater();
        const QDBusPendingReply<QString> reply = *lookup;
        if (!generation_)
            changeOwner(reply.isError() ? QString{} : reply.value());
    });
}

int PlaybackClient::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : rows_.size();
}

QHash<int, QByteArray> PlaybackClient::roleNames() const
{
    return {{TokenRole, "token"}, {LabelRole, "label"}, {VolumeRole, "volume"}, {MutedRole, "muted"}};
}

QVariant PlaybackClient::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= rows_.size())
        return {};
    const auto &row = rows_.at(index.row());
    switch (role) {
    case TokenRole: return row.token;
    case LabelRole: return row.label;
    case VolumeRole: return row.volume;
    case MutedRole: return row.muted;
    default: return {};
    }
}

QDBusMessage PlaybackClient::request(const QString &method) const
{
    auto call = QDBusMessage::createMethodCall(owner_, path, service, method);
    call.setAutoStartService(false);
    return call;
}

void PlaybackClient::setStatus(bool loading, const QString &error)
{
    if (loading_ == loading && error_ == error)
        return;
    loading_ = loading;
    error_ = error;
    emit statusChanged();
}

void PlaybackClient::changeOwner(const QString &owner)
{
    ++generation_;
    owner_ = owner;
    read_ = nullptr;
    dirty_ = false;
    writeError_.clear();
    reconcile({});
    if (owner_.isEmpty()) {
        setStatus(false, tr("Audio service unavailable."));
        return;
    }
    setStatus(true);
    fetch();
}

void PlaybackClient::receiveChange(const QDBusMessage &message)
{
    if (!owner_.isEmpty() && message.service() == owner_ && message.signature().isEmpty())
        fetch();
}

void PlaybackClient::refresh()
{
    if (!owner_.isEmpty()) {
        writeError_.clear();
        fetch();
    }
}

void PlaybackClient::fetch()
{
    if (read_) {
        dirty_ = true;
        return;
    }
    auto *read = new QDBusPendingCallWatcher(bus_.asyncCall(request("GetPlaybackApplications"), 4000), this);
    read_ = read;
    connect(read, &QDBusPendingCallWatcher::finished, this, [this, read] {
        read->deleteLater();
        if (read_ != read)
            return;
        read_ = nullptr;
        if (dirty_) {
            dirty_ = false;
            fetch();
            return;
        }
        const QDBusPendingReply<QStringList, QStringList, QList<uint>, QList<bool>> reply = *read;
        if (reply.isError() || read->reply().signature() != "asasauab") {
            reconcile({});
            setStatus(false, tr("Could not load playback applications."));
            return;
        }
        const auto tokens = reply.argumentAt<0>();
        const auto labels = reply.argumentAt<1>();
        const auto volumes = reply.argumentAt<2>();
        const auto muted = reply.argumentAt<3>();
        bool valid = tokens.size() <= 128
            && tokens.size() == labels.size() && tokens.size() == volumes.size() && tokens.size() == muted.size();
        QList<App> rows;
        QSet<QString> seen;
        static const QRegularExpression unsafe(QStringLiteral(R"([\p{Cc}\p{Cf}\p{Zl}\p{Zp}<>])"));
        for (qsizetype i = 0; valid && i < tokens.size(); ++i) {
            const auto &token = tokens.at(i);
            const auto &label = labels.at(i);
            valid = !token.trimmed().isEmpty() && token.size() <= 128 && !token.contains(unsafe)
                && !seen.contains(token) && !label.trimmed().isEmpty() && label.size() <= 96 && !label.contains(unsafe);
            seen.insert(token);
            rows.append({token, label, volumes.at(i), muted.at(i)});
        }
        reconcile(valid ? rows : QList<App>{});
        setStatus(false, valid ? writeError_ : tr("Could not load playback applications."));
    });
}

// Keep a live slider on the same token when another application arrives, leaves or changes volume.
void PlaybackClient::reconcile(const QList<App> &latest)
{
    for (int i = 0; i < latest.size(); ++i) {
        const auto &app = latest.at(i);
        const auto match = std::find_if(rows_.cbegin() + i, rows_.cend(),
            [&](const App &row) { return row.token == app.token; });
        if (match == rows_.cend()) {
            beginInsertRows({}, i, i);
            rows_.insert(i, app);
            endInsertRows();
            continue;
        }
        const int from = int(match - rows_.cbegin());
        if (from != i) {
            beginMoveRows({}, from, from, {}, i);
            rows_.move(from, i);
            endMoveRows();
        }
        if (rows_.at(i) != app) {
            rows_[i] = app;
            emit dataChanged(index(i), index(i));
        }
    }
    if (rows_.size() > latest.size()) {
        beginRemoveRows({}, latest.size(), rows_.size() - 1);
        rows_.resize(latest.size());
        endRemoveRows();
    }
}

void PlaybackClient::setVolume(const QString &token, int percent)
{
    if (percent >= 0 && percent <= 100)
        write(token, QStringLiteral("SetApplicationVolume"), uint(percent));
}

void PlaybackClient::setMuted(const QString &token, bool muted)
{
    write(token, QStringLiteral("SetApplicationMuted"), muted);
}

void PlaybackClient::write(const QString &token, const QString &method, const QVariant &value)
{
    if (owner_.isEmpty() || !std::ranges::contains(rows_, token, &App::token))
        return;
    auto call = request(method);
    call.setArguments({token, value});
    auto *write = new QDBusPendingCallWatcher(bus_.asyncCall(call, 4000), this);
    connect(write, &QDBusPendingCallWatcher::finished, this, [this, write, generation = generation_] {
        write->deleteLater();
        if (generation != generation_)
            return;
        writeError_ = write->isError() ? tr("Could not change application audio.") : QString{};
        fetch();
    });
}

} // namespace HyprShelld
