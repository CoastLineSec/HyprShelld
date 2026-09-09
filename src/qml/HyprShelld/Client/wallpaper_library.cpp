#include "wallpaper_library.h"
#include "config/wallpaper_config.h"

namespace HyprShelld {

WallpaperLibrary::WallpaperLibrary(QObject *parent) : WallpaperLibrary(parent, {}) {}
WallpaperLibrary::WallpaperLibrary(QObject *parent, const QString &helperExecutable)
    : QObject(parent), helperExecutable_(helperExecutable.isEmpty()
          ? WallpaperMediaProbe::imageHelperExecutable() : helperExecutable), enumeration_(this, helperExecutable_), media_(this, helperExecutable_) {
    connect(&enumeration_, &WallpaperFolderProbe::finished, this,
        [this](uint token, const QList<WallpaperFolderEntry> &entries, const QString &error) {
        if (!active_ || !enumerationToken_ || token != enumerationToken_) return;
        enumerationToken_ = 0;
        if (!error.isEmpty()) { fail(error); return; }
        candidates_ = entries;
        showPage(0);
    });
    connect(&media_, &WallpaperMediaProbe::finished, this,
        [this](uint token, const QString &path, bool valid, const QString &message) {
        if (!active_ || !imageToken_ || token != imageToken_ || imageGeneration_ != generation_
            || imageIndex_ >= entries_.size()
            || entries_[imageIndex_].toMap().value("path").toString() != path) return;
        const auto generation = generation_;
        imageToken_ = 0;
        auto entry = entries_[imageIndex_].toMap();
        const auto preview = valid ? media_.previewUrl(path) : QUrl{};
        const bool ready = valid && !preview.isEmpty();
        entry["status"] = ready ? QStringLiteral("ready") : QStringLiteral("error");
        entry["thumbnail"] = preview;
        entry["message"] = ready ? QString{} : valid
            ? QStringLiteral("A bounded thumbnail is unavailable. Refresh to try again.") : message.isEmpty()
            ? QStringLiteral("A thumbnail could not be read. Refresh to try again.") : message;
        entries_[imageIndex_] = entry;
        ++imageIndex_;
        emit entriesChanged();
        emit changed();
        QTimer::singleShot(0, this, [this, generation] { startNextImage(generation); });
    });
}

WallpaperLibrary::~WallpaperLibrary() { cancelWork(); }

void WallpaperLibrary::cancelWork() {
    ++generation_;
    imageToken_ = 0;
    enumerationToken_ = 0;
    enumeration_.cancel();
    media_.cancel();
    media_.discardPreview();
    busy_ = false;
}

void WallpaperLibrary::setActive(bool active) {
    if (active_ == active) return;
    active_ = active;
    refresh();
}
void WallpaperLibrary::setFolder(const QString &folder) {
    if (folder_ == folder) return;
    folder_ = folder;
    refresh();
}
QString WallpaperLibrary::localFolderPath(const QUrl &url) const {
    if (!url.isValid() || !url.isLocalFile() || !url.host().isEmpty()
        || !url.userInfo().isEmpty() || url.port() != -1 || url.hasQuery() || url.hasFragment()) return {};
    const auto path = url.toLocalFile();
    return WallpaperSettings::isValidFolder(path) ? path : QString{};
}

void WallpaperLibrary::refresh() {
    cancelWork();
    candidates_.clear();
    entries_.clear();
    page_ = 0;
    errorMessage_.clear();
    notice_.clear();
    const auto refreshGeneration = generation_;
    emit entriesChanged();
    if (refreshGeneration != generation_) return;
    if (!active_) { emit changed(); return; }
    if (folder_.isEmpty()) {
        notice_ = QStringLiteral("Choose a folder to browse its PNG and JPEG images.");
        emit changed();
        return;
    }
    if (!WallpaperSettings::isValidFolder(folder_)) {
        fail(QStringLiteral("Choose an absolute local folder without dot segments."));
        return;
    }
    busy_ = true;
    enumerationToken_ = enumeration_.read(folder_);
    emit changed();
}

void WallpaperLibrary::fail(const QString &message) {
    cancelWork();
    candidates_.clear();
    entries_.clear();
    page_ = 0;
    notice_.clear();
    errorMessage_ = message;
    emit entriesChanged();
    emit changed();
}
void WallpaperLibrary::showPage(int page) {
    cancelWork();
    entries_.clear();
    errorMessage_.clear();
    page_ = page;
    imageIndex_ = 0;
    notice_ = candidates_.isEmpty()
        ? QStringLiteral("No visible PNG or JPEG files were found. Subfolders and symbolic links are not browsed.")
        : QStringLiteral("PNG/JPEG filenames only; each image is checked before selection. Hidden files, subfolders and symbolic links are excluded.");
    const auto end = qMin((page_ + 1) * pageSize, totalCount());
    for (auto index = page_ * pageSize; index < end; ++index) {
        const auto &candidate = candidates_[index];
        entries_.append(QVariantMap{{"path", candidate.path}, {"fileName", candidate.fileName},
            {"thumbnail", QUrl{}}, {"status", QStringLiteral("loading")}, {"message", QString{}}});
    }
    busy_ = !entries_.isEmpty();
    const auto generation = generation_;
    emit entriesChanged();
    emit changed();
    QTimer::singleShot(0, this, [this, generation] { startNextImage(generation); });
}
void WallpaperLibrary::startNextImage(quint64 generation) {
    if (!active_ || generation != generation_ || imageToken_) return;
    if (imageIndex_ >= entries_.size()) {
        if (busy_) { busy_ = false; emit changed(); }
        return;
    }
    const auto &candidate = candidates_[page_ * pageSize + imageIndex_];
    imageGeneration_ = generation;
    imageToken_ = media_.validateLibraryEntry(candidate.path, candidate.identity);
}
void WallpaperLibrary::previousPage() {
    if (active_ && page_ > 0) showPage(page_ - 1);
}
void WallpaperLibrary::nextPage() {
    if (active_ && page_ + 1 < pageCount()) showPage(page_ + 1);
}

} // namespace HyprShelld
