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
// Capture and verify the same server revision for transfers and Trash.
QVariantMap describeForUndo(const QString &path);
bool statForUndo(int parent, const QByteArray &name, struct stat &info);

// Refresh the named object's identity, times and link count at the server.
// Never follow a symlink or fall back to cached attributes.
bool refreshStat(int parent, const QByteArray &name, struct stat &info);

// Descriptor-relative publication shared by transfers, rename, Trash and
// ZIP. Return zero on success or a positive errno. Probe only in a private
// staging directory before copying a top-level regular file.
int moveExclusive(int from, const QByteArray &name, const struct stat &expected, int to, const QByteArray &target);
int checkPublication(int stage);

// Called on the worker thread. False means cancel before publication.
using Progress = std::function<bool(qint64 done, qint64 total)>;
using Checkpoint = std::function<bool(const QVariantMap &)>;
QVariantMap perform(const QVariantMap &task, const Progress &progress = {},
                    const Checkpoint &checkpoint = {});

// Interrupted items require review, even if the destination exists.
QString recover(const QVariantMap &task, const QVariantMap &checkpoint);

} // namespace HyprShelld::Transfers
