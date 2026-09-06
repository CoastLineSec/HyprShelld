#include "application_category.h"

#include <QLatin1StringView>

namespace HyprShelld::Searchd {
namespace {

[[nodiscard]] bool hasToken(const QStringList &tokens,
                            const QLatin1StringView token) {
  return tokens.contains(token, Qt::CaseSensitive);
}

} // namespace

QString applicationCategoryName(const ApplicationCategory category) {
  switch (category) {
  case ApplicationCategory::All:
    return QStringLiteral("All");
  case ApplicationCategory::Favorites:
    return QStringLiteral("Favorites");
  case ApplicationCategory::Development:
    return QStringLiteral("Development");
  case ApplicationCategory::Internet:
    return QStringLiteral("Internet");
  case ApplicationCategory::Office:
    return QStringLiteral("Office");
  case ApplicationCategory::Graphics:
    return QStringLiteral("Graphics");
  case ApplicationCategory::AudioVideo:
    return QStringLiteral("Audio & Video");
  case ApplicationCategory::Games:
    return QStringLiteral("Games");
  case ApplicationCategory::System:
    return QStringLiteral("System");
  case ApplicationCategory::Utilities:
    return QStringLiteral("Utilities");
  case ApplicationCategory::Other:
    return QStringLiteral("Other");
  }
  return {};
}

QVector<ApplicationCategory>
mappedApplicationCategories(const ApplicationRecord &application) {
  const auto &tokens = application.freedesktopCategories();
  QVector<ApplicationCategory> result;

  if (hasToken(tokens, QLatin1StringView("Development"))) {
    result.append(ApplicationCategory::Development);
  }
  if (hasToken(tokens, QLatin1StringView("Network"))) {
    result.append(ApplicationCategory::Internet);
  }
  if (hasToken(tokens, QLatin1StringView("Office"))) {
    result.append(ApplicationCategory::Office);
  }
  if (hasToken(tokens, QLatin1StringView("Graphics"))) {
    result.append(ApplicationCategory::Graphics);
  }
  if (hasToken(tokens, QLatin1StringView("AudioVideo")) ||
      hasToken(tokens, QLatin1StringView("Audio")) ||
      hasToken(tokens, QLatin1StringView("Video"))) {
    result.append(ApplicationCategory::AudioVideo);
  }
  if (hasToken(tokens, QLatin1StringView("Game"))) {
    result.append(ApplicationCategory::Games);
  }
  if (hasToken(tokens, QLatin1StringView("System")) ||
      hasToken(tokens, QLatin1StringView("Settings"))) {
    result.append(ApplicationCategory::System);
  }
  if (hasToken(tokens, QLatin1StringView("Utility"))) {
    result.append(ApplicationCategory::Utilities);
  }

  if (result.isEmpty())
    result.append(ApplicationCategory::Other);
  return result;
}

bool applicationBelongsToCategory(const ApplicationRecord &application,
                                  const ApplicationCategory category) {
  if (category == ApplicationCategory::All)
    return true;
  if (category == ApplicationCategory::Favorites)
    return false;
  return mappedApplicationCategories(application).contains(category);
}

} // namespace HyprShelld::Searchd
