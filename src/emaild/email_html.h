#pragma once

#include <QString>
#include <QStringView>
#include <QVariantList>

namespace HyprShelld::Emaild {

inline constexpr qsizetype maximumPlainBodyBytes = 512 * 1024;
inline constexpr qsizetype maximumHtmlBodyBytes = 512 * 1024;

struct CleanEmailHtml final {
  QString fragment;
  QString plainText;
  QString linksJson;
};

[[nodiscard]] CleanEmailHtml cleanEmailHtml(QStringView html);

[[nodiscard]] QString plainLinksJson(QStringView text);
[[nodiscard]] QVariantList reviewLinks(const QString &linksJson);

} // namespace HyprShelld::Emaild
