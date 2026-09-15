#pragma once

#include "lock_login/presentation.h"
#include <QByteArray>
#include <QMap>

namespace HyprShelld::Login {

inline constexpr qsizetype maximumProfileBytes = 128 * 1024;
inline constexpr qsizetype maximumAssetBytes = 8 * 1024 * 1024;
inline constexpr qsizetype maximumTotalAssetBytes = 64 * 1024 * 1024;
inline constexpr qsizetype maximumAssets = 66;

struct ImagePair {
    int lightAsset = -1;
    int darkAsset = -1;
    QString fit = QStringLiteral("cover");
    friend bool operator==(const ImagePair &, const ImagePair &) = default;
};

// Public data only. Asset references are indexes into the digest array, never
// source paths. The empty connector is the fallback for an unknown output.
struct Profile {
    QString configRevision = QStringLiteral("0");
    LockLoginConfig layout;
    LockLogin::TimeDisplay time;
    Colors::PalettePair palettes = Colors::defaults();
    QString fontFamily = QStringLiteral("Sans");
    QString iconTheme;
    bool borderEnabled = true;
    int borderWidth = 1;
    int cornerRadius = 15;
    QString modePolicy = QStringLiteral("last-published");
    QString lastPublishedMode = QStringLiteral("dark");
    int darkStartMinute = 1080;
    int lightStartMinute = 420;
    QVector<QString> assetDigests;
    QMap<QString, ImagePair> outputs{{QString{}, ImagePair{}}};
    friend bool operator==(const Profile &, const Profile &) = default;
};

QByteArray encodeProfile(const Profile &);
std::optional<Profile> decodeProfile(const QByteArray &, QString &error);
bool validateAssets(const Profile &, const QList<QByteArray> &, QString &error);
void canonicalizeAssets(Profile &, QList<QByteArray> &);
QString modeFor(const Profile &, const QDateTime &);
LockLogin::Presentation presentationFor(const Profile &, const QString &mode,
    const QString &assetDirectory, const QVector<LockLogin::OutputPresentation> &outputs);

} // namespace HyprShelld::Login
