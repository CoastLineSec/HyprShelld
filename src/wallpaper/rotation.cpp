#include "rotation.h"
#include <QFileInfo>
#include <QJsonObject>
#include <algorithm>

namespace HyprShelld {
WallpaperRotationController::WallpaperRotationController(QObject *parent, const QString &imageHelper, Clock clock)
    : QObject(parent), clock_(clock ? std::move(clock) : Clock{[] { return QDateTime::currentDateTime(); }}),
      folder_(this, imageHelper), media_(this, imageHelper) {
    timer_.setSingleShot(true);
    deadline_.setSingleShot(true);
    connect(&timer_, &QTimer::timeout, this, &WallpaperRotationController::checkSchedule);
    connect(&deadline_, &QTimer::timeout, this, [this] {
        finish(QStringLiteral("failed"), QStringLiteral("Rotation preparation exceeded 15 seconds. The existing wallpaper is retained; Retry or choose a smaller folder."));
    });
    connect(&folder_, &WallpaperFolderProbe::finished, this,
        [this](uint token, const QList<WallpaperFolderEntry> &entries, const QString &error) {
        if (!working_ || token != folderToken_) return;
        folderToken_ = 0;
        if (!error.isEmpty()) { finish(QStringLiteral("failed"), error); return; }
        if (entries.isEmpty()) {
            finish(QStringLiteral("empty"), QStringLiteral("No visible PNG/JPEG files were found. The existing wallpaper is retained."));
            return;
        }
        entries_ = entries;
        const auto &state = states_[current_];
        const auto previous = state.selected.isEmpty() ? state.seed : state.selected;
        const auto name = QFileInfo(previous).fileName();
        auto found = std::lower_bound(entries_.cbegin(), entries_.cend(), name,
            [](const auto &entry, const QString &value) { return entry.fileName < value; });
        const int position = int(found - entries_.cbegin());
        const bool exact = found != entries_.cend() && found->path == previous;
        if (previous.isEmpty()) index_ = direction_ < 0 ? entries_.size() - 1 : 0;
        else if (exact) index_ = (position + direction_ + entries_.size()) % entries_.size();
        else index_ = (position + (direction_ < 0 ? -1 : 0) + entries_.size()) % entries_.size();
        attempts_ = 0;
        validateNext();
    });
    connect(&media_, &WallpaperMediaProbe::finished, this,
        [this](uint token, const QString &path, bool valid, const QString &) {
        if (!working_ || token != imageToken_ || entries_.isEmpty() || entries_[index_].path != path) return;
        imageToken_ = 0;
        if (valid) {
            auto &state = states_[current_];
            const bool changed = state.selected != path || state.identity != entries_[index_].identity;
            state.selected = path;
            state.identity = entries_[index_].identity;
            state.seed.clear();
            finish(state.assignment.rotation.paused ? QStringLiteral("paused") : QStringLiteral("ready"), {});
            if (changed) emit selectionChanged();
            return;
        }
        index_ = (index_ + (direction_ < 0 ? -1 : 1) + entries_.size()) % entries_.size();
        validateNext();
    });
}
void WallpaperRotationController::cancelWork() {
    folderToken_ = 0;
    imageToken_ = 0;
    folder_.cancel();
    media_.cancel();
    media_.discardPreview();
    deadline_.stop();
    entries_.clear();
    if (working_ && states_.contains(current_)) states_[current_].initialized = false;
    working_ = false;
    current_.clear();
}
void WallpaperRotationController::suspend() {
    cancelWork();
    queue_.clear();
    timer_.stop();
    for (auto &state : states_) {
        state.active = false;
        state.status = QStringLiteral("inactive");
    }
}
void WallpaperRotationController::configure(const QMap<QString, WallpaperAssignment> &assignments,
        const QSet<QString> &active, const QMap<QString, QString> &reported) {
    const auto now = clock_();
    if (working_ && (!assignments.contains(current_) || !active.contains(current_)
        || assignments.value(current_).rotation.folder != states_.value(current_).assignment.rotation.folder)) cancelWork();
    if (working_ && !manual_ && direction_ != 0 && assignments.value(current_).rotation.paused
        && !states_.value(current_).assignment.rotation.paused) {
        const auto key = current_;
        cancelWork();
        states_[key].initialized = true;
    }
    for (auto it = states_.begin(); it != states_.end();) {
        if (!assignments.contains(it.key())) { queue_.remove(it.key()); it = states_.erase(it); }
        else ++it;
    }
    for (auto it = assignments.cbegin(); it != assignments.cend(); ++it) {
        auto &state = states_[it.key()];
        if (state.assignment.mode != "rotation" || state.assignment.rotation.folder != it->rotation.folder) {
            state = {};
            queue_.remove(it.key());
        }
        const bool wasActive = state.active;
        if (it->rotation.paused && queue_.contains(it.key())
            && !queue_.value(it.key()).manual && queue_.value(it.key()).direction != 0)
            queue_.remove(it.key());
        state.assignment = it.value();
        state.active = active.contains(it.key());
        state.schedule.configure(it->rotation.schedule, it->rotation.intervalMinutes,
            QTime::fromString(it->rotation.dailyTime, QStringLiteral("HH:mm")), it->rotation.paused, now);
        if (!state.active) {
            queue_.remove(it.key());
            state.status = QStringLiteral("inactive");
            continue;
        }
        if (state.selected.isEmpty() && QFileInfo(reported.value(it.key())).absolutePath() == it->rotation.folder)
            state.seed = reported.value(it.key());
        if (!wasActive || !state.initialized) enqueue(it.key(), 0);
        else if (state.status == "ready" || state.status == "paused"
                 || (state.status == "loading" && !queue_.contains(it.key()) && !(working_ && current_ == it.key())))
            state.status = it->rotation.paused ? QStringLiteral("paused") : QStringLiteral("ready");
    }
    checkSchedule();
    emit changed();
}
void WallpaperRotationController::setApplying(bool applying) {
    applying_ = applying;
    if (!applying_) QTimer::singleShot(0, this, &WallpaperRotationController::startNext);
}
void WallpaperRotationController::enqueue(const QString &name, int direction, bool manual) {
    if (!states_.contains(name) || !states_[name].active || (working_ && current_ == name)) return;
    if (!queue_.contains(name)) queue_.insert(name, {direction, manual});
    states_[name].status = QStringLiteral("loading");
    states_[name].message.clear();
    QTimer::singleShot(0, this, &WallpaperRotationController::startNext);
}
bool WallpaperRotationController::step(const QString &name, int direction) {
    if ((direction != -1 && direction != 1) || applying_ || busy()
        || !states_.contains(name) || !states_[name].active) return false;
    states_[name].schedule.manuallyAdvanced(clock_());
    enqueue(name, direction, true);
    armTimer();
    emit changed();
    return true;
}
void WallpaperRotationController::retry() {
    for (auto it = states_.begin(); it != states_.end(); ++it) {
        it->initialized = false;
        if (it->active) enqueue(it.key(), 0);
    }
}
void WallpaperRotationController::checkSchedule() {
    const auto now = clock_();
    for (auto it = states_.begin(); it != states_.end(); ++it)
        if (it->active && it->schedule.evaluate(now)) enqueue(it.key(), 1);
    armTimer();
    emit changed();
}
void WallpaperRotationController::armTimer() {
    timer_.stop();
    const auto now = clock_();
    qint64 delay = 30000;
    bool needed = false;
    for (const auto &state : states_) {
        const auto next = state.schedule.nextChange();
        if (!state.active || !next.isValid()) continue;
        needed = true;
        delay = qMin(delay, qMax<qint64>(1, now.msecsTo(next)));
    }
    // A low-frequency clock check while rotation is active detects timezone
    // and wall-clock changes; image/folder IO happens only for a requested step.
    if (needed) timer_.start(int(delay));
}
void WallpaperRotationController::startNext() {
    if (working_ || applying_ || queue_.isEmpty()) return;
    auto first = queue_.begin();
    current_ = first.key();
    direction_ = first->direction;
    manual_ = first->manual;
    queue_.erase(first);
    if (!states_.contains(current_) || !states_[current_].active) {
        QTimer::singleShot(0, this, &WallpaperRotationController::startNext);
        return;
    }
    working_ = true;
    states_[current_].initialized = true;
    folderToken_ = folder_.read(states_[current_].assignment.rotation.folder);
    deadline_.start(15000);
    emit changed();
}
void WallpaperRotationController::validateNext() {
    if (attempts_ >= qMin<qsizetype>(32, entries_.size())) {
        finish(QStringLiteral("failed"), QStringLiteral("No usable image was found within 32 candidates. The existing wallpaper is retained; remove damaged images or choose another folder."));
        return;
    }
    ++attempts_;
    const auto &entry = entries_[index_];
    imageToken_ = media_.validateLibraryEntry(entry.path, entry.identity);
}
void WallpaperRotationController::finish(const QString &status, const QString &message) {
    if (!working_) return;
    const auto name = current_;
    cancelWork();
    auto &state = states_[name];
    state.initialized = true;
    state.status = status;
    state.message = message;
    emit changed();
    if (queue_.isEmpty()) QTimer::singleShot(0, this, [this] { if (!busy()) emit settled(); });
    else QTimer::singleShot(0, this, &WallpaperRotationController::startNext);
}
QString WallpaperRotationController::selectedPath(const QString &name) const { return states_.value(name).selected; }
QString WallpaperRotationController::sourceIdentity(const QString &name) const { return states_.value(name).identity; }
void WallpaperRotationController::accepted(const QString &name, const QString &path) {
    if (!states_.contains(name) || states_[name].selected != path) return;
    states_[name].accepted = path;
    emit changed();
}
void WallpaperRotationController::rejected(const QString &name, const QString &path, const QString &message) {
    if (!states_.contains(name) || states_[name].selected != path) return;
    states_[name].status = QStringLiteral("failed");
    states_[name].message = message;
    emit changed();
}
QJsonArray WallpaperRotationController::snapshot() const {
    QJsonArray rows;
    for (auto it = states_.cbegin(); it != states_.cend(); ++it)
        rows.append(QJsonObject{{"name", it.key()}, {"path", it->accepted},
            {"paused", it->assignment.rotation.paused}, {"status", it->status},
            {"message", it->message}, {"nextChange", it->active ? it->schedule.nextChange().toUTC().toString(Qt::ISODate) : QString{}}});
    return rows;
}
}
