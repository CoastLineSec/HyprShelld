#pragma once

#include <QLocale>
#include <QSet>
#include <QStringList>

#include <algorithm>

namespace HyprShelld::TimePreferences {

[[nodiscard]] inline bool isValidHourCycle(const QString &cycle) {
  return cycle == QStringLiteral("12h") || cycle == QStringLiteral("24h");
}

[[nodiscard]] inline QStringList supportedLocaleNames() {
  static const QStringList names = [] {
    QSet<QString> unique{QStringLiteral("C")};
    for (const auto &locale : QLocale::matchingLocales(
             QLocale::AnyLanguage, QLocale::AnyScript, QLocale::AnyTerritory))
      unique.insert(locale.bcp47Name());
    auto result = unique.values();
    std::sort(result.begin(), result.end());
    return result;
  }();
  return names;
}

[[nodiscard]] inline bool isValidLocale(const QString &name) {
  if (name.isEmpty())
    return true;
  // QLocale's constructor silently falls back for unknown names. Membership
  // in Qt's actual locale catalog prevents that fallback becoming saved input.
  static const QSet<QString> names = [] {
    const auto canonical = supportedLocaleNames();
    QSet<QString> result(canonical.cbegin(), canonical.cend());
    for (const auto &locale : QLocale::matchingLocales(
             QLocale::AnyLanguage, QLocale::AnyScript, QLocale::AnyTerritory)) {
      result.insert(locale.name());
      result.insert(QString(locale.name()).replace(u'_', u'-'));
      result.insert(QString(locale.bcp47Name()).replace(u'-', u'_'));
      const auto fullName = QLocale::languageToCode(locale.language()) + u'_' +
                            QLocale::scriptToCode(locale.script()) + u'_' +
                            QLocale::territoryToCode(locale.territory());
      if (locale.language() != QLocale::C) {
        result.insert(fullName);
        result.insert(QString(fullName).replace(u'_', u'-'));
      }
    }
    return result;
  }();
  return names.contains(name);
}

[[nodiscard]] inline QString systemHourCycle(
    const QLocale &locale = QLocale::system()) {
  const auto pattern = locale.timeFormat(QLocale::ShortFormat);
  bool quoted = false;
  for (qsizetype index = 0; index < pattern.size(); ++index) {
    const auto character = pattern.at(index);
    if (character == u'\'') {
      if (index + 1 < pattern.size() && pattern.at(index + 1) == u'\'')
        ++index;
      else
        quoted = !quoted;
    } else if (!quoted && (character == u'A' || character == u'a')) {
      return QStringLiteral("12h");
    }
  }
  return QStringLiteral("24h");
}

} // namespace HyprShelld::TimePreferences
