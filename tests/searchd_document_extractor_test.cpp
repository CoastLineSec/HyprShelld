#include "searchd/document_extractor.h"
#include "searchd/extraction_process.h"
#include <QCoreApplication>

#include <QByteArray>
#include <QFile>
#include <QStringList>
#include <QTemporaryDir>
#include <QVector>

#include <zip.h>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <concepts>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <utility>
#include <vector>

using namespace HyprShelld::Searchd;

namespace {

#define REQUIRE(condition)                                                     \
  do {                                                                         \
    if (!(condition))                                                          \
      throw std::runtime_error(#condition);                                    \
  } while (false)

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

private:
  int descriptor_ = -1;
};

[[nodiscard]] UniqueFd anonymousFile(const QByteArray &bytes) {
  std::array<char, 64> path{};
  constexpr char pattern[] = "/tmp/hyprshelld-document-test-XXXXXX";
  std::copy_n(pattern, sizeof(pattern), path.begin());
  const auto descriptor = ::mkstemp(path.data());
  REQUIRE(descriptor >= 0);
  REQUIRE(::unlink(path.data()) == 0);
  quint64 offset = 0;
  while (offset < static_cast<quint64>(bytes.size())) {
    const auto count = ::write(descriptor, bytes.constData() + offset,
                               static_cast<std::size_t>(bytes.size()) - offset);
    REQUIRE(count > 0);
    offset += static_cast<quint64>(count);
  }
  REQUIRE(::fsync(descriptor) == 0);
  return UniqueFd(descriptor);
}

[[nodiscard]] DocumentExtractionResult
extract(const QByteArray &bytes, const QString &basename,
        const DocumentExtractionPolicy &policy,
        const std::stop_token cancellation = {},
        const ExtractionDeadline &deadline = ExtractionDeadline::unlimited()) {
  const auto file = anonymousFile(bytes);
  return extractDocumentIsolated(file.get(), basename,
                                           static_cast<quint64>(bytes.size()),
                                           policy, cancellation, deadline);
}

[[nodiscard]] QByteArray makePdf() {
  const QByteArray pageText =
      "BT /F1 12 Tf 72 720 Td (PDF searchable body) Tj ET";
  const QVector<QByteArray> objects = {
      "<< /Type /Catalog /Pages 2 0 R >>",
      "<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
      "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] "
      "/Resources << /Font << /F1 5 0 R >> >> /Contents 4 0 R >>",
      "<< /Length " + QByteArray::number(pageText.size()) + " >>\nstream\n" +
          pageText + "\nendstream",
      "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>",
      "<< /Title (PDF title) /Author (PDF author) /Subject (PDF subject) "
      "/Keywords (one; two) >>",
  };

  QByteArray pdf("%PDF-1.4\n");
  QVector<qsizetype> offsets;
  for (qsizetype index = 0; index < objects.size(); ++index) {
    offsets.append(pdf.size());
    pdf += QByteArray::number(index + 1) + " 0 obj\n" + objects.at(index) +
           "\nendobj\n";
  }
  const auto xrefOffset = pdf.size();
  pdf += "xref\n0 " + QByteArray::number(objects.size() + 1) +
         "\n0000000000 65535 f \n";
  for (const auto offset : offsets) {
    pdf += QByteArray::number(offset).rightJustified(10, '0') + " 00000 n \n";
  }
  pdf += "trailer\n<< /Size " + QByteArray::number(objects.size() + 1) +
         " /Root 1 0 R /Info 6 0 R >>\nstartxref\n" +
         QByteArray::number(xrefOffset) + "\n%%EOF\n";
  return pdf;
}

[[nodiscard]] QByteArray
makeZip(const QVector<std::pair<QByteArray, QByteArray>> &entries) {
  QTemporaryDir temporary;
  REQUIRE(temporary.isValid());
  const auto path = temporary.filePath(QStringLiteral("fixture.zip"));
  int error = 0;
  auto *archive = zip_open(QFile::encodeName(path).constData(),
                           ZIP_CREATE | ZIP_TRUNCATE, &error);
  REQUIRE(archive != nullptr);
  for (const auto &[name, contents] : entries) {
    auto *source =
        zip_source_buffer(archive, contents.constData(),
                          static_cast<zip_uint64_t>(contents.size()), 0);
    REQUIRE(source != nullptr);
    if (zip_file_add(archive, name.constData(), source,
                     ZIP_FL_ENC_UTF_8 | ZIP_FL_OVERWRITE) < 0) {
      zip_source_free(source);
      zip_discard(archive);
      throw std::runtime_error("zip_file_add");
    }
  }
  REQUIRE(zip_close(archive) == 0);
  QFile file(path);
  REQUIRE(file.open(QIODevice::ReadOnly));
  return file.readAll();
}

[[nodiscard]] QByteArray odfContent(const QByteArray &text) {
  return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
         "<office:document-content "
         "xmlns:office=\"urn:oasis:names:tc:opendocument:xmlns:office:1.0\" "
         "xmlns:text=\"urn:oasis:names:tc:opendocument:xmlns:text:1.0\">"
         "<office:body><office:text><text:p>" +
         text +
         "</text:p></office:text></office:body>"
         "</office:document-content>";
}

[[nodiscard]] QByteArray odfMetadata() {
  return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
         "<office:document-meta "
         "xmlns:office=\"urn:oasis:names:tc:opendocument:xmlns:office:1.0\" "
         "xmlns:dc=\"http://purl.org/dc/elements/1.1/\" "
         "xmlns:meta=\"urn:oasis:names:tc:opendocument:xmlns:meta:1.0\">"
         "<office:meta><dc:title>ODF title</dc:title>"
         "<meta:initial-creator>ODF author</meta:initial-creator>"
         "<dc:subject>ODF subject</dc:subject>"
         "<meta:keyword>alpha</meta:keyword><meta:keyword>beta</meta:keyword>"
         "</office:meta></office:document-meta>";
}

[[nodiscard]] QByteArray contentTypes(const QByteArray &part,
                                      const QByteArray &type) {
  return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
         "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/"
         "content-types\"><Override PartName=\"" +
         part + "\" ContentType=\"" + type + "\"/></Types>";
}

[[nodiscard]] QByteArray ooxmlMetadata() {
  return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
         "<cp:coreProperties "
         "xmlns:cp=\"http://schemas.openxmlformats.org/package/2006/metadata/"
         "core-properties\" "
         "xmlns:dc=\"http://purl.org/dc/elements/1.1/\">"
         "<dc:title>OOXML title</dc:title><dc:creator>OOXML author</dc:creator>"
         "<dc:subject>OOXML subject</dc:subject>"
         "<cp:keywords>red; blue</cp:keywords></cp:coreProperties>";
}

[[nodiscard]] DocumentExtractionPolicy textPolicy() {
  DocumentExtractionPolicy policy;
  policy.includeTextAndMarkupContents = true;
  return policy;
}

[[nodiscard]] DocumentExtractionPolicy sourcePolicy() {
  DocumentExtractionPolicy policy;
  policy.includeSourceCodeContents = true;
  return policy;
}

[[nodiscard]] DocumentExtractionPolicy documentPolicy() {
  DocumentExtractionPolicy policy;
  policy.includeDocumentContents = true;
  policy.includeDocumentMetadata = true;
  return policy;
}

void defaultOffAndDescriptorOnlyApi() {
  using Function = DocumentExtractionResult (*)(
      int, QStringView, quint64, const DocumentExtractionPolicy &,
      std::stop_token, const ExtractionDeadline &);
  static_assert(
      std::same_as<decltype(&extractDocumentFromFileDescriptor), Function>);

  const DocumentExtractionPolicy disabled;
  const auto result =
      extractDocumentFromFileDescriptor(-1, u"not-opened.txt", 123, disabled);
  REQUIRE(result.status == DocumentExtractionStatus::Disabled);
  REQUIRE(result.skipped == DocumentExtractionSkipped::NoEnabledSources);
  REQUIRE(result.error == DocumentExtractionError::None);
  REQUIRE(disabled.maximumInputSize == DocumentInputSizeLimit::MiB5);

  const auto bytes = QByteArrayLiteral("descriptor-only searchable text");
  const auto file = anonymousFile(bytes);
  REQUIRE(::lseek(file.get(), 7, SEEK_SET) == 7);
  const auto extracted = extractDocumentFromFileDescriptor(
      file.get(), u"made-up-name.txt", static_cast<quint64>(bytes.size()),
      textPolicy());
  REQUIRE(extracted.status == DocumentExtractionStatus::Complete);
  REQUIRE(extracted.text.contains(QStringLiteral("descriptor-only")));
  REQUIRE(::lseek(file.get(), 0, SEEK_CUR) == 7);

  const auto invalidName = extractDocumentFromFileDescriptor(
      file.get(), u"../made-up-name.txt", static_cast<quint64>(bytes.size()),
      textPolicy());
  REQUIRE(invalidName.status == DocumentExtractionStatus::Failed);
  REQUIRE(invalidName.error == DocumentExtractionError::InvalidBasename);
}

void exactVersionedAllowlist() {
  REQUIRE(documentExtractionAllowlistVersion == 1);
  const auto &types = documentExtractionTypesV1();
  REQUIRE(!types.isEmpty());

  const QStringList text = {
      QStringLiteral(".txt"),   QStringLiteral(".text"),
      QStringLiteral(".md"),    QStringLiteral(".markdown"),
      QStringLiteral(".csv"),   QStringLiteral(".tsv"),
      QStringLiteral(".json"),  QStringLiteral(".xml"),
      QStringLiteral(".html"),  QStringLiteral(".htm"),
      QStringLiteral(".xhtml"),
  };
  const QStringList source = {
      QStringLiteral(".c"),     QStringLiteral(".h"),
      QStringLiteral(".cc"),    QStringLiteral(".cpp"),
      QStringLiteral(".cxx"),   QStringLiteral(".hh"),
      QStringLiteral(".hpp"),   QStringLiteral(".hxx"),
      QStringLiteral(".m"),     QStringLiteral(".mm"),
      QStringLiteral(".cs"),    QStringLiteral(".java"),
      QStringLiteral(".kt"),    QStringLiteral(".kts"),
      QStringLiteral(".swift"), QStringLiteral(".go"),
      QStringLiteral(".rs"),    QStringLiteral(".zig"),
      QStringLiteral(".py"),    QStringLiteral(".pyw"),
      QStringLiteral(".rb"),    QStringLiteral(".php"),
      QStringLiteral(".pl"),    QStringLiteral(".pm"),
      QStringLiteral(".lua"),   QStringLiteral(".js"),
      QStringLiteral(".jsx"),   QStringLiteral(".mjs"),
      QStringLiteral(".cjs"),   QStringLiteral(".ts"),
      QStringLiteral(".tsx"),   QStringLiteral(".qml"),
      QStringLiteral(".sh"),    QStringLiteral(".bash"),
      QStringLiteral(".zsh"),   QStringLiteral(".fish"),
      QStringLiteral(".ps1"),   QStringLiteral(".css"),
      QStringLiteral(".scss"),  QStringLiteral(".sass"),
      QStringLiteral(".less"),  QStringLiteral(".sql"),
      QStringLiteral(".cmake"), QStringLiteral(".dart"),
      QStringLiteral(".ex"),    QStringLiteral(".exs"),
      QStringLiteral(".erl"),   QStringLiteral(".hrl"),
      QStringLiteral(".clj"),   QStringLiteral(".cljs"),
      QStringLiteral(".scala"), QStringLiteral(".r"),
      QStringLiteral(".jl"),    QStringLiteral(".vim"),
      QStringLiteral(".asm"),   QStringLiteral(".s"),
      QStringLiteral(".v"),     QStringLiteral(".sv"),
      QStringLiteral(".vhd"),   QStringLiteral(".vhdl"),
  };
  const QStringList documents = {
      QStringLiteral(".pdf"),  QStringLiteral(".odt"),  QStringLiteral(".ods"),
      QStringLiteral(".odp"),  QStringLiteral(".docx"), QStringLiteral(".xlsx"),
      QStringLiteral(".pptx"),
  };

  QStringList actualText;
  QStringList actualSource;
  QStringList actualDocuments;
  QStringList seen;
  for (const auto &type : types) {
    REQUIRE(type.extension.startsWith(u'.'));
    REQUIRE(type.extension == type.extension.toLower());
    REQUIRE(!type.mediaType.isEmpty());
    REQUIRE(!seen.contains(type.extension));
    seen.append(type.extension);
    if (type.family == DocumentSourceFamily::TextAndMarkup)
      actualText.append(type.extension);
    else if (type.family == DocumentSourceFamily::SourceCode)
      actualSource.append(type.extension);
    else
      actualDocuments.append(type.extension);
  }
  REQUIRE(actualText == text);
  REQUIRE(actualSource == source);
  REQUIRE(actualDocuments == documents);
  REQUIRE(types.constFirst().mediaType == QStringLiteral("text/plain"));
  REQUIRE(types.constLast().mediaType ==
          QStringLiteral("application/vnd.openxmlformats-officedocument."
                         "presentationml.presentation"));

  const auto unsupported =
      extract(QByteArrayLiteral("binary"), QStringLiteral("archive.zip"),
              documentPolicy());
  REQUIRE(unsupported.status == DocumentExtractionStatus::Skipped);
  REQUIRE(unsupported.skipped == DocumentExtractionSkipped::UnsupportedType);
}

void textAndMarkupFamilies() {
  const QVector<std::pair<QString, QByteArray>> cases = {
      {QStringLiteral("note.txt"), QByteArrayLiteral("plain needle")},
      {QStringLiteral("note.text"), QByteArrayLiteral("text needle")},
      {QStringLiteral("note.md"), QByteArrayLiteral("# markdown needle")},
      {QStringLiteral("note.markdown"),
       QByteArrayLiteral("**markdown needle**")},
      {QStringLiteral("table.csv"), QByteArrayLiteral("a,b\nneedle,2")},
      {QStringLiteral("table.tsv"), QByteArrayLiteral("a\tb\nneedle\t2")},
      {QStringLiteral("record.json"),
       QByteArrayLiteral("{\"value\":\"json needle\"}")},
      {QStringLiteral("record.xml"),
       QByteArrayLiteral("<root><value>xml needle</value></root>")},
      {QStringLiteral("page.xhtml"),
       QByteArrayLiteral("<html><body><p>xhtml needle</p></body></html>")},
      {QStringLiteral("page.html"),
       QByteArrayLiteral("<!doctype html><p>html &amp; needle</p>"
                         "<script>hidden-script-secret</script>")},
      {QStringLiteral("page.htm"),
       QByteArrayLiteral("<div>htm needle</div><style>hidden-style</style>")},
  };
  for (const auto &[name, bytes] : cases) {
    const auto result = extract(bytes, name, textPolicy());
    REQUIRE(result.status == DocumentExtractionStatus::Complete);
    REQUIRE(result.text.contains(QStringLiteral("needle")));
    REQUIRE(!result.text.contains(QStringLiteral("hidden-script-secret")));
    REQUIRE(!result.text.contains(QStringLiteral("hidden-style")));
    REQUIRE(result.family == DocumentSourceFamily::TextAndMarkup);
  }

  const QByteArray utf16("\xff\xfeU\0T\0F\0 \0n\0e\0e\0d\0l\0e\0", 22);
  const auto decoded =
      extract(utf16, QStringLiteral("utf16.txt"), textPolicy());
  REQUIRE(decoded.status == DocumentExtractionStatus::Complete);
  REQUIRE(decoded.text == QStringLiteral("UTF needle"));

  const auto sourceDisabled = extract(QByteArrayLiteral("int main() {}"),
                                      QStringLiteral("main.cpp"), textPolicy());
  REQUIRE(sourceDisabled.status == DocumentExtractionStatus::Skipped);
  REQUIRE(sourceDisabled.skipped == DocumentExtractionSkipped::SourceDisabled);
}

void sourceCodeFamily() {
  QStringList sourceExtensions;
  for (const auto &type : documentExtractionTypesV1()) {
    if (type.family == DocumentSourceFamily::SourceCode)
      sourceExtensions.append(type.extension);
  }
  for (const auto &extension : sourceExtensions) {
    const auto result =
        extract(QByteArrayLiteral("source needle\n"),
                QStringLiteral("unit") + extension, sourcePolicy());
    REQUIRE(result.status == DocumentExtractionStatus::Complete);
    REQUIRE(result.text == QStringLiteral("source needle\n"));
    REQUIRE(result.family == DocumentSourceFamily::SourceCode);
  }
  const auto uppercase = extract(QByteArrayLiteral("uppercase needle"),
                                 QStringLiteral("unit.CPP"), sourcePolicy());
  REQUIRE(uppercase.status == DocumentExtractionStatus::Complete);
}

void pdfContentAndIndependentMetadata() {
  const auto pdf = makePdf();
  auto result = extract(pdf, QStringLiteral("document.pdf"), documentPolicy());
  REQUIRE(result.status == DocumentExtractionStatus::Complete);
  REQUIRE(result.family == DocumentSourceFamily::Pdf);
  REQUIRE(result.text.contains(QStringLiteral("PDF searchable body")));
  REQUIRE(result.metadata.title == QStringLiteral("PDF title"));
  REQUIRE(result.metadata.author == QStringLiteral("PDF author"));
  REQUIRE(result.metadata.subject == QStringLiteral("PDF subject"));
  REQUIRE(result.metadata.keywords == QStringLiteral("one; two"));

  DocumentExtractionPolicy metadataOnly;
  metadataOnly.includeDocumentMetadata = true;
  result = extract(pdf, QStringLiteral("document.pdf"), metadataOnly);
  REQUIRE(result.status == DocumentExtractionStatus::Complete);
  REQUIRE(result.text.isEmpty());
  REQUIRE(result.metadata.title == QStringLiteral("PDF title"));

  DocumentExtractionPolicy contentOnly;
  contentOnly.includeDocumentContents = true;
  result = extract(pdf, QStringLiteral("document.pdf"), contentOnly);
  REQUIRE(result.status == DocumentExtractionStatus::Complete);
  REQUIRE(result.text.contains(QStringLiteral("PDF searchable body")));
  REQUIRE(result.metadata == DocumentMetadata{});
}

void openDocumentTypesAndMetadata() {
  const QVector<std::pair<QString, QByteArray>> types = {
      {QStringLiteral("sample.odt"),
       QByteArrayLiteral("application/vnd.oasis.opendocument.text")},
      {QStringLiteral("sample.ods"),
       QByteArrayLiteral("application/vnd.oasis.opendocument.spreadsheet")},
      {QStringLiteral("sample.odp"),
       QByteArrayLiteral("application/vnd.oasis.opendocument.presentation")},
  };
  for (const auto &[name, mime] : types) {
    const auto archive = makeZip({
        {QByteArrayLiteral("mimetype"), mime},
        {QByteArrayLiteral("content.xml"), odfContent("ODF searchable body")},
        {QByteArrayLiteral("meta.xml"), odfMetadata()},
        {QByteArrayLiteral("Scripts/macro.bin"),
         QByteArrayLiteral("ignored ODF macro secret")},
        {QByteArrayLiteral("Object 1/content.xml"),
         odfContent("ignored embedded secret")},
    });
    const auto result = extract(archive, name, documentPolicy());
    REQUIRE(result.status == DocumentExtractionStatus::Complete);
    REQUIRE(result.family == DocumentSourceFamily::OpenDocument);
    REQUIRE(result.text.contains(QStringLiteral("ODF searchable body")));
    REQUIRE(!result.text.contains(QStringLiteral("ignored")));
    REQUIRE(result.metadata.title == QStringLiteral("ODF title"));
    REQUIRE(result.metadata.author == QStringLiteral("ODF author"));
    REQUIRE(result.metadata.subject == QStringLiteral("ODF subject"));
    REQUIRE(result.metadata.keywords == QStringLiteral("alpha; beta"));
  }

  DocumentExtractionPolicy metadataOnly;
  metadataOnly.includeDocumentMetadata = true;
  const auto archive = makeZip({
      {QByteArrayLiteral("mimetype"),
       QByteArrayLiteral("application/vnd.oasis.opendocument.text")},
      {QByteArrayLiteral("content.xml"), odfContent("must stay absent")},
      {QByteArrayLiteral("meta.xml"), odfMetadata()},
  });
  const auto metadata =
      extract(archive, QStringLiteral("sample.odt"), metadataOnly);
  REQUIRE(metadata.status == DocumentExtractionStatus::Complete);
  REQUIRE(metadata.text.isEmpty());
  REQUIRE(metadata.metadata.title == QStringLiteral("ODF title"));
}

void openXmlTypesAndIgnoredEmbeddedItems() {
  constexpr auto docxType =
      "application/vnd.openxmlformats-officedocument.wordprocessingml."
      "document.main+xml";
  constexpr auto xlsxType =
      "application/vnd.openxmlformats-officedocument.spreadsheetml."
      "sheet.main+xml";
  constexpr auto pptxType =
      "application/vnd.openxmlformats-officedocument.presentationml."
      "presentation.main+xml";
  const auto docx = makeZip({
      {QByteArrayLiteral("[Content_Types].xml"),
       contentTypes("/word/document.xml", docxType)},
      {QByteArrayLiteral("word/document.xml"),
       QByteArrayLiteral(
           "<w:document xmlns:w=\"http://schemas.openxmlformats.org/"
           "wordprocessingml/2006/main\"><w:body><w:p><w:r><w:t>DOCX "
           "searchable body</w:t></w:r></w:p></w:body></w:document>")},
      {QByteArrayLiteral("docProps/core.xml"), ooxmlMetadata()},
      {QByteArrayLiteral("word/vbaProject.bin"),
       QByteArrayLiteral("ignored macro secret")},
      {QByteArrayLiteral("word/embeddings/oleObject1.bin"),
       QByteArrayLiteral("ignored embedded secret")},
  });
  auto result = extract(docx, QStringLiteral("sample.docx"), documentPolicy());
  REQUIRE(result.status == DocumentExtractionStatus::Complete);
  REQUIRE(result.family == DocumentSourceFamily::OpenXml);
  REQUIRE(result.text.contains(QStringLiteral("DOCX searchable body")));
  REQUIRE(!result.text.contains(QStringLiteral("ignored")));
  REQUIRE(result.metadata.title == QStringLiteral("OOXML title"));
  REQUIRE(result.metadata.author == QStringLiteral("OOXML author"));
  REQUIRE(result.metadata.subject == QStringLiteral("OOXML subject"));
  REQUIRE(result.metadata.keywords == QStringLiteral("red; blue"));

  const auto xlsx = makeZip({
      {QByteArrayLiteral("[Content_Types].xml"),
       contentTypes("/xl/workbook.xml", xlsxType)},
      {QByteArrayLiteral("xl/workbook.xml"),
       QByteArrayLiteral("<workbook xmlns=\"http://schemas.openxmlformats.org/"
                         "spreadsheetml/2006/main\"/>")},
      {QByteArrayLiteral("xl/sharedStrings.xml"),
       QByteArrayLiteral(
           "<sst xmlns=\"http://schemas.openxmlformats.org/"
           "spreadsheetml/2006/main\"><si><t>XLSX searchable body</t></si>"
           "</sst>")},
  });
  result = extract(xlsx, QStringLiteral("sample.xlsx"), documentPolicy());
  REQUIRE(result.status == DocumentExtractionStatus::Complete);
  REQUIRE(result.text.contains(QStringLiteral("XLSX searchable body")));

  const auto pptx = makeZip({
      {QByteArrayLiteral("[Content_Types].xml"),
       contentTypes("/ppt/presentation.xml", pptxType)},
      {QByteArrayLiteral("ppt/presentation.xml"),
       QByteArrayLiteral(
           "<p:presentation xmlns:p=\"http://schemas.openxmlformats.org/"
           "presentationml/2006/main\"/>")},
      {QByteArrayLiteral("ppt/slides/slide1.xml"),
       QByteArrayLiteral(
           "<p:sld xmlns:p=\"http://schemas.openxmlformats.org/"
           "presentationml/2006/main\" "
           "xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/"
           "main\"><p:cSld><a:p><a:r><a:t>PPTX searchable body</a:t></a:r>"
           "</a:p></p:cSld></p:sld>")},
  });
  result = extract(pptx, QStringLiteral("sample.pptx"), documentPolicy());
  REQUIRE(result.status == DocumentExtractionStatus::Complete);
  REQUIRE(result.text.contains(QStringLiteral("PPTX searchable body")));

  DocumentExtractionPolicy metadataOnly;
  metadataOnly.includeDocumentMetadata = true;
  result = extract(docx, QStringLiteral("sample.docx"), metadataOnly);
  REQUIRE(result.status == DocumentExtractionStatus::Complete);
  REQUIRE(result.text.isEmpty());
  REQUIRE(result.metadata.title == QStringLiteral("OOXML title"));
}

void limitsCancellationAndDescriptorValidation() {
  REQUIRE(documentInputSizeLimitBytes(DocumentInputSizeLimit::MiB1) ==
          1ULL * 1'024ULL * 1'024ULL);
  REQUIRE(documentInputSizeLimitBytes(DocumentInputSizeLimit::MiB5) ==
          5ULL * 1'024ULL * 1'024ULL);
  REQUIRE(documentInputSizeLimitBytes(DocumentInputSizeLimit::MiB10) ==
          10ULL * 1'024ULL * 1'024ULL);
  REQUIRE(documentInputSizeLimitBytes(DocumentInputSizeLimit::MiB25) ==
          25ULL * 1'024ULL * 1'024ULL);
  REQUIRE(documentInputSizeLimitBytes(static_cast<DocumentInputSizeLimit>(2)) ==
          0);

  auto invalidPolicy = textPolicy();
  invalidPolicy.maximumInputSize = static_cast<DocumentInputSizeLimit>(2);
  auto result = extract(QByteArrayLiteral("data"), QStringLiteral("data.txt"),
                        invalidPolicy);
  REQUIRE(result.status == DocumentExtractionStatus::Failed);
  REQUIRE(result.error == DocumentExtractionError::InvalidPolicy);

  std::array<char, 64> path{};
  constexpr char pattern[] = "/tmp/hyprshelld-document-sparse-XXXXXX";
  std::copy_n(pattern, sizeof(pattern), path.begin());
  const UniqueFd sparse(::mkstemp(path.data()));
  REQUIRE(sparse.get() >= 0);
  REQUIRE(::unlink(path.data()) == 0);
  constexpr quint64 tooLarge = 1ULL * 1'024ULL * 1'024ULL + 1;
  REQUIRE(::ftruncate(sparse.get(), static_cast<off_t>(tooLarge)) == 0);
  auto oneMiBPolicy = textPolicy();
  oneMiBPolicy.maximumInputSize = DocumentInputSizeLimit::MiB1;
  result = extractDocumentFromFileDescriptor(sparse.get(), u"large.txt",
                                             tooLarge, oneMiBPolicy);
  REQUIRE(result.status == DocumentExtractionStatus::Skipped);
  REQUIRE(result.skipped == DocumentExtractionSkipped::SizeLimitExceeded);
  REQUIRE(result.bytesRead == 0);

  result = extractDocumentFromFileDescriptor(sparse.get(), u"large.txt", 7,
                                             textPolicy());
  REQUIRE(result.status == DocumentExtractionStatus::Failed);
  REQUIRE(result.error == DocumentExtractionError::SizeMismatch);

  int pipeDescriptors[2] = {-1, -1};
  REQUIRE(::pipe2(pipeDescriptors, O_CLOEXEC) == 0);
  const UniqueFd pipeRead(pipeDescriptors[0]);
  const UniqueFd pipeWrite(pipeDescriptors[1]);
  result = extractDocumentFromFileDescriptor(pipeRead.get(), u"pipe.txt", 0,
                                             textPolicy());
  REQUIRE(result.status == DocumentExtractionStatus::Failed);
  REQUIRE(result.error == DocumentExtractionError::NotRegularFile);

  QByteArray longText(maximumExtractedTextCodeUnits + 128, 'x');
  result = extract(longText, QStringLiteral("long.txt"), textPolicy());
  REQUIRE(result.status == DocumentExtractionStatus::CompleteWithTruncation);
  REQUIRE(result.textTruncated);
  REQUIRE(result.text.size() == maximumExtractedTextCodeUnits);

  std::stop_source stop;
  stop.request_stop();
  result =
      extract(QByteArrayLiteral("cancelled text"),
              QStringLiteral("cancelled.txt"), textPolicy(), stop.get_token());
  REQUIRE(result.status == DocumentExtractionStatus::Cancelled);
  REQUIRE(result.error == DocumentExtractionError::Cancelled);
  REQUIRE(result.text.isEmpty());
}

void malformedInputsAndArchiveBombs() {
  auto result = extract(QByteArray("\xc3\x28", 2),
                        QStringLiteral("invalid.txt"), textPolicy());
  REQUIRE(result.status == DocumentExtractionStatus::Failed);
  REQUIRE(result.error == DocumentExtractionError::InvalidEncoding);

  result = extract(QByteArrayLiteral("<root><open></root>"),
                   QStringLiteral("invalid.xml"), textPolicy());
  REQUIRE(result.status == DocumentExtractionStatus::Failed);
  REQUIRE(result.error == DocumentExtractionError::MalformedTextMarkup);

  result = extract(QByteArrayLiteral("<!DOCTYPE root [<!ENTITY x 'expanded'>]>"
                                     "<root>&x;</root>"),
                   QStringLiteral("entities.xml"), textPolicy());
  REQUIRE(result.status == DocumentExtractionStatus::Failed);
  REQUIRE(result.error == DocumentExtractionError::MalformedTextMarkup);

  result = extract(QByteArrayLiteral("%PDF-1.7\nnot a pdf"),
                   QStringLiteral("invalid.pdf"), documentPolicy());
  REQUIRE(result.status == DocumentExtractionStatus::Failed);
  REQUIRE(result.error == DocumentExtractionError::MalformedPdf);

  result = extract(QByteArrayLiteral("PK\x03\x04 broken"),
                   QStringLiteral("invalid.odt"), documentPolicy());
  REQUIRE(result.status == DocumentExtractionStatus::Failed);
  REQUIRE(result.error == DocumentExtractionError::MalformedZip);

  const auto malformedXml = makeZip({
      {QByteArrayLiteral("mimetype"),
       QByteArrayLiteral("application/vnd.oasis.opendocument.text")},
      {QByteArrayLiteral("content.xml"),
       QByteArrayLiteral("<office:document-content><broken></office:"
                         "document-content>")},
  });
  result =
      extract(malformedXml, QStringLiteral("invalid.odt"), documentPolicy());
  REQUIRE(result.status == DocumentExtractionStatus::Failed);
  REQUIRE(result.error == DocumentExtractionError::MalformedXml);

  const auto wrongType = makeZip({
      {QByteArrayLiteral("mimetype"),
       QByteArrayLiteral("application/vnd.oasis.opendocument.spreadsheet")},
      {QByteArrayLiteral("content.xml"), odfContent("wrong type")},
  });
  result = extract(wrongType, QStringLiteral("wrong.odt"), documentPolicy());
  REQUIRE(result.status == DocumentExtractionStatus::Failed);
  REQUIRE(result.error == DocumentExtractionError::InvalidDocumentType);

  const QByteArray expandedBomb(maximumDocumentArchiveEntryBytes + 1, 'A');
  const auto bomb = makeZip({
      {QByteArrayLiteral("mimetype"),
       QByteArrayLiteral("application/vnd.oasis.opendocument.text")},
      {QByteArrayLiteral("content.xml"), expandedBomb},
  });
  REQUIRE(bomb.size() < 5 * 1'024 * 1'024);
  result = extract(bomb, QStringLiteral("bomb.odt"), documentPolicy());
  REQUIRE(result.status == DocumentExtractionStatus::Failed);
  REQUIRE(result.error == DocumentExtractionError::ResourceLimitExceeded);
}

void metadataOutputIsBounded() {
  constexpr auto docxType =
      "application/vnd.openxmlformats-officedocument.wordprocessingml."
      "document.main+xml";
  const QByteArray hugeTitle(maximumDocumentMetadataFieldCodeUnits + 200, 't');
  const auto metadata =
      QByteArrayLiteral(
          "<cp:coreProperties xmlns:cp=\"http://schemas.openxmlformats.org/"
          "package/2006/metadata/core-properties\" "
          "xmlns:dc=\"http://purl.org/dc/elements/1.1/\"><dc:title>") +
      hugeTitle + QByteArrayLiteral("</dc:title></cp:coreProperties>");
  const auto archive = makeZip({
      {QByteArrayLiteral("[Content_Types].xml"),
       contentTypes("/word/document.xml", docxType)},
      {QByteArrayLiteral("docProps/core.xml"), metadata},
  });
  DocumentExtractionPolicy metadataOnly;
  metadataOnly.includeDocumentMetadata = true;
  const auto result =
      extract(archive, QStringLiteral("metadata.docx"), metadataOnly);
  REQUIRE(result.status == DocumentExtractionStatus::CompleteWithTruncation);
  REQUIRE(result.metadataTruncated);
  REQUIRE(result.metadata.title.size() ==
          maximumDocumentMetadataFieldCodeUnits);
  REQUIRE(result.text.isEmpty());
}

void deterministicTimeBudgetStatus() {
  const auto expired = ExtractionDeadline(ExtractionDeadline::Clock::now());
  const auto result =
      extract(QByteArrayLiteral("deadline-private-value"),
              QStringLiteral("deadline.txt"), textPolicy(), {}, expired);
  REQUIRE(result.status == DocumentExtractionStatus::TimeBudgetExceeded);
  REQUIRE(result.error == DocumentExtractionError::TimeBudgetExceeded);
  REQUIRE(result.text.isEmpty());
  REQUIRE(result.metadata == DocumentMetadata{});
}

} // namespace

