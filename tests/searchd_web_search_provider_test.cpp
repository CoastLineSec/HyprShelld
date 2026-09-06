#include "searchd/web_search_provider.h"

#include <QUrlQuery>
#include <QtTest>

#include <array>

using namespace HyprShelld::Searchd;

namespace {

struct ExpectedProvider final {
  const char *id;
  const char *name;
  const char *host;
  const char *path;
  const char *queryParameter;
};

constexpr std::array<ExpectedProvider, builtInWebSearchProviderCount>
    expectedProviders{{
        {"duckduckgo", "DuckDuckGo", "duckduckgo.com", "/", "q"},
        {"google", "Google", "www.google.com", "/search", "q"},
        {"bing", "Microsoft Bing", "www.bing.com", "/search", "q"},
        {"brave", "Brave Search", "search.brave.com", "/search", "q"},
        {"startpage", "Startpage", "www.startpage.com", "/sp/search", "q"},
        {"ecosia", "Ecosia", "www.ecosia.org", "/search", "q"},
        {"yahoo", "Yahoo", "search.yahoo.com", "/search", "p"},
        {"qwant", "Qwant", "www.qwant.com", "/", "q"},
        {"kagi", "Kagi", "kagi.com", "/search", "q"},
        {"mojeek", "Mojeek", "www.mojeek.com", "/search", "q"},
    }};

} // namespace

class SearchdWebSearchProviderTest final : public QObject {
  Q_OBJECT

private slots:
  void locksTheClosedProviderCatalog() {
    const auto &providers = builtInWebSearchProviders();
    QCOMPARE(providers.size(), expectedProviders.size());

    for (std::size_t index = 0; index < expectedProviders.size(); ++index) {
      const auto &provider = providers.at(index);
      const auto &expected = expectedProviders.at(index);
      QCOMPARE(provider.id(), QString::fromLatin1(expected.id));
      QCOMPARE(provider.name(), QString::fromLatin1(expected.name));
      QCOMPARE(provider.endpoint().origin().scheme(), QStringLiteral("https"));
      QCOMPARE(provider.endpoint().origin().host(),
               QString::fromLatin1(expected.host));
      QCOMPARE(provider.endpoint().origin().port(-1), -1);
      QVERIFY(provider.endpoint().origin().path().isEmpty());
      QVERIFY(!provider.endpoint().origin().hasQuery());
      QVERIFY(provider.endpoint().origin().fragment().isEmpty());
      QCOMPARE(provider.endpoint().path(), QString::fromLatin1(expected.path));
      QCOMPARE(provider.endpoint().queryParameter(),
               QString::fromLatin1(expected.queryParameter));
    }
  }

  void keepsDuckDuckGoAsTheStrictDefault() {
    QCOMPARE(defaultWebSearchProvider().id(), QStringLiteral("duckduckgo"));
    QCOMPARE(findWebSearchProvider(u"duckduckgo"), &defaultWebSearchProvider());

    for (const auto &expected : expectedProviders) {
      const auto *provider =
          findWebSearchProvider(QString::fromLatin1(expected.id));
      QVERIFY(provider);
      QCOMPARE(provider->id(), QString::fromLatin1(expected.id));
    }

    QVERIFY(!findWebSearchProvider(u"DuckDuckGo"));
    QVERIFY(!findWebSearchProvider(u" duckduckgo"));
    QVERIFY(!findWebSearchProvider(u"duckduckgo "));
    QVERIFY(!findWebSearchProvider(u"unknown"));
    QVERIFY(!findWebSearchProvider({}));
  }

  void constructsOneExactParameterForEveryProvider() {
    for (const auto &provider : builtInWebSearchProviders()) {
      const auto result = buildWebSearchUrl(provider.id(), u"search phrase");
      QVERIFY(result.accepted());
      QCOMPARE(result.status, WebSearchUrlStatus::Ready);
      QCOMPARE(result.normalizedQuery, QStringLiteral("search phrase"));
      QCOMPARE(result.url.scheme(), QStringLiteral("https"));
      QCOMPARE(result.url.host(), provider.endpoint().origin().host());
      QCOMPARE(result.url.port(-1), -1);
      QCOMPARE(result.url.path(), provider.endpoint().path());
      QVERIFY(result.url.userName().isEmpty());
      QVERIFY(result.url.password().isEmpty());
      QVERIFY(result.url.fragment().isEmpty());

      const auto items = QUrlQuery(result.url).queryItems(QUrl::FullyDecoded);
      QCOMPARE(items.size(), 1);
      QCOMPARE(items.constFirst().first, provider.endpoint().queryParameter());
      QCOMPARE(items.constFirst().second, QStringLiteral("search phrase"));
      QVERIFY(!QUrlQuery(result.url)
                   .query(QUrl::FullyEncoded)
                   .toUtf8()
                   .contains('&'));
    }
  }

