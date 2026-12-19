#include "email_html.h"

#include <libxml/HTMLparser.h>

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QUrl>

#include <memory>
#include <utility>

namespace HyprShelld::Emaild {
namespace {

using namespace Qt::StringLiterals;

constexpr int maximumDepth = 64;
constexpr int maximumNodes = 32768;

constexpr int maximumLinks = 24;
constexpr int maximumUrl = 2048;
constexpr int maximumLabel = 160;
constexpr int maximumLinksBytes = 64 * 1024;

bool safeLabel(QStringView label) {
  static const QRegularExpression hidden(uR"([\p{C}\p{Zl}\p{Zp}])"_s);
  return label.size() <= maximumLabel && label.isValidUtf16() &&
         !hidden.matchView(label).hasMatch();
}

// Accept a web address only when the spelling of the authority is unambiguous.
// In particular, don't repair broken escapes or interpret abbreviated,
// hexadecimal or octal IPv4 addresses on the sender's behalf.
QUrl destination(const QString &text) {
  static const QRegularExpression origin(
      uR"(\Ahttps?://(\[[0-9a-f:.]+\]|[\p{L}\p{M}\p{N}.-]+)(?::[1-9][0-9]{0,4})?(?=[/?#]|\z))"_s,
      QRegularExpression::CaseInsensitiveOption);
  static const QRegularExpression forbidden(uR"([\p{C}\p{Zl}\p{Zp}\\])"_s);
  static const QRegularExpression dns(
      uR"(\A[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?(?:\.[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?)*\z)"_s);
  if (text.isEmpty() || text.size() > maximumUrl || !text.isValidUtf16())
    return {};
  const auto match = origin.match(text);
  if (!match.hasMatch())
    return {};
  const QUrl url(text, QUrl::StrictMode);
  if (!url.isValid() || (url.scheme() != u"https" && url.scheme() != u"http") ||
      !url.userInfo().isEmpty() || url.toEncoded().size() > maximumUrl)
    return {};
  const auto decoded = QByteArray::fromPercentEncoding(text.toUtf8());
  if (!decoded.isValidUtf8() ||
      forbidden.match(QString::fromUtf8(decoded)).hasMatch())
    return {};

  const auto host = url.host(QUrl::FullyEncoded);
  if (host.isEmpty() || host.size() > 253)
    return {};
  const auto source = match.captured(1);
  if (source.startsWith(u'['))
    return host.contains(u':') ? url : QUrl{};
  if (!dns.match(host).hasMatch())
    return {};
  if (source.compare(host, Qt::CaseInsensitive) != 0 &&
      (!(u'.' + host).contains(u".xn--") ||
       QUrl::toAce(source) != host.toLatin1()))
    return {};
  return url;
}

class Links {
public:
  bool full() const { return rows_.size() >= maximumLinks; }

  void add(const QString &text, const QString &label = {}) {
    if (full() || !safeLabel(label))
      return;
    const auto url = destination(text);
    if (url.isEmpty())
      return;
    const QJsonObject row{{u"label"_s, label},
                          {u"url"_s, QString::fromLatin1(url.toEncoded())}};
    if (rows_.contains(row))
      return;
    const auto size = QJsonDocument(row).toJson(QJsonDocument::Compact).size() +
                      (rows_.isEmpty() ? 0 : 1);
    if (bytes_ + size <= maximumLinksBytes) {
      bytes_ += size;
      rows_.append(row);
    }
  }

