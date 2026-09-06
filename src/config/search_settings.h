#pragma once

#include "search_web_engines.h"

#include <QChar>
#include <QDBusArgument>
#include <QDir>
#include <QList>
#include <QMetaType>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QStringView>

#include <utility>

namespace HyprShelld {

namespace SearchSettings {

inline constexpr QStringView fullLauncherSurfaceMode = u"full-launcher";
inline constexpr QStringView searchBarSurfaceMode = u"search-bar";
inline constexpr QStringView defaultSurfaceMode = fullLauncherSurfaceMode;

} // namespace SearchSettings

struct SearchExperienceConfig final {
  QString defaultSurfaceMode = SearchSettings::defaultSurfaceMode.toString();
  bool applicationResultsEnabled = true;
  bool webResultsEnabled = true;
  QString webEngine = SearchSettings::defaultWebEngine.toString();

  friend bool operator==(const SearchExperienceConfig &,
                         const SearchExperienceConfig &) = default;
};

struct SearchFilesystemRoot final {
  QString path;
  QStringList excludedRelativePathPrefixes;

  friend bool operator==(const SearchFilesystemRoot &,
                         const SearchFilesystemRoot &) = default;
};

using SearchFilesystemRoots = QList<SearchFilesystemRoot>;

enum class SearchFilesystemInputSizeMiB : quint32 {
  MiB1 = 1,
  MiB5 = 5,
  MiB10 = 10,
  MiB25 = 25,
};

struct SearchFilesystemConfig final {
  bool enabled = false;
  SearchFilesystemRoots roots;
  bool includeHidden = false;
  bool followSymlinks = false;
  bool includeNestedMounts = false;
  bool allowRemoteFilesystems = false;
  bool searchTextAndMarkupContents = false;
  bool searchSourceCodeContents = false;
  bool searchDocumentContents = false;
  bool searchDocumentProperties = false;
  bool searchMediaMetadata = false;
  bool searchEmbeddedGpsLocation = false;
  bool searchUserExtendedAttributes = false;
  SearchFilesystemInputSizeMiB maximumExtractedInputSize =
      SearchFilesystemInputSizeMiB::MiB5;
  bool showMatchedExcerpts = false;

