#pragma once

#include <QByteArray>
#include <QPageLayout>
#include <QStringList>

namespace HyprShelld::PrintQueue {

inline constexpr int maxCopies = 99;

[[nodiscard]] QStringList printers(QString &error);
[[nodiscard]] int submit(const QString &name, const QByteArray &pdf, const QPageLayout &page,
                         int copies, QString &error);

} // namespace HyprShelld::PrintQueue
