#include "application_ranker.h"

#include <QChar>
#include <QHash>

#include <algorithm>
#include <compare>
#include <limits>
#include <optional>
#include <utility>

namespace HyprShelld::Launchd {
namespace {

using Scalars = QList<uint>;

struct MatchCompactness final {
  qsizetype internalGaps = 0;
  qsizetype fieldExcess = 0;

  friend auto operator<=>(const MatchCompactness &,
                          const MatchCompactness &) = default;
};

struct FieldMatch final {
  ApplicationMatchField field = ApplicationMatchField::Name;
  qsizetype position = 0;
  qsizetype span = 0;
  MatchCompactness compactness;
};

struct RecordMatch final {
  ApplicationMatchClass matchClass = ApplicationMatchClass::ExactName;
  FieldMatch fieldMatch;
};

struct RankKey final {
  ApplicationMatchClass matchClass = ApplicationMatchClass::ExactName;
  ApplicationMatchField field = ApplicationMatchField::Name;
  qsizetype position = 0;
  MatchCompactness compactness;
  qsizetype favoriteOrdinal = std::numeric_limits<qsizetype>::max();
  QStringView normalizedName;
  QStringView desktopId;
};

struct Candidate final {
  const ApplicationRecord *application = nullptr;
  RecordMatch match;
  RankKey key;
};

[[nodiscard]] bool scalarRangeEquals(const Scalars &field,
                                     const qsizetype position,
                                     const Scalars &query) {
  if (position < 0 || position > field.size() ||
      query.size() > field.size() - position) {
    return false;
  }
  for (qsizetype index = 0; index < query.size(); ++index) {
    if (field.at(position + index) != query.at(index))
      return false;
  }
  return true;
}

[[nodiscard]] std::optional<qsizetype>
scalarSubstringPosition(const Scalars &field, const Scalars &query,
                        const qsizetype firstPosition = 0) {
  if (query.isEmpty() || query.size() > field.size())
    return std::nullopt;
  const auto lastPosition = field.size() - query.size();
  for (auto position = std::max<qsizetype>(0, firstPosition);
       position <= lastPosition; ++position) {
    if (scalarRangeEquals(field, position, query))
      return position;
  }
  return std::nullopt;
}

[[nodiscard]] bool isWordScalar(const uint scalar) {
  const auto category = QChar::category(static_cast<char32_t>(scalar));
  return QChar::isLetterOrNumber(static_cast<char32_t>(scalar)) ||
         category == QChar::Mark_NonSpacing ||
         category == QChar::Mark_SpacingCombining ||
         category == QChar::Mark_Enclosing;
}

[[nodiscard]] MatchCompactness compactness(const qsizetype fieldSize,
                                           const qsizetype querySize,
                                           const qsizetype span) {
  return {
      .internalGaps = span - querySize,
      .fieldExcess = fieldSize - querySize,
  };
}

[[nodiscard]] FieldMatch contiguousMatch(const ApplicationMatchField field,
                                         const qsizetype position,
                                         const Scalars &fieldScalars,
                                         const Scalars &query) {
  return {
      .field = field,
      .position = position,
      .span = query.size(),
      .compactness =
          compactness(fieldScalars.size(), query.size(), query.size()),
  };
}

[[nodiscard]] bool fieldMatchLess(const FieldMatch &left,
                                  const FieldMatch &right) {
  if (left.field != right.field)
    return left.field < right.field;
  if (left.position != right.position) {
    return left.position < right.position;
  }
  return left.compactness < right.compactness;
}

void retainBetter(std::optional<FieldMatch> &current, FieldMatch candidate) {
  if (!current || fieldMatchLess(candidate, *current)) {
    current = std::move(candidate);
  }
}

[[nodiscard]] std::optional<FieldMatch> wordPrefixMatch(const Scalars &field,
                                                        const Scalars &query) {
  auto position = scalarSubstringPosition(field, query, 1);
  while (position) {
    if (!isWordScalar(field.at(*position - 1))) {
      return contiguousMatch(ApplicationMatchField::Name, *position, field,
                             query);
    }
    position = scalarSubstringPosition(field, query, *position + 1);
  }
  return std::nullopt;
}

[[nodiscard]] std::optional<FieldMatch>
subsequenceMatch(const ApplicationMatchField matchField, const Scalars &field,
                 const Scalars &query) {
  if (query.size() < 2 || query.size() > maximumSubsequenceQueryScalars ||
      field.size() > maximumSubsequenceFieldScalars ||
      query.size() > field.size()) {
    return std::nullopt;
  }

  // Position precedes compactness in the rank key. For one start, taking
  // each earliest continuation also minimizes the final span, so the first
  // successful walk is the lexicographically best match for this field.
  for (qsizetype start = 0; start < field.size(); ++start) {
    if (field.at(start) != query.first())
      continue;

    auto cursor = start + 1;
    qsizetype queryIndex = 1;
    for (; queryIndex < query.size(); ++queryIndex) {
      while (cursor < field.size() &&
             field.at(cursor) != query.at(queryIndex)) {
        ++cursor;
      }
      if (cursor == field.size())
        break;
      ++cursor;
    }
    if (queryIndex == query.size()) {
      const auto span = cursor - start;
      return FieldMatch{
          .field = matchField,
          .position = start,
          .span = span,
          .compactness = compactness(field.size(), query.size(), span),
      };
    }
  }
  return std::nullopt;
}

[[nodiscard]] std::optional<RecordMatch>
matchRecord(const ApplicationRecord &application, const Scalars &query) {
  const auto name = application.normalizedName().toUcs4();
  if (name == query) {
    return RecordMatch{
        .matchClass = ApplicationMatchClass::ExactName,
        .fieldMatch =
            contiguousMatch(ApplicationMatchField::Name, 0, name, query),
    };
  }
  if (scalarRangeEquals(name, 0, query)) {
    return RecordMatch{
        .matchClass = ApplicationMatchClass::NamePrefix,
        .fieldMatch =
            contiguousMatch(ApplicationMatchField::Name, 0, name, query),
    };
  }
  if (const auto match = wordPrefixMatch(name, query)) {
    return RecordMatch{
        .matchClass = ApplicationMatchClass::NameWordPrefix,
        .fieldMatch = *match,
    };
  }
  if (const auto position = scalarSubstringPosition(name, query)) {
    return RecordMatch{
        .matchClass = ApplicationMatchClass::NameSubstring,
        .fieldMatch = contiguousMatch(ApplicationMatchField::Name, *position,
                                      name, query),
    };
  }

  const auto genericName = application.normalizedGenericName().toUcs4();
  std::optional<FieldMatch> genericOrKeyword;
  if (scalarRangeEquals(genericName, 0, query)) {
    retainBetter(genericOrKeyword,
                 contiguousMatch(ApplicationMatchField::GenericName, 0,
                                 genericName, query));
  }
  for (const auto &keywordText : application.normalizedKeywords()) {
    const auto keyword = keywordText.toUcs4();
    if (scalarRangeEquals(keyword, 0, query)) {
      retainBetter(
          genericOrKeyword,
          contiguousMatch(ApplicationMatchField::Keyword, 0, keyword, query));
    }
  }
  if (genericOrKeyword) {
    return RecordMatch{
        .matchClass = ApplicationMatchClass::GenericOrKeywordPrefix,
        .fieldMatch = *genericOrKeyword,
    };
  }

  if (const auto position = scalarSubstringPosition(genericName, query)) {
    retainBetter(genericOrKeyword,
                 contiguousMatch(ApplicationMatchField::GenericName, *position,
                                 genericName, query));
  }
  for (const auto &keywordText : application.normalizedKeywords()) {
    const auto keyword = keywordText.toUcs4();
    if (const auto position = scalarSubstringPosition(keyword, query)) {
      retainBetter(genericOrKeyword,
                   contiguousMatch(ApplicationMatchField::Keyword, *position,
                                   keyword, query));
    }
  }
  if (genericOrKeyword) {
    return RecordMatch{
        .matchClass = ApplicationMatchClass::GenericOrKeywordSubstring,
        .fieldMatch = *genericOrKeyword,
    };
  }

  std::optional<FieldMatch> subsequence;
  if (const auto match =
          subsequenceMatch(ApplicationMatchField::Name, name, query)) {
    retainBetter(subsequence, *match);
  }
  if (const auto match = subsequenceMatch(ApplicationMatchField::GenericName,
                                          genericName, query)) {
    retainBetter(subsequence, *match);
  }
  for (const auto &keywordText : application.normalizedKeywords()) {
    if (const auto match = subsequenceMatch(ApplicationMatchField::Keyword,
                                            keywordText.toUcs4(), query)) {
      retainBetter(subsequence, *match);
    }
  }
  if (subsequence) {
    return RecordMatch{
        .matchClass = ApplicationMatchClass::OrderedSubsequence,
        .fieldMatch = *subsequence,
    };
  }
  return std::nullopt;
}

[[nodiscard]] bool rankKeyLess(const RankKey &left, const RankKey &right) {
  if (left.matchClass != right.matchClass) {
    return left.matchClass < right.matchClass;
  }
  if (left.field != right.field)
    return left.field < right.field;
  if (left.position != right.position) {
    return left.position < right.position;
  }
  if (left.compactness != right.compactness) {
    return left.compactness < right.compactness;
  }
  if (left.favoriteOrdinal != right.favoriteOrdinal) {
    return left.favoriteOrdinal < right.favoriteOrdinal;
  }
  const auto nameOrder =
      left.normalizedName.compare(right.normalizedName, Qt::CaseSensitive);
  if (nameOrder != 0)
    return nameOrder < 0;
  return left.desktopId.compare(right.desktopId, Qt::CaseSensitive) < 0;
}

} // namespace

RankedApplication::RankedApplication(ApplicationRecord application,
                                     const ApplicationMatchClass matchClass,
                                     const ApplicationMatchField matchField,
                                     const qsizetype matchPosition,
                                     const qsizetype matchSpan)
    : application_(std::move(application)), matchClass_(matchClass),
      matchField_(matchField), matchPosition_(matchPosition),
      matchSpan_(matchSpan) {}

const ApplicationRecord &RankedApplication::application() const {
  return application_;
}

ApplicationMatchClass RankedApplication::matchClass() const {
  return matchClass_;
}

ApplicationMatchField RankedApplication::matchField() const {
  return matchField_;
}

qsizetype RankedApplication::matchPosition() const { return matchPosition_; }

qsizetype RankedApplication::matchSpan() const { return matchSpan_; }

QVector<RankedApplication> ApplicationRanker::rank(
    const QVector<ApplicationRecord> &applications, const QStringView query,
    const QStringList &favoriteDesktopIds, const qsizetype limit) {
  const auto boundedLimit =
      std::clamp<qsizetype>(limit, 0, maximumRankedApplications);
  const auto normalizedQuery = normalizeApplicationSearchText(query);
  if (boundedLimit == 0 || normalizedQuery.isEmpty())
    return {};
  const auto queryScalars = normalizedQuery.toUcs4();

  QHash<QString, qsizetype> favoriteOrdinals;
  favoriteOrdinals.reserve(favoriteDesktopIds.size());
  for (qsizetype index = 0; index < favoriteDesktopIds.size(); ++index) {
    const auto &desktopId = favoriteDesktopIds.at(index);
    if (!favoriteOrdinals.contains(desktopId)) {
      favoriteOrdinals.insert(desktopId, index);
    }
  }

  QVector<Candidate> candidates;
  candidates.reserve(applications.size());
  for (const auto &application : applications) {
    const auto match = matchRecord(application, queryScalars);
    if (!match)
      continue;
    const auto favorite = favoriteOrdinals.constFind(application.desktopId());
    const auto favoriteOrdinal = favorite == favoriteOrdinals.constEnd()
                                     ? std::numeric_limits<qsizetype>::max()
                                     : favorite.value();
    candidates.append(Candidate{
        .application = &application,
        .match = *match,
        .key =
            RankKey{
                .matchClass = match->matchClass,
                .field = match->fieldMatch.field,
                .position = match->fieldMatch.position,
                .compactness = match->fieldMatch.compactness,
                .favoriteOrdinal = favoriteOrdinal,
                .normalizedName = application.normalizedName(),
                .desktopId = application.desktopId(),
            },
    });
  }

  const auto candidateLess = [](const Candidate &left, const Candidate &right) {
    return rankKeyLess(left.key, right.key);
  };
  if (candidates.size() > boundedLimit) {
    const auto middle = candidates.begin() + boundedLimit;
    std::partial_sort(candidates.begin(), middle, candidates.end(),
                      candidateLess);
    candidates.erase(middle, candidates.end());
  } else {
    std::sort(candidates.begin(), candidates.end(), candidateLess);
  }

  QVector<RankedApplication> results;
  results.reserve(candidates.size());
  for (const auto &candidate : candidates) {
    results.append(RankedApplication(
        *candidate.application, candidate.match.matchClass,
        candidate.match.fieldMatch.field, candidate.match.fieldMatch.position,
        candidate.match.fieldMatch.span));
  }
  return results;
}

} // namespace HyprShelld::Launchd
