#pragma once

#include "application_record.h"

#include <QStringList>
#include <QVector>

namespace HyprShelld::Launchd {

inline constexpr qsizetype maximumRankedApplications = 256;
inline constexpr qsizetype maximumSubsequenceQueryScalars = 64;
inline constexpr qsizetype maximumSubsequenceFieldScalars = 256;

enum class ApplicationMatchClass {
  ExactName,
  NamePrefix,
  NameWordPrefix,
  NameSubstring,
  GenericOrKeywordPrefix,
  GenericOrKeywordSubstring,
  OrderedSubsequence,
};

enum class ApplicationMatchField {
  Name,
  GenericName,
  Keyword,
};

class RankedApplication final {
public:
  RankedApplication(ApplicationRecord application,
                    ApplicationMatchClass matchClass,
                    ApplicationMatchField matchField, qsizetype matchPosition,
                    qsizetype matchSpan);

  [[nodiscard]] const ApplicationRecord &application() const;
  [[nodiscard]] ApplicationMatchClass matchClass() const;
  [[nodiscard]] ApplicationMatchField matchField() const;
  [[nodiscard]] qsizetype matchPosition() const;
  [[nodiscard]] qsizetype matchSpan() const;

  friend bool operator==(const RankedApplication &,
                         const RankedApplication &) = default;

private:
  ApplicationRecord application_;
  ApplicationMatchClass matchClass_ = ApplicationMatchClass::ExactName;
  ApplicationMatchField matchField_ = ApplicationMatchField::Name;
  qsizetype matchPosition_ = 0;
  qsizetype matchSpan_ = 0;
};

class ApplicationRanker final {
public:
  [[nodiscard]] static QVector<RankedApplication>
  rank(const QVector<ApplicationRecord> &applications, QStringView query,
       const QStringList &favoriteDesktopIds = {}, qsizetype limit = 32);
};

} // namespace HyprShelld::Launchd