  void normalizesAndEncodesUnicodeAndSpaces() {
    const auto result = buildWebSearchUrl(
        u"duckduckgo",
        QStringView(u"  Caf\u0065\u0301\u3000\u4e2d  \U0001f600  "));
    QVERIFY(result.accepted());
    QCOMPARE(result.normalizedQuery,
             QString::fromUtf8("Caf\xc3\xa9 \xe4\xb8\xad \xf0\x9f\x98\x80"));

    const auto encoded = result.url.toEncoded(QUrl::FullyEncoded);
    QCOMPARE(encoded,
             QByteArrayLiteral("https://duckduckgo.com/"
                               "?q=Caf%C3%A9%20%E4%B8%AD%20%F0%9F%98%80"));
    QVERIFY(!encoded.contains(' '));

    const auto compatibility = buildWebSearchUrl(
        u"google", QStringView(u"\uff28\uff45\uff4c\uff4c\uff4f"));
    QVERIFY(compatibility.accepted());
    QCOMPARE(compatibility.normalizedQuery, QStringLiteral("Hello"));
  }

  void keepsReservedTextInsideTheSingleValue() {
    const QString query = QStringLiteral("x&evil=1#frag?next=%2F+plus");
    const auto result = buildWebSearchUrl(u"yahoo", query);
    QVERIFY(result.accepted());
    QCOMPARE(result.url.host(), QStringLiteral("search.yahoo.com"));
    QCOMPARE(result.url.path(), QStringLiteral("/search"));
    QVERIFY(result.url.fragment().isEmpty());

    const auto parsed = QUrlQuery(result.url);
    const auto items = parsed.queryItems(QUrl::FullyDecoded);
    QCOMPARE(items.size(), 1);
    QCOMPARE(items.constFirst().first, QStringLiteral("p"));
    QCOMPARE(items.constFirst().second, query);

    const auto encodedQuery = parsed.query(QUrl::FullyEncoded).toUtf8();
    QCOMPARE(encodedQuery,
             QByteArrayLiteral("p=x%26evil%3D1%23frag%3Fnext%3D%252F%2Bplus"));
    QCOMPARE(result.url.toEncoded(QUrl::FullyEncoded),
             QByteArrayLiteral("https://search.yahoo.com/search?"
                               "p=x%26evil%3D1%23frag%3Fnext%3D%252F%2Bplus"));
    QVERIFY(!encodedQuery.sliced(2).contains('&'));
  }

  void rejectsProviderAndUrlInjectionAttempts() {
    QCOMPARE(buildWebSearchUrl(u"unknown", u"term").status,
             WebSearchUrlStatus::UnknownProvider);
    QCOMPARE(buildWebSearchUrl(u"duckduckgo?next=google", u"term").status,
             WebSearchUrlStatus::UnknownProvider);

    const auto result = buildWebSearchUrl(
        u"google", u"//evil.example/search?q=owned&second=value#fragment");
    QVERIFY(result.accepted());
    QCOMPARE(result.url.scheme(), QStringLiteral("https"));
    QCOMPARE(result.url.host(), QStringLiteral("www.google.com"));
    QCOMPARE(result.url.path(), QStringLiteral("/search"));
    QVERIFY(result.url.fragment().isEmpty());

    const auto items = QUrlQuery(result.url).queryItems(QUrl::FullyDecoded);
    QCOMPARE(items.size(), 1);
    QCOMPARE(items.constFirst().first, QStringLiteral("q"));
    QCOMPARE(
        items.constFirst().second,
        QStringLiteral("//evil.example/search?q=owned&second=value#fragment"));
  }

  void rejectsBlankControlOversizeAndMalformedQueries() {
    QCOMPARE(buildWebSearchUrl(u"duckduckgo", {}).status,
             WebSearchUrlStatus::EmptyQuery);
    QCOMPARE(buildWebSearchUrl(u"duckduckgo", u" \u00a0\u3000 ").status,
             WebSearchUrlStatus::EmptyQuery);
    QCOMPARE(buildWebSearchUrl(u"duckduckgo", u"line\nbreak").status,
             WebSearchUrlStatus::ControlCharacter);

    QString nulQuery = QStringLiteral("safe");
    nulQuery.append(QChar(u'\0'));
    nulQuery.append(QStringLiteral("tail"));
    QCOMPARE(buildWebSearchUrl(u"duckduckgo", nulQuery).status,
             WebSearchUrlStatus::ControlCharacter);

    const QString oversize(maximumWebSearchQueryCodeUnits + 1, QChar(u'a'));
    QCOMPARE(buildWebSearchUrl(u"duckduckgo", oversize).status,
             WebSearchUrlStatus::QueryTooLong);

    const QString expanding(maximumWebSearchQueryCodeUnits, QChar(0xfb03));
    QCOMPARE(buildWebSearchUrl(u"duckduckgo", expanding).status,
             WebSearchUrlStatus::QueryTooLong);

    const QString unpairedHigh(QChar(0xd800));
    const QString unpairedLow(QChar(0xdc00));
    QCOMPARE(buildWebSearchUrl(u"duckduckgo", unpairedHigh).status,
             WebSearchUrlStatus::InvalidUnicode);
    QCOMPARE(buildWebSearchUrl(u"duckduckgo", unpairedLow).status,
             WebSearchUrlStatus::InvalidUnicode);

    const QString noncharacter(QChar(0xfdd0));
    QCOMPARE(buildWebSearchUrl(u"duckduckgo", noncharacter).status,
             WebSearchUrlStatus::InvalidUnicode);
  }
};

QTEST_APPLESS_MAIN(SearchdWebSearchProviderTest)

#include "searchd_web_search_provider_test.moc"