  QString json() const {
    return rows_.isEmpty() ? QString{}
                           : QString::fromUtf8(QJsonDocument(rows_).toJson(
                                 QJsonDocument::Compact));
  }

private:
  QJsonArray rows_;
  qsizetype bytes_ = 2; // Array delimiters.
};

QString linkWarning(const QUrl &url, const QString &host,
                    const QString &label) {
  static const QRegularExpression numeric(
      uR"((?:\A|\.)(?:[0-9]+|0x[0-9a-f]+)\z)"_s);
  static const QRegularExpression visible(
      uR"((?:https?://)?([\p{L}\p{N}-]+(?:\.[\p{L}\p{N}-]+)+))"_s,
      QRegularExpression::CaseInsensitiveOption);
  QStringList warnings;
  if (url.scheme() != u"https")
    warnings << QCoreApplication::translate(
        "EmailLinks", "HTTP does not encrypt the connection.");
  if (host.contains(u':') || numeric.match(host).hasMatch())
    warnings << QCoreApplication::translate(
        "EmailLinks", "This address uses a numeric host.");
  else if (!host.contains(u'.') || host.endsWith(u".localhost") ||
           host.endsWith(u".local") || host.endsWith(u".internal") ||
           host.endsWith(u".lan") || host.endsWith(u".home.arpa"))
    warnings << QCoreApplication::translate(
        "EmailLinks", "This address may be on your local network.");
  if ((u'.' + host).contains(u".xn--"))
    warnings << QCoreApplication::translate(
        "EmailLinks", "This address uses an internationalized domain name.");
  if (url.port(443) != 443 && url.scheme() == u"https")
    warnings << QCoreApplication::translate(
        "EmailLinks", "This address uses a nonstandard port.");
  const auto shown = visible.match(label);
  if (shown.hasMatch() &&
      QUrl::toAce(shown.captured(1)).toLower() != host.toLatin1())
    warnings << QCoreApplication::translate(
        "EmailLinks", "The link text names a different site.");
  return warnings.join(u' ');
}

// Copy only a literal attribute, never a DTD default or expanded entity.
QString attribute(const xmlNode &node, const char *name) {
  for (const auto *attr = node.properties; attr; attr = attr->next) {
    if (!attr->ns &&
        xmlStrEqual(attr->name, reinterpret_cast<const xmlChar *>(name)) &&
        attr->children && !attr->children->next &&
        attr->children->type == XML_TEXT_NODE)
      return QString::fromUtf8(attr->children->content);
  }
  return {};
}

// Reconstruct individual declarations from fixed keywords. No sender CSS,
// identifiers or arbitrary attribute values pass through to the document.
QString formatting(const xmlNode &node) {
  if (!node.properties)
    return {};
  const auto style = attribute(node, "style");
  QString alignment = attribute(node, "align").trimmed().toLower();
  QString result;
  const auto dir = attribute(node, "dir").trimmed().toLower();
  if (dir == u"rtl" || dir == u"ltr" || dir == u"auto")
    result = u" dir=\""_s + dir + u'"';

  QString rules;
  if (style.size() <= 2048) {
    for (const auto &rule :
         QStringView(style).split(u';', Qt::SkipEmptyParts)) {
      const auto colon = rule.indexOf(u':');
      if (colon < 1)
        continue;
      const auto key = rule.first(colon).trimmed().toString().toLower();
      const auto value = rule.sliced(colon + 1).trimmed().toString().toLower();
      if (key == u"text-align")
        alignment = value;
      else if (key == u"font-weight" &&
               (value == u"bold" || value == u"600" || value == u"700"))
        rules += u"font-weight:bold;";
      else if (key == u"font-style" && value == u"italic")
        rules += u"font-style:italic;";
      else if (key == u"text-decoration" &&
               (value == u"underline" || value == u"line-through"))
        rules += u"text-decoration:"_s + value + u';';
    }
  }
  if (alignment == u"left" || alignment == u"right" || alignment == u"center" ||
      alignment == u"start" || alignment == u"end")
    rules += u"text-align:"_s + alignment + u';';
  if (!rules.isEmpty())
    result += u" style=\""_s + rules + u'"';
  return result;
}

class Reader {
public:
  CleanEmailHtml read(const xmlNode *root) {
    if (!visit(root, 0, false))
      return {};
    auto plain = plain_.trimmed();
    if (plain.isEmpty() || plain.toUtf8().size() > maximumPlainBodyBytes)
      return {};
    if (fragment_.toUtf8().size() > maximumHtmlBodyBytes)
      fragment_.clear();
    return {std::move(fragment_), std::move(plain), links_.json()};
  }

private:
  void text(QString value, bool preformatted) {
    for (auto &ch : value) {
      if (ch.category() == QChar::Other_Control && ch != u'\n' && ch != u'\t')
        ch = u' ';
    }
    fragment_ += value.toHtmlEscaped();
    for (const auto ch : value) {
      if (!preformatted && ch.isSpace()) {
        if (separator_.isNull())
          separator_ = u' ';
        continue;
      }
      if (!separator_.isNull() && !plain_.isEmpty() && !plain_.endsWith(u'\n'))
        plain_ += separator_;
      separator_ = {};
      plain_ += ch;
    }
  }

