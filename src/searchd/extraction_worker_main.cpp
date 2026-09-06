#include "extraction_protocol.h"

#include <QCoreApplication>
#include <QFile>

#include <new>
#include <unistd.h>

using namespace HyprShelld::Searchd;
using namespace HyprShelld::Searchd::ExtractionProtocol;

int main(int argc, char **argv) {
  try {
    QCoreApplication application(argc, argv);
    if (argc != 1)
      return 1;
    QFile input;
    if (!input.open(STDIN_FILENO, QIODevice::ReadOnly))
      return 1;
    const auto request = input.read(maximumRequestBytes + 1);
    if (request.size() > maximumRequestBytes)
      return 1;
    QDataStream stream(request);
    stream.setVersion(QDataStream::Qt_6_0);
    quint32 requestVersion = 0;
    stream >> requestVersion;
    const auto kind = readEnum(stream, Kind::ExtendedAttributes);
    const auto basename = readText(stream, maximumDocumentBasenameUtf8Bytes);
    quint64 size = 0;
    stream >> size;
    if (requestVersion != version || stream.status() != QDataStream::Ok)
      return 1;
    QByteArray response;
    QDataStream output(&response, QIODevice::WriteOnly);
    output.setVersion(QDataStream::Qt_6_0);
    output << version;
    const auto deadline =
        ExtractionDeadline::after(filesystemExtractionTimeBudget);
    switch (kind) {
    case Kind::Document: {
      DocumentExtractionPolicy policy;
      quint8 limit = 0;
      stream >> policy.includeTextAndMarkupContents >>
          policy.includeSourceCodeContents >> policy.includeDocumentContents >>
          policy.includeDocumentMetadata >> limit;
      policy.maximumInputSize = static_cast<DocumentInputSizeLimit>(limit);
      if (stream.status() != QDataStream::Ok || !stream.atEnd())
        return 1;
      writeResult(output,
                  extractDocumentFromFileDescriptor(
                      inputDescriptor, basename, size, policy, {}, deadline));
      break;
    }
    case Kind::Media: {
      MediaMetadataExtractionPolicy policy;
      quint8 limit = 0;
      stream >> policy.includeDescriptiveMetadata >>
          policy.includeEmbeddedLocation >> limit;
      policy.maximumInputSize = static_cast<DocumentInputSizeLimit>(limit);
      if (stream.status() != QDataStream::Ok || !stream.atEnd())
        return 1;
      writeResult(output,
                  extractMediaMetadataFromFileDescriptor(
                      inputDescriptor, basename, size, policy, {}, deadline));
      break;
    }
    case Kind::ExtendedAttributes: {
      bool enabled = false;
      stream >> enabled;
      if (stream.status() != QDataStream::Ok || !stream.atEnd())
        return 1;
      writeResult(output, extractUserExtendedAttributesFromFileDescriptor(
                              inputDescriptor, enabled, {}, deadline));
      break;
    }
    }
    if (response.size() > maximumExtractionResponseBytes)
      return 77;
    QFile pipe;
    if (!pipe.open(STDOUT_FILENO, QIODevice::WriteOnly) ||
        pipe.write(response) != response.size() || !pipe.flush())
      return 1;
    return 0;
  } catch (const std::bad_alloc &) {
    return 77;
  } catch (...) {
    return 1;
  }
}
