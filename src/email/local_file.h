#pragma once

#include <QByteArray>
#include <QUrl>

namespace HyprShelld {

struct LocalMailFile {
    QByteArray bytes;
    QString error;
};

[[nodiscard]] LocalMailFile readLocalMailFile(const QUrl &url, qint64 limit, const QString &tooLarge);

} // namespace HyprShelld
