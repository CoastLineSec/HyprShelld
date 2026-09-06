#include "document_extractor.h"

#include <QByteArray>
#include <QByteArrayView>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QJsonValue>
#include <QStringConverter>
#include <QXmlStreamReader>

#include <poppler-document.h>
#include <poppler-page.h>
#include <zip.h>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

namespace HyprShelld::Searchd {
namespace {

constexpr quint64 bytesPerMiB = 1'024ULL * 1'024ULL;

constexpr auto odfTextMime = "application/vnd.oasis.opendocument.text";
constexpr auto odfSpreadsheetMime =
    "application/vnd.oasis.opendocument.spreadsheet";
constexpr auto odfPresentationMime =
    "application/vnd.oasis.opendocument.presentation";
constexpr auto docxMime = "application/vnd.openxmlformats-officedocument."
                          "wordprocessingml.document";
constexpr auto xlsxMime = "application/vnd.openxmlformats-officedocument."
                          "spreadsheetml.sheet";
constexpr auto pptxMime = "application/vnd.openxmlformats-officedocument."
                          "presentationml.presentation";

constexpr auto docxMainContentType =
    "application/vnd.openxmlformats-officedocument.wordprocessingml."
    "document.main+xml";
constexpr auto xlsxMainContentType =
    "application/vnd.openxmlformats-officedocument.spreadsheetml."
    "sheet.main+xml";
constexpr auto pptxMainContentType =
    "application/vnd.openxmlformats-officedocument.presentationml."
    "presentation.main+xml";

constexpr auto odfTextNamespace =
    u"urn:oasis:names:tc:opendocument:xmlns:text:1.0";
constexpr auto odfMetadataNamespace =
    u"urn:oasis:names:tc:opendocument:xmlns:meta:1.0";
constexpr auto dublinCoreNamespace = u"http://purl.org/dc/elements/1.1/";
constexpr auto corePropertiesNamespace =
    u"http://schemas.openxmlformats.org/package/2006/metadata/"
    u"core-properties";
constexpr auto strictCorePropertiesNamespace =
    u"http://purl.oclc.org/ooxml/package/metadata/core-properties";
constexpr auto contentTypesNamespace =
    u"http://schemas.openxmlformats.org/package/2006/content-types";
constexpr auto transitionalWordNamespace =
    u"http://schemas.openxmlformats.org/wordprocessingml/2006/main";
constexpr auto strictWordNamespace =
    u"http://purl.oclc.org/ooxml/wordprocessingml/main";
constexpr auto transitionalSpreadsheetNamespace =
    u"http://schemas.openxmlformats.org/spreadsheetml/2006/main";
constexpr auto strictSpreadsheetNamespace =
    u"http://purl.oclc.org/ooxml/spreadsheetml/main";
constexpr auto transitionalDrawingNamespace =
    u"http://schemas.openxmlformats.org/drawingml/2006/main";
constexpr auto strictDrawingNamespace =
    u"http://purl.oclc.org/ooxml/drawingml/main";

class UniqueFd final {
public:
  explicit UniqueFd(const int descriptor = -1) : descriptor_(descriptor) {}
  ~UniqueFd() {
    if (descriptor_ >= 0)
      ::close(descriptor_);
  }

  UniqueFd(const UniqueFd &) = delete;
  UniqueFd &operator=(const UniqueFd &) = delete;

  UniqueFd(UniqueFd &&other) noexcept
      : descriptor_(std::exchange(other.descriptor_, -1)) {}
  UniqueFd &operator=(UniqueFd &&other) noexcept {
    if (this == &other)
      return *this;
    if (descriptor_ >= 0)
      ::close(descriptor_);
    descriptor_ = std::exchange(other.descriptor_, -1);
    return *this;
  }

