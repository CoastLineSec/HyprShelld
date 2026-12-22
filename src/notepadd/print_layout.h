#pragma once

#include <QByteArray>
#include <QColor>
#include <QList>
#include <QPageLayout>
#include <QString>

#include <atomic>

namespace HyprShelld::PrintLayout {

inline constexpr int maxPages = 1000;
inline constexpr int maxBytes = 64 * 1024 * 1024;

struct InkRange {
    int start, end;
    QRgb color;
};

struct Request {
    QString text, family, header, footer;
    QString markdownHtml;
    int size = 16, spacing = 100, tabWidth = 4, firstLine = 1;
    bool code = false, lineNumbers = false, pageNumbers = true;
    QPageLayout page;
    QList<InkRange> syntax;
};

void captureSyntax(Request &request, QObject *source, int offset);
[[nodiscard]] QByteArray render(const Request &request, const std::atomic_bool &cancel, QString &error);

} // namespace HyprShelld::PrintLayout
