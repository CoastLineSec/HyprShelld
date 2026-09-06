#pragma once

#include "config/search_web_engines.h"

#include <QString>
#include <QStringView>
#include <QUrl>
#include <QtTypes>

#include <array>

namespace HyprShelld::Searchd {

inline constexpr std::size_t builtInWebSearchProviderCount =
    SearchSettings::webEngines.size();
inline constexpr qsizetype maximumWebSearchQueryCodeUnits = 512;

class WebSearchProviderCatalog;

class WebSearchEndpoint final {
public:
  WebSearchEndpoint(const WebSearchEndpoint &) = default;
  WebSearchEndpoint(WebSearchEndpoint &&) noexcept = default;
  WebSearchEndpoint &operator=(const WebSearchEndpoint &) = default;
  WebSearchEndpoint &operator=(WebSearchEndpoint &&) noexcept = default;
  ~WebSearchEndpoint() = default;

  [[nodiscard]] const QUrl &origin() const;
  [[nodiscard]] const QString &path() const;
  [[nodiscard]] const QString &queryParameter() const;

  friend bool operator==(const WebSearchEndpoint &,
                         const WebSearchEndpoint &) = default;

private:
  friend class WebSearchProviderCatalog;

  WebSearchEndpoint(QUrl origin, QString path, QString queryParameter);

  QUrl origin_;
  QString path_;
  QString queryParameter_;
};

class WebSearchProvider final {
public:
  WebSearchProvider(const WebSearchProvider &) = default;
  WebSearchProvider(WebSearchProvider &&) noexcept = default;
  WebSearchProvider &operator=(const WebSearchProvider &) = default;
  WebSearchProvider &operator=(WebSearchProvider &&) noexcept = default;
  ~WebSearchProvider() = default;

  [[nodiscard]] const QString &id() const;
  [[nodiscard]] const QString &name() const;
  [[nodiscard]] const WebSearchEndpoint &endpoint() const;

  friend bool operator==(const WebSearchProvider &,
                         const WebSearchProvider &) = default;

private:
  friend class WebSearchProviderCatalog;

  WebSearchProvider(QString id, QString name, WebSearchEndpoint endpoint);

  QString id_;
  QString name_;
  WebSearchEndpoint endpoint_;
};

using BuiltInWebSearchProviders =
    std::array<WebSearchProvider, builtInWebSearchProviderCount>;

enum class WebSearchUrlStatus {
  Ready,
  UnknownProvider,
  EmptyQuery,
  QueryTooLong,
  InvalidUnicode,
  ControlCharacter,
  InvalidProviderDescriptor,
  UrlConstructionFailed,
};

struct WebSearchUrlResult final {
  WebSearchUrlStatus status = WebSearchUrlStatus::UrlConstructionFailed;
  QUrl url;
  QString normalizedQuery;

  [[nodiscard]] bool accepted() const;
};

// This is a closed immutable catalog. Callers select by stable ID and cannot
// supply an endpoint or URL template.
[[nodiscard]] const BuiltInWebSearchProviders &builtInWebSearchProviders();
[[nodiscard]] const WebSearchProvider &defaultWebSearchProvider();
[[nodiscard]] const WebSearchProvider *
findWebSearchProvider(QStringView providerId);

// Construction is local and side-effect free. It does not resolve a host,
// contact a provider, open a browser, or retain the query.
[[nodiscard]] WebSearchUrlResult buildWebSearchUrl(QStringView providerId,
                                                   QStringView query);

} // namespace HyprShelld::Searchd