  [[nodiscard]] int get() const { return descriptor_; }
  [[nodiscard]] explicit operator bool() const { return descriptor_ >= 0; }

private:
  int descriptor_ = -1;
};

struct ZipArchiveDeleter final {
  void operator()(zip_t *archive) const {
    if (archive)
      zip_discard(archive);
  }
};

struct ZipFileDeleter final {
  void operator()(zip_file_t *file) const {
    if (file)
      zip_fclose(file);
  }
};

using ZipArchive = std::unique_ptr<zip_t, ZipArchiveDeleter>;
using ZipFile = std::unique_ptr<zip_file_t, ZipFileDeleter>;

enum class ArchiveKind {
  Odt,
  Ods,
  Odp,
  Docx,
  Xlsx,
  Pptx,
};

struct ArchiveEntry final {
  QByteArray name;
  zip_uint64_t index = 0;
  quint64 size = 0;
};

struct OpenArchive final {
  ZipArchive archive;
  std::vector<ArchiveEntry> entries;
};

[[nodiscard]] QVector<DocumentTypeDescriptor> makeTypeDescriptors() {
  QVector<DocumentTypeDescriptor> types;
  const auto add = [&types](const char *extension, const char *mediaType,
                            const DocumentSourceFamily family) {
    types.append({QString::fromLatin1(extension),
                  QString::fromLatin1(mediaType), family});
  };

  add(".txt", "text/plain", DocumentSourceFamily::TextAndMarkup);
  add(".text", "text/plain", DocumentSourceFamily::TextAndMarkup);
  add(".md", "text/markdown", DocumentSourceFamily::TextAndMarkup);
  add(".markdown", "text/markdown", DocumentSourceFamily::TextAndMarkup);
  add(".csv", "text/csv", DocumentSourceFamily::TextAndMarkup);
  add(".tsv", "text/tab-separated-values", DocumentSourceFamily::TextAndMarkup);
  add(".json", "application/json", DocumentSourceFamily::TextAndMarkup);
  add(".xml", "application/xml", DocumentSourceFamily::TextAndMarkup);
  add(".html", "text/html", DocumentSourceFamily::TextAndMarkup);
  add(".htm", "text/html", DocumentSourceFamily::TextAndMarkup);
  add(".xhtml", "application/xhtml+xml", DocumentSourceFamily::TextAndMarkup);

  add(".c", "text/x-csrc", DocumentSourceFamily::SourceCode);
  add(".h", "text/x-chdr", DocumentSourceFamily::SourceCode);
  add(".cc", "text/x-c++src", DocumentSourceFamily::SourceCode);
  add(".cpp", "text/x-c++src", DocumentSourceFamily::SourceCode);
  add(".cxx", "text/x-c++src", DocumentSourceFamily::SourceCode);
  add(".hh", "text/x-c++hdr", DocumentSourceFamily::SourceCode);
  add(".hpp", "text/x-c++hdr", DocumentSourceFamily::SourceCode);
  add(".hxx", "text/x-c++hdr", DocumentSourceFamily::SourceCode);
  add(".m", "text/x-objective-c", DocumentSourceFamily::SourceCode);
  add(".mm", "text/x-objective-c++", DocumentSourceFamily::SourceCode);
  add(".cs", "text/x-csharp", DocumentSourceFamily::SourceCode);
  add(".java", "text/x-java", DocumentSourceFamily::SourceCode);
  add(".kt", "text/x-kotlin", DocumentSourceFamily::SourceCode);
  add(".kts", "text/x-kotlin", DocumentSourceFamily::SourceCode);
  add(".swift", "text/x-swift", DocumentSourceFamily::SourceCode);
  add(".go", "text/x-go", DocumentSourceFamily::SourceCode);
  add(".rs", "text/x-rust", DocumentSourceFamily::SourceCode);
  add(".zig", "text/x-zig", DocumentSourceFamily::SourceCode);
  add(".py", "text/x-python", DocumentSourceFamily::SourceCode);
  add(".pyw", "text/x-python", DocumentSourceFamily::SourceCode);
  add(".rb", "text/x-ruby", DocumentSourceFamily::SourceCode);
  add(".php", "text/x-php", DocumentSourceFamily::SourceCode);
  add(".pl", "text/x-perl", DocumentSourceFamily::SourceCode);
  add(".pm", "text/x-perl", DocumentSourceFamily::SourceCode);
  add(".lua", "text/x-lua", DocumentSourceFamily::SourceCode);
  add(".js", "text/javascript", DocumentSourceFamily::SourceCode);
  add(".jsx", "text/jsx", DocumentSourceFamily::SourceCode);
  add(".mjs", "text/javascript", DocumentSourceFamily::SourceCode);
  add(".cjs", "text/javascript", DocumentSourceFamily::SourceCode);
  add(".ts", "text/typescript", DocumentSourceFamily::SourceCode);
  add(".tsx", "text/tsx", DocumentSourceFamily::SourceCode);
  add(".qml", "text/x-qml", DocumentSourceFamily::SourceCode);
  add(".sh", "text/x-shellscript", DocumentSourceFamily::SourceCode);
  add(".bash", "text/x-shellscript", DocumentSourceFamily::SourceCode);
  add(".zsh", "text/x-shellscript", DocumentSourceFamily::SourceCode);
  add(".fish", "text/x-fish", DocumentSourceFamily::SourceCode);
  add(".ps1", "text/x-powershell", DocumentSourceFamily::SourceCode);
  add(".css", "text/css", DocumentSourceFamily::SourceCode);
  add(".scss", "text/x-scss", DocumentSourceFamily::SourceCode);
  add(".sass", "text/x-sass", DocumentSourceFamily::SourceCode);
  add(".less", "text/x-less", DocumentSourceFamily::SourceCode);
  add(".sql", "application/sql", DocumentSourceFamily::SourceCode);
  add(".cmake", "text/x-cmake", DocumentSourceFamily::SourceCode);
  add(".dart", "text/x-dart", DocumentSourceFamily::SourceCode);
  add(".ex", "text/x-elixir", DocumentSourceFamily::SourceCode);
  add(".exs", "text/x-elixir", DocumentSourceFamily::SourceCode);
  add(".erl", "text/x-erlang", DocumentSourceFamily::SourceCode);
  add(".hrl", "text/x-erlang", DocumentSourceFamily::SourceCode);
  add(".clj", "text/x-clojure", DocumentSourceFamily::SourceCode);
  add(".cljs", "text/x-clojure", DocumentSourceFamily::SourceCode);
  add(".scala", "text/x-scala", DocumentSourceFamily::SourceCode);
  add(".r", "text/x-r", DocumentSourceFamily::SourceCode);
  add(".jl", "text/x-julia", DocumentSourceFamily::SourceCode);
  add(".vim", "text/x-vim", DocumentSourceFamily::SourceCode);
  add(".asm", "text/x-asm", DocumentSourceFamily::SourceCode);
  add(".s", "text/x-asm", DocumentSourceFamily::SourceCode);
  add(".v", "text/x-verilog", DocumentSourceFamily::SourceCode);
  add(".sv", "text/x-systemverilog", DocumentSourceFamily::SourceCode);
  add(".vhd", "text/x-vhdl", DocumentSourceFamily::SourceCode);
  add(".vhdl", "text/x-vhdl", DocumentSourceFamily::SourceCode);

  add(".pdf", "application/pdf", DocumentSourceFamily::Pdf);
  add(".odt", odfTextMime, DocumentSourceFamily::OpenDocument);
  add(".ods", odfSpreadsheetMime, DocumentSourceFamily::OpenDocument);
  add(".odp", odfPresentationMime, DocumentSourceFamily::OpenDocument);
  add(".docx", docxMime, DocumentSourceFamily::OpenXml);
  add(".xlsx", xlsxMime, DocumentSourceFamily::OpenXml);
  add(".pptx", pptxMime, DocumentSourceFamily::OpenXml);
  return types;
}

[[nodiscard]] bool policyHasAnySource(const DocumentExtractionPolicy &policy) {
  return policy.includeTextAndMarkupContents ||
         policy.includeSourceCodeContents || policy.includeDocumentContents ||
         policy.includeDocumentMetadata;
}

[[nodiscard]] bool policyIsValid(const DocumentExtractionPolicy &policy) {
  return documentInputSizeLimitBytes(policy.maximumInputSize) != 0;
}

[[nodiscard]] bool validBasename(const QStringView basename) {
  if (basename.isEmpty() || basename == u"." || basename == u".." ||
      basename.contains(u'/') || basename.contains(u'\\') ||
      basename.contains(QChar::Null)) {
    return false;
  }
  const auto encoded = basename.toString().toUtf8();
  return !encoded.isEmpty() &&
         encoded.size() <= maximumDocumentBasenameUtf8Bytes &&
         QString::fromUtf8(encoded) == basename;
}

[[nodiscard]] const DocumentTypeDescriptor *
descriptorForBasename(const QStringView basename) {
  const auto dot = basename.lastIndexOf(u'.');
  if (dot < 0 || dot == basename.size() - 1)
    return nullptr;
  const auto extension = basename.sliced(dot).toString().toLower();
  const auto &types = documentExtractionTypesV1();
  const auto found = std::find_if(
      types.cbegin(), types.cend(),
      [&extension](const auto &type) { return type.extension == extension; });
  return found == types.cend() ? nullptr : std::addressof(*found);
}

[[nodiscard]] bool familyIsEnabled(const DocumentSourceFamily family,
                                   const DocumentExtractionPolicy &policy) {
  switch (family) {
  case DocumentSourceFamily::TextAndMarkup:
    return policy.includeTextAndMarkupContents;
  case DocumentSourceFamily::SourceCode:
    return policy.includeSourceCodeContents;
  case DocumentSourceFamily::Pdf:
  case DocumentSourceFamily::OpenDocument:
  case DocumentSourceFamily::OpenXml:
    return policy.includeDocumentContents || policy.includeDocumentMetadata;
  case DocumentSourceFamily::Unknown:
    break;
  }
  return false;
}

[[nodiscard]] bool timesEqual(const timespec &left, const timespec &right) {
  return left.tv_sec == right.tv_sec && left.tv_nsec == right.tv_nsec;
}

[[nodiscard]] bool sameFileSnapshot(const struct stat &left,
                                    const struct stat &right) {
  return left.st_dev == right.st_dev && left.st_ino == right.st_ino &&
         left.st_mode == right.st_mode && left.st_size == right.st_size &&
         timesEqual(left.st_mtim, right.st_mtim) &&
         timesEqual(left.st_ctim, right.st_ctim);
}

struct ExtractionControl final {
  std::stop_token cancellation;
  const ExtractionDeadline &deadline;

