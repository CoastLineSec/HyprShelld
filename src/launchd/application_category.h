#pragma once

#include "application_record.h"

#include <QString>
#include <QVector>

#include <array>

namespace HyprShelld::Launchd {

enum class ApplicationCategory {
  All,
  Favorites,
  Development,
  Internet,
  Office,
  Graphics,
  AudioVideo,
  Games,
  System,
  Utilities,
  Other,
};

inline constexpr std::array<ApplicationCategory, 11> fixedApplicationCategories{
    ApplicationCategory::All,         ApplicationCategory::Favorites,
    ApplicationCategory::Development, ApplicationCategory::Internet,
    ApplicationCategory::Office,      ApplicationCategory::Graphics,
    ApplicationCategory::AudioVideo,  ApplicationCategory::Games,
    ApplicationCategory::System,      ApplicationCategory::Utilities,
    ApplicationCategory::Other,
};

[[nodiscard]] QString applicationCategoryName(ApplicationCategory category);

// All and Favorites are projections, not freedesktop categories. This returns
// the fixed product categories derived from an application's category tokens.
[[nodiscard]] QVector<ApplicationCategory>
mappedApplicationCategories(const ApplicationRecord &application);

[[nodiscard]] bool
applicationBelongsToCategory(const ApplicationRecord &application,
                             ApplicationCategory category);

} // namespace HyprShelld::Launchd