int main(int argc, char **argv) {
  QCoreApplication application(argc, argv);
  const std::vector<std::pair<const char *, std::function<void()>>> tests = {
      {"default-off-and-descriptor-only-api", defaultOffAndDescriptorOnlyApi},
      {"exact-versioned-allowlist", exactVersionedAllowlist},
      {"text-and-markup-families", textAndMarkupFamilies},
      {"source-code-family", sourceCodeFamily},
      {"pdf-content-and-independent-metadata",
       pdfContentAndIndependentMetadata},
      {"open-document-types-and-metadata", openDocumentTypesAndMetadata},
      {"open-xml-types-and-ignored-embedded-items",
       openXmlTypesAndIgnoredEmbeddedItems},
      {"limits-cancellation-and-descriptor-validation",
       limitsCancellationAndDescriptorValidation},
      {"malformed-inputs-and-archive-bombs", malformedInputsAndArchiveBombs},
      {"metadata-output-is-bounded", metadataOutputIsBounded},
      {"deterministic-time-budget-status", deterministicTimeBudgetStatus},
  };

  for (const auto &[name, test] : tests) {
    try {
      test();
      std::cout << "PASS " << name << '\n';
    } catch (const std::exception &error) {
      std::cerr << "FAIL " << name << ": " << error.what() << '\n';
      return 1;
    }
  }
  return 0;
}