  friend bool operator==(const SearchFilesystemConfig &,
                         const SearchFilesystemConfig &) = default;
};

inline QDBusArgument &operator<<(QDBusArgument &argument,
                                 const SearchFilesystemRoot &root) {
  argument.beginStructure();
  argument << root.path << root.excludedRelativePathPrefixes;
  argument.endStructure();
  return argument;
}

inline const QDBusArgument &operator>>(const QDBusArgument &argument,
                                       SearchFilesystemRoot &root) {
  argument.beginStructure();
  argument >> root.path >> root.excludedRelativePathPrefixes;
  argument.endStructure();
  return argument;
}

namespace SearchSettings {

inline constexpr qsizetype maximumFilesystemRoots = 64;
inline constexpr qsizetype maximumFilesystemExclusionsPerRoot = 256;
inline constexpr qsizetype maximumFilesystemExclusionBytes = 32 * 1024;
inline constexpr qsizetype maximumFilesystemSettingsTextBytes = 64 * 1024;

[[nodiscard]] inline bool
isValidFilesystemInputSize(const SearchFilesystemInputSizeMiB size) {
  switch (size) {
  case SearchFilesystemInputSizeMiB::MiB1:
  case SearchFilesystemInputSizeMiB::MiB5:
  case SearchFilesystemInputSizeMiB::MiB10:
  case SearchFilesystemInputSizeMiB::MiB25:
    return true;
  }
  return false;
}

[[nodiscard]] inline bool
hasExtractedFilesystemSource(const SearchFilesystemConfig &filesystem) {
  return filesystem.searchTextAndMarkupContents ||
         filesystem.searchSourceCodeContents ||
         filesystem.searchDocumentContents ||
         filesystem.searchDocumentProperties ||
         filesystem.searchMediaMetadata ||
         filesystem.searchEmbeddedGpsLocation ||
         filesystem.searchUserExtendedAttributes;
}

[[nodiscard]] inline bool isValidSurfaceMode(const QStringView mode) {
  return mode == fullLauncherSurfaceMode || mode == searchBarSurfaceMode;
}

[[nodiscard]] inline bool isWellFormedPathText(const QStringView text) {
  for (qsizetype index = 0; index < text.size(); ++index) {
    char32_t scalar = text.at(index).unicode();
    if (text.at(index).isHighSurrogate()) {
      if (index + 1 >= text.size() || !text.at(index + 1).isLowSurrogate()) {
        return false;
      }
      const auto high = text.at(index);
      ++index;
      scalar = QChar::surrogateToUcs4(high, text.at(index));
    } else if (text.at(index).isLowSurrogate()) {
      return false;
    }
    if (QChar::category(scalar) == QChar::Other_Control) {
      return false;
    }
  }
  return true;
}

[[nodiscard]] inline bool normalizeRootPath(const QStringView input,
                                            QString &normalized) {
  if (input.isEmpty() || !isWellFormedPathText(input)) {
    return false;
  }

  const auto original = input.toString();
  if (!QDir::isAbsolutePath(original)) {
    return false;
  }
  normalized = QDir::cleanPath(original);
  return QDir::isAbsolutePath(normalized);
}

[[nodiscard]] inline bool
normalizeExcludedRelativePathPrefix(const QStringView input,
                                    QString &normalized) {
  if (input.isEmpty() || input.startsWith(u'/') || input.endsWith(u'/') ||
      input.contains(u"//") || !isWellFormedPathText(input)) {
    return false;
  }

  const auto components = input.toString().split(u'/', Qt::KeepEmptyParts);
  for (const auto &component : components) {
    if (component.isEmpty() || component == QStringLiteral(".") ||
        component == QStringLiteral("..")) {
      return false;
    }
  }

  normalized = components.join(u'/');
  return normalized.toUtf8().size() <= maximumFilesystemExclusionBytes;
}

[[nodiscard]] inline bool
normalizeFilesystemRoots(const SearchFilesystemRoots &input,
                         SearchFilesystemRoots &normalized) {
  if (input.size() > maximumFilesystemRoots) {
    return false;
  }

  SearchFilesystemRoots candidate;
  candidate.reserve(input.size());
  QSet<QString> seenRoots;
  qsizetype textBytes = 0;
  for (const auto &root : input) {
    if (root.excludedRelativePathPrefixes.size() >
        maximumFilesystemExclusionsPerRoot) {
      return false;
    }

    SearchFilesystemRoot normalizedRoot;
    if (!normalizeRootPath(root.path, normalizedRoot.path) ||
        seenRoots.contains(normalizedRoot.path)) {
      return false;
    }
    seenRoots.insert(normalizedRoot.path);
    textBytes += normalizedRoot.path.toUtf8().size();
    if (textBytes > maximumFilesystemSettingsTextBytes) {
      return false;
    }

    QSet<QString> seenExclusions;
    normalizedRoot.excludedRelativePathPrefixes.reserve(
        root.excludedRelativePathPrefixes.size());
    for (const auto &exclusion : root.excludedRelativePathPrefixes) {
      QString normalizedExclusion;
      if (!normalizeExcludedRelativePathPrefix(exclusion,
                                               normalizedExclusion) ||
          seenExclusions.contains(normalizedExclusion)) {
        return false;
      }
      seenExclusions.insert(normalizedExclusion);
      textBytes += normalizedExclusion.toUtf8().size();
      if (textBytes > maximumFilesystemSettingsTextBytes) {
        return false;
      }
      normalizedRoot.excludedRelativePathPrefixes.append(
          std::move(normalizedExclusion));
    }
    candidate.append(std::move(normalizedRoot));
  }

  normalized = std::move(candidate);
  return true;
}

[[nodiscard]] inline bool
isValidExperience(const SearchExperienceConfig &experience) {
  return isValidSurfaceMode(experience.defaultSurfaceMode) &&
         isValidWebEngine(experience.webEngine);
}

[[nodiscard]] inline bool
normalizeFilesystem(const SearchFilesystemConfig &input,
                    SearchFilesystemConfig &normalized) {
  if ((input.enabled && input.roots.isEmpty()) ||
      !isValidFilesystemInputSize(input.maximumExtractedInputSize) ||
      (input.searchEmbeddedGpsLocation && !input.searchMediaMetadata) ||
      (input.showMatchedExcerpts && !hasExtractedFilesystemSource(input))) {
    return false;
  }
  normalized = input;
  return normalizeFilesystemRoots(input.roots, normalized.roots);
}

} // namespace SearchSettings
} // namespace HyprShelld

Q_DECLARE_METATYPE(HyprShelld::SearchFilesystemRoot)
Q_DECLARE_METATYPE(HyprShelld::SearchFilesystemRoots)
