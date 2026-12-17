#pragma once

#include <QString>
#include <QStringView>

namespace HyprShelld::Emaild {

inline constexpr qsizetype maximumPlainBodyBytes = 512 * 1024;
inline constexpr qsizetype maximumHtmlBodyBytes = 512 * 1024;

struct CleanEmailHtml final {
  QString fragment;
  QString plainText;
};

[[nodiscard]] CleanEmailHtml cleanEmailHtml(QStringView html);

} // namespace HyprShelld::Emaild
