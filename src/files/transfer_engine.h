#pragma once

#include <QVariantMap>

#include <functional>
#include <sys/stat.h>

namespace HyprShelld::Transfers {

inline constexpr qsizetype MaxItems = 4096;

// Descriptions bind queued work to a local object. Only regular files,
// folders and symbolic links can be selected for a local transfer.
QString identity(const struct stat &info);
QVariantMap describe(const QString &path);

// Called on the worker thread. False means cancel before publication.
using Progress = std::function<bool(qint64 done, qint64 total)>;
using Checkpoint = std::function<bool(const QVariantMap &)>;
QVariantMap perform(const QVariantMap &task, const Progress &progress = {},
                    const Checkpoint &checkpoint = {});

// Interrupted items require review, even if the destination exists.
QString recover(const QVariantMap &task, const QVariantMap &checkpoint);

} // namespace HyprShelld::Transfers
