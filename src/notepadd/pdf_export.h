#pragma once

#include <QByteArray>
#include <QList>
#include <QUrl>

#include <memory>

namespace HyprShelld::PdfExport {

struct Destination;

struct Target {
    QUrl url;
    bool exists = false;
    std::shared_ptr<const Destination> destination;
};

[[nodiscard]] Target inspect(const QUrl &file, const QList<QUrl> &sources, QString &error);
[[nodiscard]] bool save(const Target &target, const QByteArray &pdf, bool overwrite, QString &error);

} // namespace HyprShelld::PdfExport