  [[nodiscard]] bool interrupted(DocumentExtractionError &error) const {
    if (cancellation.stop_requested()) {
      error = DocumentExtractionError::Cancelled;
      return true;
    }
    if (deadline.expired()) {
      error = DocumentExtractionError::TimeBudgetExceeded;
      return true;
    }
    return false;
  }
};

[[nodiscard]] bool readDescriptorBytes(const int descriptor,
                                       const quint64 expectedSize,
                                       const ExtractionControl &control,
                                       QByteArray &bytes,
                                       DocumentExtractionError &error) {
  if (expectedSize >
      static_cast<quint64>(std::numeric_limits<qsizetype>::max())) {
    error = DocumentExtractionError::ResourceLimitExceeded;
    return false;
  }
  bytes.resize(static_cast<qsizetype>(expectedSize));
  quint64 offset = 0;
  while (offset < expectedSize) {
    if (control.interrupted(error)) {
      return false;
    }
    const auto remaining = expectedSize - offset;
    const auto amount = static_cast<std::size_t>(
        std::min<quint64>(remaining, 64ULL * 1'024ULL));
    const auto count = ::pread(descriptor, bytes.data() + offset, amount,
                               static_cast<off_t>(offset));
    if (count < 0 && errno == EINTR)
      continue;
    if (count <= 0) {
      error = DocumentExtractionError::ReadFailed;
      return false;
    }
    offset += static_cast<quint64>(count);
  }
  return true;
}

void appendBounded(QString &destination, const QStringView source,
                   bool &truncated) {
  if (source.isEmpty())
    return;
  const auto remaining = maximumExtractedTextCodeUnits - destination.size();
  if (remaining <= 0) {
    truncated = true;
    return;
  }

  QString safe;
  safe.reserve(std::min(source.size(), remaining));
  for (const auto character : source) {
    const auto value = character.unicode();
    if (value == 0)
      continue;
    if (value < 0x20 && value != '\n' && value != '\r' && value != '\t')
      safe.append(u' ');
    else
      safe.append(character);
    if (safe.size() == remaining)
      break;
  }

  if (!safe.isEmpty() && safe.back().isHighSurrogate() &&
      safe.size() < source.size()) {
    safe.chop(1);
  }
  destination.append(safe);
  if (safe.size() < source.size())
    truncated = true;
}

void appendSeparator(QString &destination, const QChar separator,
                     bool &truncated) {
  if (!destination.isEmpty() && destination.back() != separator)
    appendBounded(destination, QStringView(&separator, 1), truncated);
}

[[nodiscard]] QString boundedMetadataValue(QString value, bool &truncated) {
  value.replace(u'\0', u' ');
  value = value.simplified();
  if (value.size() <= maximumDocumentMetadataFieldCodeUnits)
    return value;
  auto bounded = value.left(maximumDocumentMetadataFieldCodeUnits);
  if (!bounded.isEmpty() && bounded.back().isHighSurrogate())
    bounded.chop(1);
  truncated = true;
  return bounded;
}

void setMetadataValue(QString &destination, QString value,
                      bool &metadataTruncated, const bool replace = false) {
  value = boundedMetadataValue(std::move(value), metadataTruncated);
  if (value.isEmpty())
    return;
  if (replace || destination.isEmpty()) {
    destination = std::move(value);
    return;
  }
  if (destination.contains(value, Qt::CaseSensitive))
    return;
  auto combined = destination + QStringLiteral("; ") + value;
  destination = boundedMetadataValue(std::move(combined), metadataTruncated);
}

[[nodiscard]] bool decodeUnicodeText(const QByteArray &bytes, QString &text) {
  auto encoding = QStringConverter::Utf8;
  if (bytes.startsWith(QByteArrayView("\x00\x00\xfe\xff", 4)))
    encoding = QStringConverter::Utf32BE;
  else if (bytes.startsWith(QByteArrayView("\xff\xfe\x00\x00", 4)))
    encoding = QStringConverter::Utf32LE;
  else if (bytes.startsWith(QByteArrayView("\xfe\xff", 2)))
    encoding = QStringConverter::Utf16BE;
  else if (bytes.startsWith(QByteArrayView("\xff\xfe", 2)))
    encoding = QStringConverter::Utf16LE;

  QStringDecoder decoder(encoding, QStringConverter::Flag::Stateless);
  text = decoder.decode(bytes);
  if (decoder.hasError() || text.contains(QChar::Null)) {
    text.clear();
    return false;
  }
  if (!text.isEmpty() && text.front() == QChar::ByteOrderMark)
    text.removeFirst();
  return true;
}

[[nodiscard]] bool isForbiddenXmlToken(const QXmlStreamReader &xml) {
  return xml.tokenType() == QXmlStreamReader::DTD ||
         xml.tokenType() == QXmlStreamReader::EntityReference;
}

[[nodiscard]] bool isSuppressedElement(const QStringView name) {
  return name.compare(u"script", Qt::CaseInsensitive) == 0 ||
         name.compare(u"style", Qt::CaseInsensitive) == 0;
}

[[nodiscard]] bool extractStrictXmlText(const QByteArray &bytes,
                                        DocumentExtractionResult &result,
                                        const ExtractionControl &control) {
  QXmlStreamReader xml(bytes);
  qsizetype suppressedDepth = 0;
  while (!xml.atEnd()) {
    if (control.interrupted(result.error)) {
      return false;
    }
    xml.readNext();
    if (isForbiddenXmlToken(xml)) {
      result.error = DocumentExtractionError::MalformedTextMarkup;
      return false;
    }
    if (xml.isStartElement() &&
        (suppressedDepth > 0 || isSuppressedElement(xml.name()))) {
      ++suppressedDepth;
      continue;
    }
    if (xml.isEndElement() && suppressedDepth > 0) {
      --suppressedDepth;
      continue;
    }
    if (suppressedDepth == 0 && xml.isCharacters())
      appendBounded(result.text, xml.text(), result.textTruncated);
    if (suppressedDepth == 0 && xml.isEndElement())
      appendSeparator(result.text, u'\n', result.textTruncated);
  }
  if (xml.hasError()) {
    result.error = DocumentExtractionError::MalformedTextMarkup;
    return false;
  }
  return true;
}

[[nodiscard]] qsizetype findHtmlClosingTag(const QString &text,
                                           const QString &element,
                                           const qsizetype from) {
  return text.indexOf(QStringLiteral("</") + element, from,
                      Qt::CaseInsensitive);
}

[[nodiscard]] QString decodeHtmlEntity(const QStringView entity) {
  if (entity.compare(u"amp", Qt::CaseInsensitive) == 0)
    return QStringLiteral("&");
  if (entity.compare(u"lt", Qt::CaseInsensitive) == 0)
    return QStringLiteral("<");
  if (entity.compare(u"gt", Qt::CaseInsensitive) == 0)
    return QStringLiteral(">");
  if (entity.compare(u"quot", Qt::CaseInsensitive) == 0)
    return QStringLiteral("\"");
  if (entity.compare(u"apos", Qt::CaseInsensitive) == 0)
    return QStringLiteral("'");
  if (entity.compare(u"nbsp", Qt::CaseInsensitive) == 0)
    return QStringLiteral(" ");
  if (!entity.startsWith(u'#'))
    return {};

  bool ok = false;
  uint value = 0;
  if (entity.size() > 2 && (entity.at(1) == u'x' || entity.at(1) == u'X')) {
    value = entity.sliced(2).toUInt(&ok, 16);
  } else {
    value = entity.sliced(1).toUInt(&ok, 10);
  }
  if (!ok || value == 0 || value > 0x10ffffU ||
      (value >= 0xd800U && value <= 0xdfffU)) {
    return {};
  }
  const auto codePoint = static_cast<char32_t>(value);
  return QString::fromUcs4(&codePoint, 1);
}

[[nodiscard]] bool extractHtmlText(const QString &html,
                                   DocumentExtractionResult &result,
                                   const ExtractionControl &control) {
  qsizetype offset = 0;
  while (offset < html.size()) {
    if (control.interrupted(result.error)) {
      return false;
    }
    if (html.at(offset) == u'<') {
      if (html.sliced(offset).startsWith(u"<!--")) {
        const auto end = html.indexOf(QStringLiteral("-->"), offset + 4);
        offset = end < 0 ? html.size() : end + 3;
        continue;
      }
      const auto end = html.indexOf(u'>', offset + 1);
      if (end < 0) {
        appendBounded(result.text, html.sliced(offset), result.textTruncated);
        break;
      }
      auto tag = html.sliced(offset + 1, end - offset - 1).trimmed();
      if (tag.startsWith(u'!') || tag.startsWith(u'?')) {
        offset = end + 1;
        continue;
      }
      const bool closing = tag.startsWith(u'/');
      if (closing)
        tag = tag.sliced(1).trimmed();
      qsizetype nameEnd = 0;
      while (nameEnd < tag.size() &&
             (tag.at(nameEnd).isLetterOrNumber() || tag.at(nameEnd) == u'-')) {
        ++nameEnd;
      }
      const auto name = tag.left(nameEnd).toLower();
      if (!closing && (name == QStringLiteral("script") ||
                       name == QStringLiteral("style"))) {
        const auto close = findHtmlClosingTag(html, name, end + 1);
        if (close < 0)
          break;
        const auto closeEnd = html.indexOf(u'>', close + 2 + name.size());
        offset = closeEnd < 0 ? html.size() : closeEnd + 1;
        continue;
      }
      if (name == QStringLiteral("p") || name == QStringLiteral("div") ||
          name == QStringLiteral("br") || name == QStringLiteral("li") ||
          name == QStringLiteral("tr") || name == QStringLiteral("h1") ||
          name == QStringLiteral("h2") || name == QStringLiteral("h3") ||
          name == QStringLiteral("h4") || name == QStringLiteral("h5") ||
          name == QStringLiteral("h6")) {
        appendSeparator(result.text, u'\n', result.textTruncated);
      }
      offset = end + 1;
      continue;
    }
    if (html.at(offset) == u'&') {
      const auto end = html.indexOf(u';', offset + 1);
      if (end > offset && end - offset <= 16) {
        const auto decoded = decodeHtmlEntity(
            QStringView(html).sliced(offset + 1, end - offset - 1));
        if (!decoded.isEmpty()) {
          appendBounded(result.text, decoded, result.textTruncated);
          offset = end + 1;
          continue;
        }
      }
    }
    appendBounded(result.text, QStringView(html).sliced(offset, 1),
                  result.textTruncated);
    ++offset;
  }
  return true;
}

[[nodiscard]] bool extractTextOrSource(const QByteArray &bytes,
                                       const DocumentTypeDescriptor &type,
                                       DocumentExtractionResult &result,
                                       const ExtractionControl &control) {
  QString decoded;
  if (!decodeUnicodeText(bytes, decoded)) {
    result.error = DocumentExtractionError::InvalidEncoding;
    return false;
  }
  if (control.interrupted(result.error)) {
    return false;
  }

  if (type.extension == QStringLiteral(".json")) {
    QJsonParseError parseError;
    const auto value = QJsonValue::fromJson(decoded.toUtf8(), &parseError);
    if (parseError.error != QJsonParseError::NoError || value.isUndefined()) {
      result.error = DocumentExtractionError::MalformedTextMarkup;
      return false;
    }
  }
  if (type.extension == QStringLiteral(".xml") ||
      type.extension == QStringLiteral(".xhtml")) {
    return extractStrictXmlText(bytes, result, control);
  }
  if (type.extension == QStringLiteral(".html") ||
      type.extension == QStringLiteral(".htm")) {
    return extractHtmlText(decoded, result, control);
  }
  appendBounded(result.text, decoded, result.textTruncated);
  return true;
}

[[nodiscard]] QString fromPopplerString(const poppler::ustring &value) {
  if (value.empty())
    return {};
  return QString::fromUtf16(value.data(), static_cast<qsizetype>(value.size()));
}

[[nodiscard]] bool extractPdf(const QByteArray &bytes,
                              const DocumentExtractionPolicy &policy,
                              DocumentExtractionResult &result,
                              const ExtractionControl &control) {
  const auto headerBytes =
      QByteArrayView(bytes).first(std::min<qsizetype>(bytes.size(), 1'024));
  if (!headerBytes.contains("%PDF-")) {
    result.error = DocumentExtractionError::InvalidDocumentType;
    return false;
  }
  if (bytes.size() > std::numeric_limits<int>::max()) {
    result.error = DocumentExtractionError::ResourceLimitExceeded;
    return false;
  }
  std::unique_ptr<poppler::document> document(
      poppler::document::load_from_raw_data(bytes.constData(), bytes.size()));
  if (control.interrupted(result.error))
    return false;
  if (!document) {
    result.error = DocumentExtractionError::MalformedPdf;
    return false;
  }
  if (document->is_locked()) {
    result.skipped = DocumentExtractionSkipped::EncryptedDocument;
    return false;
  }

  if (policy.includeDocumentMetadata) {
    setMetadataValue(result.metadata.title,
                     fromPopplerString(document->get_title()),
                     result.metadataTruncated);
    setMetadataValue(result.metadata.author,
                     fromPopplerString(document->get_author()),
                     result.metadataTruncated);
    setMetadataValue(result.metadata.subject,
                     fromPopplerString(document->get_subject()),
                     result.metadataTruncated);
    setMetadataValue(result.metadata.keywords,
                     fromPopplerString(document->get_keywords()),
                     result.metadataTruncated);
  }
  if (!policy.includeDocumentContents)
    return true;

  const auto pageCount = document->pages();
  if (pageCount < 0 || static_cast<quint32>(pageCount) > maximumPdfPageCount) {
    result.error = DocumentExtractionError::ResourceLimitExceeded;
    return false;
  }
  for (int index = 0; index < pageCount; ++index) {
    if (control.interrupted(result.error)) {
      return false;
    }
    std::unique_ptr<poppler::page> page(document->create_page(index));
    if (control.interrupted(result.error))
      return false;
    if (!page) {
      result.error = DocumentExtractionError::MalformedPdf;
      return false;
    }
    appendBounded(result.text, fromPopplerString(page->text()),
                  result.textTruncated);
    if (control.interrupted(result.error))
      return false;
    appendSeparator(result.text, u'\n', result.textTruncated);
    if (result.textTruncated)
      break;
  }
  return true;
}

[[nodiscard]] std::optional<ArchiveKind>
archiveKindForType(const DocumentTypeDescriptor &type) {
  if (type.extension == QStringLiteral(".odt"))
    return ArchiveKind::Odt;
  if (type.extension == QStringLiteral(".ods"))
    return ArchiveKind::Ods;
  if (type.extension == QStringLiteral(".odp"))
    return ArchiveKind::Odp;
  if (type.extension == QStringLiteral(".docx"))
    return ArchiveKind::Docx;
  if (type.extension == QStringLiteral(".xlsx"))
    return ArchiveKind::Xlsx;
  if (type.extension == QStringLiteral(".pptx"))
    return ArchiveKind::Pptx;
  return std::nullopt;
}

[[nodiscard]] bool
archiveEntryIsRelevant(const QByteArray &name, const ArchiveKind kind,
                       const DocumentExtractionPolicy &policy) {
  if (kind == ArchiveKind::Odt || kind == ArchiveKind::Ods ||
      kind == ArchiveKind::Odp) {
    return name == "mimetype" ||
           (policy.includeDocumentContents && name == "content.xml") ||
           (policy.includeDocumentMetadata && name == "meta.xml");
  }

  if (name == "[Content_Types].xml")
    return true;
  if (policy.includeDocumentMetadata && name == "docProps/core.xml")
    return true;
  if (!policy.includeDocumentContents)
    return false;
  const auto isNumberedXmlPart = [](const QByteArrayView value,
                                    const QByteArrayView prefix) {
    constexpr auto suffix = QByteArrayView(".xml");
    if (!value.startsWith(prefix) || !value.endsWith(suffix))
      return false;
    const auto digits = value.sliced(
        prefix.size(), value.size() - prefix.size() - suffix.size());
    return !digits.isEmpty() && digits.front() >= '1' &&
           digits.front() <= '9' &&
           std::all_of(digits.begin(), digits.end(), [](const char character) {
             return character >= '0' && character <= '9';
           });
  };
  switch (kind) {
  case ArchiveKind::Docx:
    return name == "word/document.xml";
  case ArchiveKind::Xlsx:
    return name == "xl/workbook.xml" || name == "xl/sharedStrings.xml" ||
           isNumberedXmlPart(name, "xl/worksheets/sheet");
  case ArchiveKind::Pptx:
    return name == "ppt/presentation.xml" ||
           isNumberedXmlPart(name, "ppt/slides/slide");
  case ArchiveKind::Odt:
  case ArchiveKind::Ods:
  case ArchiveKind::Odp:
    break;
  }
  return false;
}

[[nodiscard]] bool openDocumentArchive(const QByteArray &bytes,
                                       const ArchiveKind kind,
                                       const DocumentExtractionPolicy &policy,
                                       OpenArchive &opened,
                                       DocumentExtractionResult &result,
                                       const ExtractionControl &control) {
  zip_error_t openError;
  zip_error_init(&openError);
  auto *source = zip_source_buffer_create(
      bytes.constData(), static_cast<zip_uint64_t>(bytes.size()), 0,
      &openError);
  if (!source) {
    zip_error_fini(&openError);
    result.error = DocumentExtractionError::MalformedZip;
    return false;
  }
  auto *rawArchive =
      zip_open_from_source(source, ZIP_RDONLY | ZIP_CHECKCONS, &openError);
  if (control.interrupted(result.error)) {
    if (rawArchive)
      zip_close(rawArchive);
    else
      zip_source_free(source);
    zip_error_fini(&openError);
    return false;
  }
  if (!rawArchive) {
    zip_source_free(source);
    zip_error_fini(&openError);
    result.error = DocumentExtractionError::MalformedZip;
    return false;
  }
  zip_error_fini(&openError);
  opened.archive.reset(rawArchive);

  const auto count = zip_get_num_entries(opened.archive.get(), 0);
  if (count < 0 ||
      static_cast<quint64>(count) > maximumDocumentArchiveEntryCount) {
    result.error = DocumentExtractionError::ResourceLimitExceeded;
    return false;
  }

  quint64 expandedBytes = 0;
  for (zip_uint64_t index = 0; index < static_cast<zip_uint64_t>(count);
       ++index) {
    if (control.interrupted(result.error)) {
      return false;
    }
    const auto *rawName = zip_get_name(opened.archive.get(), index,
                                       ZIP_FL_ENC_RAW | ZIP_FL_UNCHANGED);
    if (!rawName)
      continue;
    const QByteArray name(rawName);
    if (!archiveEntryIsRelevant(name, kind, policy))
      continue;
    if (std::any_of(
            opened.entries.cbegin(), opened.entries.cend(),
            [&name](const auto &entry) { return entry.name == name; })) {
      result.error = DocumentExtractionError::MalformedZip;
      return false;
    }

    zip_stat_t attributes;
    zip_stat_init(&attributes);
    constexpr zip_uint64_t required = ZIP_STAT_SIZE | ZIP_STAT_COMP_SIZE |
                                      ZIP_STAT_COMP_METHOD |
                                      ZIP_STAT_ENCRYPTION_METHOD;
    if (zip_stat_index(opened.archive.get(), index,
                       ZIP_FL_ENC_RAW | ZIP_FL_UNCHANGED, &attributes) != 0 ||
        (attributes.valid & required) != required ||
        (attributes.comp_method != ZIP_CM_STORE &&
         attributes.comp_method != ZIP_CM_DEFLATE) ||
        attributes.encryption_method != ZIP_EM_NONE) {
      result.error = DocumentExtractionError::MalformedZip;
      return false;
    }
    if (attributes.size > maximumDocumentArchiveEntryBytes ||
        expandedBytes > maximumDocumentArchiveExpandedBytes - attributes.size ||
        opened.entries.size() >=
            static_cast<std::size_t>(
                maximumRelevantDocumentArchiveEntryCount)) {
      result.error = DocumentExtractionError::ResourceLimitExceeded;
      return false;
    }
    expandedBytes += attributes.size;
    opened.entries.push_back({name, index, attributes.size});
  }
  return true;
}

[[nodiscard]] const ArchiveEntry *findEntry(const OpenArchive &archive,
                                            const QByteArrayView name) {
  const auto found =
      std::find_if(archive.entries.cbegin(), archive.entries.cend(),
                   [name](const auto &entry) { return entry.name == name; });
  return found == archive.entries.cend() ? nullptr : std::addressof(*found);
}

[[nodiscard]] bool readArchiveEntry(OpenArchive &archive,
                                    const ArchiveEntry &entry,
                                    QByteArray &contents,
                                    DocumentExtractionResult &result,
                                    const ExtractionControl &control) {
  ZipFile file(
      zip_fopen_index(archive.archive.get(), entry.index, ZIP_FL_UNCHANGED));
  if (!file) {
    result.error = DocumentExtractionError::MalformedZip;
    return false;
  }
  contents.clear();
  contents.reserve(static_cast<qsizetype>(entry.size));
  std::array<char, 64 * 1'024> buffer{};
  while (true) {
    if (control.interrupted(result.error)) {
      return false;
    }
    const auto count = zip_fread(file.get(), buffer.data(), buffer.size());
    if (control.interrupted(result.error))
      return false;
    if (count < 0) {
      result.error = DocumentExtractionError::MalformedZip;
      return false;
    }
    if (count == 0)
      break;
    if (contents.size() >
        static_cast<qsizetype>(maximumDocumentArchiveEntryBytes) - count) {
      result.error = DocumentExtractionError::ResourceLimitExceeded;
      return false;
    }
    contents.append(buffer.data(), static_cast<qsizetype>(count));
  }
  if (static_cast<quint64>(contents.size()) != entry.size) {
    result.error = DocumentExtractionError::MalformedZip;
    return false;
  }
  auto *rawFile = file.release();
  if (zip_fclose(rawFile) != 0) {
    result.error = DocumentExtractionError::MalformedZip;
    return false;
  }
  return true;
}

[[nodiscard]] bool parseXmlDocument(const QByteArray &bytes,
                                    const ExtractionControl &control,
                                    const auto &visitor,
                                    DocumentExtractionResult &result) {
  QXmlStreamReader xml(bytes);
  while (!xml.atEnd()) {
    if (control.interrupted(result.error)) {
      return false;
    }
    xml.readNext();
    if (isForbiddenXmlToken(xml)) {
      result.error = DocumentExtractionError::MalformedXml;
      return false;
    }
    visitor(xml);
  }
  if (xml.hasError()) {
    result.error = DocumentExtractionError::MalformedXml;
    return false;
  }
  return true;
}

[[nodiscard]] bool namespaceIs(const QStringView actual,
                               const char16_t *expected) {
  return actual == QStringView(expected);
}

void parseOdfBodyToken(const QXmlStreamReader &xml,
                       DocumentExtractionResult &result, int &captureDepth) {
  if (xml.isStartElement()) {
    if (captureDepth > 0) {
      if (namespaceIs(xml.namespaceUri(), odfTextNamespace) &&
          xml.name() == u"tab")
        appendBounded(result.text, u"\t", result.textTruncated);
      else if (namespaceIs(xml.namespaceUri(), odfTextNamespace) &&
               xml.name() == u"line-break")
        appendSeparator(result.text, u'\n', result.textTruncated);
      ++captureDepth;
    } else if (namespaceIs(xml.namespaceUri(), odfTextNamespace) &&
               (xml.name() == u"p" || xml.name() == u"h")) {
      captureDepth = 1;
    } else if (namespaceIs(xml.namespaceUri(), odfTextNamespace) &&
               xml.name() == u"tab") {
      appendBounded(result.text, u"\t", result.textTruncated);
    } else if (namespaceIs(xml.namespaceUri(), odfTextNamespace) &&
               xml.name() == u"line-break") {
      appendSeparator(result.text, u'\n', result.textTruncated);
    }
  } else if (xml.isCharacters() && captureDepth > 0) {
    appendBounded(result.text, xml.text(), result.textTruncated);
  } else if (xml.isEndElement() && captureDepth > 0) {
    --captureDepth;
    if (captureDepth == 0)
      appendSeparator(result.text, u'\n', result.textTruncated);
  }
}

enum class MetadataField {
  None,
  Title,
  InitialAuthor,
  Author,
  Subject,
  Keywords,
};

void commitMetadataField(const MetadataField field, QString value,
                         QString &initialAuthor,
                         DocumentExtractionResult &result) {
  switch (field) {
  case MetadataField::Title:
    setMetadataValue(result.metadata.title, std::move(value),
                     result.metadataTruncated);
    break;
  case MetadataField::InitialAuthor:
    setMetadataValue(initialAuthor, std::move(value), result.metadataTruncated,
                     true);
    break;
  case MetadataField::Author:
    setMetadataValue(result.metadata.author, std::move(value),
                     result.metadataTruncated);
    break;
  case MetadataField::Subject:
    setMetadataValue(result.metadata.subject, std::move(value),
                     result.metadataTruncated);
    break;
  case MetadataField::Keywords:
    setMetadataValue(result.metadata.keywords, std::move(value),
                     result.metadataTruncated);
    break;
  case MetadataField::None:
    break;
  }
}

[[nodiscard]] bool parseMetadataXml(const QByteArray &bytes,
                                    const bool openDocument,
                                    DocumentExtractionResult &result,
                                    const ExtractionControl &control) {
  MetadataField field = MetadataField::None;
  int fieldDepth = 0;
  QString value;
  QString initialAuthor;
  const auto visitor = [&](const QXmlStreamReader &xml) {
    if (xml.isStartElement()) {
      if (fieldDepth > 0) {
        ++fieldDepth;
        return;
      }
      const auto name = xml.name();
      const auto uri = xml.namespaceUri();
      if (namespaceIs(uri, dublinCoreNamespace) && name == u"title")
        field = MetadataField::Title;
      else if (namespaceIs(uri, dublinCoreNamespace) && name == u"creator")
        field = MetadataField::Author;
      else if (namespaceIs(uri, dublinCoreNamespace) && name == u"subject")
        field = MetadataField::Subject;
      else if (openDocument && namespaceIs(uri, odfMetadataNamespace) &&
               name == u"initial-creator")
        field = MetadataField::InitialAuthor;
      else if (openDocument && namespaceIs(uri, odfMetadataNamespace) &&
               name == u"keyword")
        field = MetadataField::Keywords;
      else if (!openDocument &&
               (namespaceIs(uri, corePropertiesNamespace) ||
                namespaceIs(uri, strictCorePropertiesNamespace)) &&
               name == u"keywords")
        field = MetadataField::Keywords;
      if (field != MetadataField::None) {
        fieldDepth = 1;
        value.clear();
      }
    } else if (xml.isCharacters() && fieldDepth > 0) {
      if (value.size() <= maximumDocumentMetadataFieldCodeUnits)
        value.append(xml.text().left(maximumDocumentMetadataFieldCodeUnits + 1 -
                                     value.size()));
      if (value.size() > maximumDocumentMetadataFieldCodeUnits)
        result.metadataTruncated = true;
    } else if (xml.isEndElement() && fieldDepth > 0) {
      --fieldDepth;
      if (fieldDepth == 0) {
        commitMetadataField(field, value, initialAuthor, result);
        field = MetadataField::None;
        value.clear();
      }
    }
  };
  if (!parseXmlDocument(bytes, control, visitor, result))
    return false;
  if (!initialAuthor.isEmpty())
    result.metadata.author = initialAuthor;
  return true;
}

[[nodiscard]] bool validateContentTypes(const QByteArray &bytes,
                                        const ArchiveKind kind,
                                        DocumentExtractionResult &result,
                                        const ExtractionControl &control) {
  QString expectedPart;
  QString expectedType;
  switch (kind) {
  case ArchiveKind::Docx:
    expectedPart = QStringLiteral("/word/document.xml");
    expectedType = QString::fromLatin1(docxMainContentType);
    break;
  case ArchiveKind::Xlsx:
    expectedPart = QStringLiteral("/xl/workbook.xml");
    expectedType = QString::fromLatin1(xlsxMainContentType);
    break;
  case ArchiveKind::Pptx:
    expectedPart = QStringLiteral("/ppt/presentation.xml");
    expectedType = QString::fromLatin1(pptxMainContentType);
    break;
  case ArchiveKind::Odt:
  case ArchiveKind::Ods:
  case ArchiveKind::Odp:
    result.error = DocumentExtractionError::InvalidDocumentType;
    return false;
  }

  bool found = false;
  const auto visitor = [&](const QXmlStreamReader &xml) {
    if (!xml.isStartElement() || xml.name() != u"Override" ||
        !namespaceIs(xml.namespaceUri(), contentTypesNamespace))
      return;
    const auto attributes = xml.attributes();
    if (attributes.value(u"PartName") == expectedPart &&
        attributes.value(u"ContentType") == expectedType)
      found = true;
  };
  if (!parseXmlDocument(bytes, control, visitor, result))
    return false;
  if (!found) {
    result.error = DocumentExtractionError::InvalidDocumentType;
    return false;
  }
  return true;
}

[[nodiscard]] bool parseOoxmlBody(const QByteArray &bytes,
                                  const ArchiveKind kind,
                                  DocumentExtractionResult &result,
                                  const ExtractionControl &control) {
  int captureDepth = 0;
  const auto visitor = [&](const QXmlStreamReader &xml) {
    if (xml.isStartElement()) {
      if (captureDepth > 0) {
        ++captureDepth;
        return;
      }
      const auto uri = xml.namespaceUri();
      const auto name = xml.name();
      bool captures = false;
      if (kind == ArchiveKind::Docx)
        captures = (namespaceIs(uri, transitionalWordNamespace) ||
                    namespaceIs(uri, strictWordNamespace)) &&
                   name == u"t";
      else if (kind == ArchiveKind::Xlsx)
        captures = (namespaceIs(uri, transitionalSpreadsheetNamespace) ||
                    namespaceIs(uri, strictSpreadsheetNamespace)) &&
                   (name == u"t" || name == u"v");
      else if (kind == ArchiveKind::Pptx)
        captures = (namespaceIs(uri, transitionalDrawingNamespace) ||
                    namespaceIs(uri, strictDrawingNamespace)) &&
                   name == u"t";
      if (captures)
        captureDepth = 1;
      if (kind == ArchiveKind::Docx &&
          (namespaceIs(uri, transitionalWordNamespace) ||
           namespaceIs(uri, strictWordNamespace)) &&
          (name == u"tab" || name == u"br")) {
        appendBounded(result.text, name == u"tab" ? u"\t" : u"\n",
                      result.textTruncated);
      }
    } else if (xml.isCharacters() && captureDepth > 0) {
      appendBounded(result.text, xml.text(), result.textTruncated);
    } else if (xml.isEndElement()) {
      if (captureDepth > 0) {
        --captureDepth;
        if (captureDepth == 0)
          appendBounded(result.text, u" ", result.textTruncated);
      }
      const auto uri = xml.namespaceUri();
      const auto name = xml.name();
      if ((kind == ArchiveKind::Docx &&
           (namespaceIs(uri, transitionalWordNamespace) ||
            namespaceIs(uri, strictWordNamespace)) &&
           name == u"p") ||
          (kind == ArchiveKind::Xlsx &&
           (namespaceIs(uri, transitionalSpreadsheetNamespace) ||
            namespaceIs(uri, strictSpreadsheetNamespace)) &&
           name == u"row") ||
          (kind == ArchiveKind::Pptx &&
           (namespaceIs(uri, transitionalDrawingNamespace) ||
            namespaceIs(uri, strictDrawingNamespace)) &&
           name == u"p")) {
        appendSeparator(result.text, u'\n', result.textTruncated);
      }
    }
  };
  return parseXmlDocument(bytes, control, visitor, result);
}

[[nodiscard]] bool validateXml(const QByteArray &bytes,
                               DocumentExtractionResult &result,
                               const ExtractionControl &control) {
  const auto visitor = [](const QXmlStreamReader &) {};
  return parseXmlDocument(bytes, control, visitor, result);
}

[[nodiscard]] bool extractArchive(const QByteArray &bytes,
                                  const DocumentTypeDescriptor &type,
                                  const DocumentExtractionPolicy &policy,
                                  DocumentExtractionResult &result,
                                  const ExtractionControl &control) {
  const auto kind = archiveKindForType(type);
  if (!kind) {
    result.error = DocumentExtractionError::InvalidDocumentType;
    return false;
  }
  OpenArchive archive;
  if (!openDocumentArchive(bytes, *kind, policy, archive, result, control)) {
    return false;
  }

  QByteArray entryBytes;
  if (*kind == ArchiveKind::Odt || *kind == ArchiveKind::Ods ||
      *kind == ArchiveKind::Odp) {
    const auto *mimetype = findEntry(archive, QByteArrayView("mimetype"));
    if (!mimetype ||
        !readArchiveEntry(archive, *mimetype, entryBytes, result, control)) {
      if (result.error == DocumentExtractionError::None)
        result.error = DocumentExtractionError::InvalidDocumentType;
      return false;
    }
    const char *expectedMime = *kind == ArchiveKind::Odt ? odfTextMime
                               : *kind == ArchiveKind::Ods
                                   ? odfSpreadsheetMime
                                   : odfPresentationMime;
    if (entryBytes != expectedMime) {
      result.error = DocumentExtractionError::InvalidDocumentType;
      return false;
    }
    if (policy.includeDocumentContents) {
      const auto *content = findEntry(archive, QByteArrayView("content.xml"));
      if (!content ||
          !readArchiveEntry(archive, *content, entryBytes, result, control)) {
        if (result.error == DocumentExtractionError::None)
          result.error = DocumentExtractionError::InvalidDocumentType;
        return false;
      }
      int captureDepth = 0;
      const auto visitor = [&](const QXmlStreamReader &xml) {
        parseOdfBodyToken(xml, result, captureDepth);
      };
      if (!parseXmlDocument(entryBytes, control, visitor, result))
        return false;
    }
    if (policy.includeDocumentMetadata) {
      if (const auto *metadata =
              findEntry(archive, QByteArrayView("meta.xml"))) {
        if (!readArchiveEntry(archive, *metadata, entryBytes, result,
                              control) ||
            !parseMetadataXml(entryBytes, true, result, control)) {
          return false;
        }
      }
    }
    return true;
  }

  const auto *contentTypes =
      findEntry(archive, QByteArrayView("[Content_Types].xml"));
  if (!contentTypes ||
      !readArchiveEntry(archive, *contentTypes, entryBytes, result, control) ||
      !validateContentTypes(entryBytes, *kind, result, control)) {
    if (result.error == DocumentExtractionError::None)
      result.error = DocumentExtractionError::InvalidDocumentType;
    return false;
  }

  if (policy.includeDocumentMetadata) {
    if (const auto *metadata =
            findEntry(archive, QByteArrayView("docProps/core.xml"))) {
      if (!readArchiveEntry(archive, *metadata, entryBytes, result, control) ||
          !parseMetadataXml(entryBytes, false, result, control)) {
        return false;
      }
    }
  }
  if (!policy.includeDocumentContents)
    return true;

  std::vector<const ArchiveEntry *> bodies;
  for (const auto &entry : archive.entries) {
    if (*kind == ArchiveKind::Docx && entry.name == "word/document.xml")
      bodies.push_back(std::addressof(entry));
    else if (*kind == ArchiveKind::Xlsx &&
             archiveEntryIsRelevant(entry.name, *kind, policy) &&
             entry.name != "[Content_Types].xml" &&
             entry.name != "docProps/core.xml")
      bodies.push_back(std::addressof(entry));
    else if (*kind == ArchiveKind::Pptx &&
             archiveEntryIsRelevant(entry.name, *kind, policy) &&
             entry.name != "[Content_Types].xml" &&
             entry.name != "docProps/core.xml")
      bodies.push_back(std::addressof(entry));
  }
  std::sort(bodies.begin(), bodies.end(),
            [](const auto *left, const auto *right) {
              return left->name < right->name;
            });
  const QByteArray requiredMain =
      *kind == ArchiveKind::Docx   ? QByteArrayLiteral("word/document.xml")
      : *kind == ArchiveKind::Xlsx ? QByteArrayLiteral("xl/workbook.xml")
                                   : QByteArrayLiteral("ppt/presentation.xml");
  if (std::none_of(bodies.cbegin(), bodies.cend(),
                   [&requiredMain](const auto *entry) {
                     return entry->name == requiredMain;
                   })) {
    result.error = DocumentExtractionError::InvalidDocumentType;
    return false;
  }

  for (const auto *entry : bodies) {
    if (!readArchiveEntry(archive, *entry, entryBytes, result, control))
      return false;
    const bool mainOnly =
        (*kind == ArchiveKind::Xlsx && entry->name == "xl/workbook.xml") ||
        (*kind == ArchiveKind::Pptx && entry->name == "ppt/presentation.xml");
    if (mainOnly) {
      if (!validateXml(entryBytes, result, control))
        return false;
    } else if (!parseOoxmlBody(entryBytes, *kind, result, control)) {
      return false;
    }
  }
  return true;
}

void clearSensitiveResult(DocumentExtractionResult &result) {
  result.text.clear();
  result.metadata = {};
  result.textTruncated = false;
  result.metadataTruncated = false;
}

} // namespace

const QVector<DocumentTypeDescriptor> &documentExtractionTypesV1() {
  static const QVector<DocumentTypeDescriptor> types = makeTypeDescriptors();
  return types;
}

quint64 documentInputSizeLimitBytes(const DocumentInputSizeLimit limit) {
  switch (limit) {
  case DocumentInputSizeLimit::MiB1:
    return bytesPerMiB;
  case DocumentInputSizeLimit::MiB5:
    return 5ULL * bytesPerMiB;
  case DocumentInputSizeLimit::MiB10:
    return 10ULL * bytesPerMiB;
  case DocumentInputSizeLimit::MiB25:
    return 25ULL * bytesPerMiB;
  }
  return 0;
}

DocumentExtractionResult extractDocumentFromFileDescriptor(
    const int fileDescriptor, const QStringView safeBasename,
    const quint64 declaredSizeBytes, const DocumentExtractionPolicy &policy,
    const std::stop_token cancellation, const ExtractionDeadline &deadline) {
  DocumentExtractionResult result;
  const ExtractionControl control{cancellation, deadline};
  if (!policyIsValid(policy)) {
    result.error = DocumentExtractionError::InvalidPolicy;
    return result;
  }
  if (!policyHasAnySource(policy)) {
    result.status = DocumentExtractionStatus::Disabled;
    result.skipped = DocumentExtractionSkipped::NoEnabledSources;
    return result;
  }
  if (!validBasename(safeBasename)) {
    result.error = DocumentExtractionError::InvalidBasename;
    return result;
  }
  const auto *type = descriptorForBasename(safeBasename);
  if (!type) {
    result.status = DocumentExtractionStatus::Skipped;
    result.skipped = DocumentExtractionSkipped::UnsupportedType;
    return result;
  }
  result.family = type->family;
  result.mediaType = type->mediaType;
  if (!familyIsEnabled(type->family, policy)) {
    result.status = DocumentExtractionStatus::Skipped;
    result.skipped = DocumentExtractionSkipped::SourceDisabled;
    return result;
  }
  if (control.interrupted(result.error)) {
    result.status = result.error == DocumentExtractionError::Cancelled
                        ? DocumentExtractionStatus::Cancelled
                        : DocumentExtractionStatus::TimeBudgetExceeded;
    return result;
  }

  const UniqueFd descriptor(::fcntl(fileDescriptor, F_DUPFD_CLOEXEC, 3));
  if (!descriptor) {
    result.error = DocumentExtractionError::DescriptorDuplicationFailed;
    return result;
  }
  struct stat before{};
  if (::fstat(descriptor.get(), &before) != 0) {
    result.error = DocumentExtractionError::DescriptorInspectionFailed;
    return result;
  }
  if (!S_ISREG(before.st_mode) || before.st_size < 0) {
    result.error = DocumentExtractionError::NotRegularFile;
    return result;
  }
  if (static_cast<quint64>(before.st_size) != declaredSizeBytes) {
    result.error = DocumentExtractionError::SizeMismatch;
    return result;
  }
  if (declaredSizeBytes >
      documentInputSizeLimitBytes(policy.maximumInputSize)) {
    result.status = DocumentExtractionStatus::Skipped;
    result.skipped = DocumentExtractionSkipped::SizeLimitExceeded;
    result.error = DocumentExtractionError::None;
    return result;
  }

  QByteArray bytes;
  if (!readDescriptorBytes(descriptor.get(), declaredSizeBytes, control, bytes,
                           result.error)) {
    result.status =
        result.error == DocumentExtractionError::Cancelled
            ? DocumentExtractionStatus::Cancelled
        : result.error == DocumentExtractionError::TimeBudgetExceeded
            ? DocumentExtractionStatus::TimeBudgetExceeded
            : DocumentExtractionStatus::Failed;
    clearSensitiveResult(result);
    return result;
  }
  result.bytesRead = declaredSizeBytes;
  struct stat after{};
  if (::fstat(descriptor.get(), &after) != 0) {
    result.error = DocumentExtractionError::DescriptorInspectionFailed;
    clearSensitiveResult(result);
    return result;
  }
  if (!sameFileSnapshot(before, after)) {
    result.error = DocumentExtractionError::FileChanged;
    clearSensitiveResult(result);
    return result;
  }

  bool extracted = false;
  if (type->family == DocumentSourceFamily::TextAndMarkup ||
      type->family == DocumentSourceFamily::SourceCode) {
    extracted = extractTextOrSource(bytes, *type, result, control);
  } else if (type->family == DocumentSourceFamily::Pdf) {
    extracted = extractPdf(bytes, policy, result, control);
  } else {
    extracted = extractArchive(bytes, *type, policy, result, control);
  }

  if (!extracted) {
    clearSensitiveResult(result);
    if (result.skipped != DocumentExtractionSkipped::None) {
      result.status = DocumentExtractionStatus::Skipped;
      result.error = DocumentExtractionError::None;
    } else if (result.error == DocumentExtractionError::Cancelled) {
      result.status = DocumentExtractionStatus::Cancelled;
    } else if (result.error == DocumentExtractionError::TimeBudgetExceeded) {
      result.status = DocumentExtractionStatus::TimeBudgetExceeded;
    } else {
      result.status = DocumentExtractionStatus::Failed;
    }
    return result;
  }
  if (control.interrupted(result.error)) {
    result.status = result.error == DocumentExtractionError::Cancelled
                        ? DocumentExtractionStatus::Cancelled
                        : DocumentExtractionStatus::TimeBudgetExceeded;
    clearSensitiveResult(result);
    return result;
  }
  result.status = result.textTruncated || result.metadataTruncated
                      ? DocumentExtractionStatus::CompleteWithTruncation
                      : DocumentExtractionStatus::Complete;
  result.error = DocumentExtractionError::None;
  result.skipped = DocumentExtractionSkipped::None;
  return result;
}

} // namespace HyprShelld::Searchd