  bool visit(const xmlNode *node, int depth, bool preformatted) {
    static const QSet<QLatin1StringView> omit{
        "head"_L1,   "title"_L1,  "script"_L1,   "style"_L1,    "noscript"_L1,
        "iframe"_L1, "object"_L1, "template"_L1, "svg"_L1,      "math"_L1,
        "audio"_L1,  "video"_L1,  "canvas"_L1,   "textarea"_L1, "select"_L1};
    static const QSet<QLatin1StringView> blocks{
        "p"_L1,     "div"_L1,   "h1"_L1,      "h2"_L1,         "h3"_L1,
        "h4"_L1,    "h5"_L1,    "h6"_L1,      "blockquote"_L1, "pre"_L1,
        "ol"_L1,    "ul"_L1,    "li"_L1,      "dl"_L1,         "dt"_L1,
        "dd"_L1,    "table"_L1, "caption"_L1, "thead"_L1,      "tbody"_L1,
        "tfoot"_L1, "tr"_L1,    "section"_L1, "article"_L1};
    static const QSet<QLatin1StringView> inlines{
        "td"_L1,  "th"_L1,   "b"_L1,   "strong"_L1, "i"_L1,    "em"_L1,
        "u"_L1,   "s"_L1,    "del"_L1, "small"_L1,  "span"_L1, "sup"_L1,
        "sub"_L1, "code"_L1, "kbd"_L1, "abbr"_L1};

    for (; node; node = node->next) {
      if (depth > maximumDepth || ++nodes_ > maximumNodes)
        return false;
      if (node->type == XML_TEXT_NODE) {
        text(QString::fromUtf8(node->content), preformatted);
        continue;
      }
      if (node->type != XML_ELEMENT_NODE)
        continue;
      const QLatin1StringView tag(reinterpret_cast<const char *>(node->name));
      if (omit.contains(tag))
        continue;
      if (tag == "img"_L1) {
        text(attribute(*node, "alt"), preformatted);
        continue;
      }
      if (tag == "br"_L1 || tag == "hr"_L1) {
        fragment_ += tag == "br"_L1 ? u"<br>" : u"<hr>";
        separator_ = u'\n';
        continue;
      }

      const bool block = blocks.contains(tag);
      const bool keep = block || inlines.contains(tag);
      if (block)
        separator_ = u'\n';
      if (keep)
        fragment_ += u'<' + tag + formatting(*node) + u'>';
      const auto start = plain_.size();
      if (!visit(node->children, depth + 1, preformatted || tag == "pre"_L1))
        return false;
      if (tag == "a"_L1 && !links_.full()) {
        const auto label = plain_.mid(start).simplified();
        if (!label.isEmpty())
          links_.add(attribute(*node, "href"), label);
      }
      if (keep)
        fragment_ += u"</"_s + tag + u'>';
      if (block)
        separator_ = u'\n';
      else if (tag == "td"_L1 || tag == "th"_L1)
        separator_ = u'\t';
    }
    return true;
  }

