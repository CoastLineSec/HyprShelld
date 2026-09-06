#include "web_search_provider.h"

#include <QChar>
#include <QRegularExpression>
#include <QUrlQuery>

#include <utility>

namespace HyprShelld::Searchd {
namespace {

struct QueryValidationResult final {
  WebSearchUrlStatus status = WebSearchUrlStatus::InvalidUnicode;
  QString normalized;
};

[[nodiscard]] bool isUnicodeNoncharacter(const char32_t scalar) {
  return (scalar >= 0xfdd0 && scalar <= 0xfdef) ||
         (scalar <= 0x10ffff && (scalar & 0xffff) >= 0xfffe);
}

[[nodiscard]] WebSearchUrlStatus validateUnicode(const QStringView text) {
  for (qsizetype index = 0; index < text.size(); ++index) {
    char32_t scalar = text.at(index).unicode();
    if (text.at(index).isHighSurrogate()) {
      if (index + 1 >= text.size() || !text.at(index + 1).isLowSurrogate()) {
        return WebSearchUrlStatus::InvalidUnicode;
      }
      const auto high = text.at(index);
      ++index;
      scalar = QChar::surrogateToUcs4(high, text.at(index));
    } else if (text.at(index).isLowSurrogate()) {
      return WebSearchUrlStatus::InvalidUnicode;
    }

    if (isUnicodeNoncharacter(scalar)) {
      return WebSearchUrlStatus::InvalidUnicode;
    }

    const auto category = QChar::category(scalar);
    if (category == QChar::Other_Control || category == QChar::Separator_Line ||
        category == QChar::Separator_Paragraph) {
      return WebSearchUrlStatus::ControlCharacter;
    }
  }
  return WebSearchUrlStatus::Ready;
}

[[nodiscard]] QueryValidationResult
validateAndNormalizeQuery(const QStringView query) {
  if (query.size() > maximumWebSearchQueryCodeUnits) {
    return {.status = WebSearchUrlStatus::QueryTooLong, .normalized = {}};
  }

  const auto inputStatus = validateUnicode(query);
  if (inputStatus != WebSearchUrlStatus::Ready) {
    return {.status = inputStatus, .normalized = {}};
  }

  auto normalized =
      query.toString().normalized(QString::NormalizationForm_KC).simplified();
  if (normalized.isEmpty()) {
    return {.status = WebSearchUrlStatus::EmptyQuery, .normalized = {}};
  }
  if (normalized.size() > maximumWebSearchQueryCodeUnits) {
    return {.status = WebSearchUrlStatus::QueryTooLong, .normalized = {}};
  }

  const auto normalizedStatus = validateUnicode(normalized);
  if (normalizedStatus != WebSearchUrlStatus::Ready) {
    return {.status = normalizedStatus, .normalized = {}};
  }
  return {.status = WebSearchUrlStatus::Ready,
          .normalized = std::move(normalized)};
}

[[nodiscard]] bool validIdentifier(const QString &value) {
  static const QRegularExpression expression(
      QStringLiteral("^[a-z0-9][a-z0-9-]{0,63}$"));
  return expression.match(value).hasMatch();
}

[[nodiscard]] bool validDisplayName(const QString &value) {
  return !value.isEmpty() && value.size() <= 64 &&
         validateUnicode(value) == WebSearchUrlStatus::Ready;
}

[[nodiscard]] bool validOrigin(const QUrl &origin) {
  static const QRegularExpression hostExpression(
      QStringLiteral("^[a-z0-9](?:[a-z0-9.-]*[a-z0-9])?$"));

  if (!origin.isValid() || origin.isRelative() ||
      origin.scheme() != QStringLiteral("https") || origin.host().isEmpty() ||
      !hostExpression.match(origin.host()).hasMatch() ||
      origin.port(-1) != -1 || !origin.userName().isEmpty() ||
      !origin.password().isEmpty() || !origin.path().isEmpty() ||
      origin.hasQuery() || !origin.fragment().isEmpty()) {
    return false;
  }

  QUrl reconstructed;
  reconstructed.setScheme(QStringLiteral("https"));
  reconstructed.setHost(origin.host());
  return reconstructed == origin;
}

[[nodiscard]] bool validPath(const QString &path) {
  static const QRegularExpression pathExpression(
      QStringLiteral("^/(?:[A-Za-z0-9._~-]+/)*[A-Za-z0-9._~-]*$"));
  return pathExpression.match(path).hasMatch() && !path.contains(u"/../") &&
         !path.endsWith(u"/..") && !path.contains(u"/./") &&
         !path.endsWith(u"/.");
}

[[nodiscard]] bool validQueryParameter(const QString &parameter) {
  static const QRegularExpression expression(
      QStringLiteral("^[a-z][a-z0-9_]{0,31}$"));
  return expression.match(parameter).hasMatch();
}

[[nodiscard]] bool validProvider(const WebSearchProvider &provider) {
  return validIdentifier(provider.id()) && validDisplayName(provider.name()) &&
         validOrigin(provider.endpoint().origin()) &&
         validPath(provider.endpoint().path()) &&
         validQueryParameter(provider.endpoint().queryParameter());
}

[[nodiscard]] bool sameOrigin(const QUrl &url, const QUrl &origin) {
  return url.scheme() == origin.scheme() && url.host() == origin.host() &&
         url.port(-1) == origin.port(-1) && url.userName().isEmpty() &&
         url.password().isEmpty();
}

[[nodiscard]] bool validConstructedUrl(const WebSearchProvider &provider,
                                       const QString &normalizedQuery,
                                       const QUrl &url) {
  const auto &endpoint = provider.endpoint();
  if (!url.isValid() || url.isRelative() ||
      !sameOrigin(url, endpoint.origin()) || url.path() != endpoint.path() ||
      !url.fragment().isEmpty() || !url.hasQuery()) {
    return false;
  }

  const QUrlQuery parsed(url);
  const auto items = parsed.queryItems(QUrl::FullyDecoded);
  if (items.size() != 1 ||
      items.constFirst().first != endpoint.queryParameter() ||
      items.constFirst().second != normalizedQuery) {
    return false;
  }

  const auto encodedQuery = parsed.query(QUrl::FullyEncoded).toUtf8();
  const auto expectedPrefix = endpoint.queryParameter().toUtf8() + '=';
  return encodedQuery.startsWith(expectedPrefix) &&
         !encodedQuery.sliced(expectedPrefix.size()).contains('&');
}

} // namespace

class WebSearchProviderCatalog final {
public:
  [[nodiscard]] static BuiltInWebSearchProviders create() {
    const auto endpoint = [](const char *origin, const char *path,
                             const char *queryParameter) {
      return WebSearchEndpoint(QUrl(QString::fromLatin1(origin)),
                               QString::fromLatin1(path),
                               QString::fromLatin1(queryParameter));
    };
    const auto provider = [&endpoint](const std::size_t index,
                                      const char *displayName,
                                      const char *origin, const char *path,
                                      const char *queryParameter) {
      return WebSearchProvider(SearchSettings::webEngines.at(index).toString(),
                               QString::fromLatin1(displayName),
                               endpoint(origin, path, queryParameter));
    };

    return {{
        provider(0, "DuckDuckGo", "https://duckduckgo.com", "/", "q"),
        provider(1, "Google", "https://www.google.com", "/search", "q"),
        provider(2, "Microsoft Bing", "https://www.bing.com", "/search", "q"),
        provider(3, "Brave Search", "https://search.brave.com", "/search", "q"),
        provider(4, "Startpage", "https://www.startpage.com", "/sp/search",
                 "q"),
        provider(5, "Ecosia", "https://www.ecosia.org", "/search", "q"),
        provider(6, "Yahoo", "https://search.yahoo.com", "/search", "p"),
        provider(7, "Qwant", "https://www.qwant.com", "/", "q"),
        provider(8, "Kagi", "https://kagi.com", "/search", "q"),
        provider(9, "Mojeek", "https://www.mojeek.com", "/search", "q"),
    }};
  }
};

WebSearchEndpoint::WebSearchEndpoint(QUrl origin, QString path,
                                     QString queryParameter)
    : origin_(std::move(origin)), path_(std::move(path)),
      queryParameter_(std::move(queryParameter)) {}

const QUrl &WebSearchEndpoint::origin() const { return origin_; }

const QString &WebSearchEndpoint::path() const { return path_; }

const QString &WebSearchEndpoint::queryParameter() const {
  return queryParameter_;
}

WebSearchProvider::WebSearchProvider(QString id, QString name,
                                     WebSearchEndpoint endpoint)
    : id_(std::move(id)), name_(std::move(name)),
      endpoint_(std::move(endpoint)) {}

const QString &WebSearchProvider::id() const { return id_; }

const QString &WebSearchProvider::name() const { return name_; }

const WebSearchEndpoint &WebSearchProvider::endpoint() const {
  return endpoint_;
}

bool WebSearchUrlResult::accepted() const {
  return status == WebSearchUrlStatus::Ready;
}

const BuiltInWebSearchProviders &builtInWebSearchProviders() {
  static const auto providers = WebSearchProviderCatalog::create();
  return providers;
}

const WebSearchProvider &defaultWebSearchProvider() {
  const auto *provider =
      findWebSearchProvider(SearchSettings::defaultWebEngine);
  Q_ASSERT(provider);
  return *provider;
}

const WebSearchProvider *findWebSearchProvider(const QStringView providerId) {
  for (const auto &provider : builtInWebSearchProviders()) {
    if (provider.id() == providerId) {
      return &provider;
    }
  }
  return nullptr;
}

WebSearchUrlResult buildWebSearchUrl(const QStringView providerId,
                                     const QStringView query) {
  const auto *provider = findWebSearchProvider(providerId);
  if (!provider) {
    return {.status = WebSearchUrlStatus::UnknownProvider,
            .url = {},
            .normalizedQuery = {}};
  }
  if (!validProvider(*provider)) {
    return {.status = WebSearchUrlStatus::InvalidProviderDescriptor,
            .url = {},
            .normalizedQuery = {}};
  }

  auto validatedQuery = validateAndNormalizeQuery(query);
  if (validatedQuery.status != WebSearchUrlStatus::Ready) {
    return {.status = validatedQuery.status, .url = {}, .normalizedQuery = {}};
  }

  QUrl url = provider->endpoint().origin();
  url.setPath(provider->endpoint().path(), QUrl::DecodedMode);
  QUrlQuery urlQuery;
  const auto encodedValue = QUrl::toPercentEncoding(validatedQuery.normalized);
  urlQuery.addQueryItem(provider->endpoint().queryParameter(),
                        QString::fromLatin1(encodedValue));
  url.setQuery(urlQuery);

  if (!validConstructedUrl(*provider, validatedQuery.normalized, url)) {
    return {.status = WebSearchUrlStatus::UrlConstructionFailed,
            .url = {},
            .normalizedQuery = {}};
  }
  return {.status = WebSearchUrlStatus::Ready,
          .url = std::move(url),
          .normalizedQuery = std::move(validatedQuery.normalized)};
}

} // namespace HyprShelld::Searchd
