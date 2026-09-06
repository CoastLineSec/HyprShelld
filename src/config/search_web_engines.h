#pragma once

#include <QStringView>

#include <array>

namespace HyprShelld::SearchSettings {

inline constexpr QStringView defaultWebEngine = u"duckduckgo";
inline constexpr std::array<QStringView, 10> webEngines{
    u"duckduckgo", u"google", u"bing",  u"brave", u"startpage",
    u"ecosia",     u"yahoo",  u"qwant", u"kagi",  u"mojeek",
};

[[nodiscard]] inline bool isValidWebEngine(const QStringView engine) {
  for (const auto candidate : webEngines) {
    if (engine == candidate) {
      return true;
    }
  }
  return false;
}

} // namespace HyprShelld::SearchSettings