  Links links_;
  int nodes_ = 0;
  QString fragment_;
  QString plain_;
  QChar separator_;
};

} // namespace

CleanEmailHtml cleanEmailHtml(QStringView html) {
  if (html.isEmpty() || html.size() > maximumHtmlBodyBytes ||
      !html.isValidUtf16() || html.contains(QChar::Null))
    return {};
  const auto bytes = html.toUtf8();
  if (bytes.size() > maximumHtmlBodyBytes)
    return {};

  const std::unique_ptr<htmlParserCtxt, decltype(&htmlFreeParserCtxt)> context(
      htmlNewParserCtxt(), htmlFreeParserCtxt);
  if (!context)
    return {};
  xmlCtxtSetResourceLoader(
      context.get(),
      [](void *, const char *, const char *, xmlResourceType,
         xmlParserInputFlags, xmlParserInput **out) {
        *out = nullptr;
        return XML_IO_LOAD_ERROR;
      },
      nullptr);
  constexpr int options = HTML_PARSE_NODEFDTD | HTML_PARSE_NONET |
                          HTML_PARSE_NOERROR | HTML_PARSE_NOWARNING;
  const std::unique_ptr<xmlDoc, decltype(&xmlFreeDoc)> doc(
      htmlCtxtReadMemory(context.get(), bytes.constData(),
                         static_cast<int>(bytes.size()), nullptr, "UTF-8",
                         options),
      xmlFreeDoc);
  if (!doc || (xmlCtxtGetStatus(context.get()) & XML_STATUS_CATASTROPHIC_ERROR))
    return {};
  return Reader{}.read(xmlDocGetRootElement(doc.get()));
}

QString plainLinksJson(QStringView text) {
  if (text.isEmpty() || text.size() > maximumPlainBodyBytes ||
      !text.isValidUtf16() || text.contains(QChar::Null) ||
      text.toUtf8().size() > maximumPlainBodyBytes)
    return {};
  static const QRegularExpression web(
      uR"((?:\A|[\s<("'“‘\[])(https?://[^\s<>"”’]+))"_s,
      QRegularExpression::CaseInsensitiveOption |
          QRegularExpression::UseUnicodePropertiesOption);
  Links links;
  auto matches = web.globalMatchView(text);
  while (!links.full() && matches.hasNext()) {
    const auto match = matches.next();
    auto candidate = match.capturedView(1);
    if (candidate.size() > maximumUrl + 8)
      continue;
    auto extraParens = candidate.count(u')') - candidate.count(u'(');
    auto extraBrackets = candidate.count(u']') - candidate.count(u'[');
    while (!candidate.isEmpty()) {
      const auto last = candidate.back();
      if (last == u')' && extraParens > 0)
        --extraParens;
      else if (last == u']' && extraBrackets > 0)
        --extraBrackets;
      else if (!u".,;!'"_s.contains(last))
        break;
      candidate.chop(1);
    }
    links.add(candidate.toString());
  }
  return links.json();
}

QVariantList reviewLinks(const QString &linksJson) {
  if (linksJson.isEmpty() || linksJson.size() > maximumLinksBytes ||
      !linksJson.isValidUtf16())
    return {};
  const auto bytes = linksJson.toUtf8();
  if (bytes.size() > maximumLinksBytes)
    return {};
  const auto doc = QJsonDocument::fromJson(bytes);
  // Only accept our compact representation, including unique property names.
  if (!doc.isArray() || doc.array().size() > maximumLinks ||
      doc.toJson(QJsonDocument::Compact) != bytes)
    return {};
  QVariantList result;
  for (const auto &value : doc.array()) {
    const auto row = value.toObject();
    const auto name = row.value(u"label"_s);
    const auto address = row.value(u"url"_s);
    if (row.size() != 2 || !name.isString() || !address.isString())
      return {};
    const auto label = name.toString();
    const auto url = destination(address.toString());
    if (!safeLabel(label) || label != label.simplified() || url.isEmpty() ||
        QString::fromLatin1(url.toEncoded()) != address.toString())
      return {};
    const auto host = url.host(QUrl::FullyEncoded);
    const auto warning = linkWarning(url, host, label);
    const QVariantMap entry{{u"label"_s, label},
                            {u"url"_s, address.toString()},
                            {u"host"_s, host},
                            {u"warning"_s, warning},
                            {u"canOpen"_s, warning.isEmpty()}};
    if (result.contains(entry))
      return {};
    result.append(entry);
  }
  return result;
}

} // namespace HyprShelld::Emaild
