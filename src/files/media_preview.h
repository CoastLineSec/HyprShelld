#pragma once

#include <QString>

class QQmlEngine;

namespace HyprShelld {

class MediaPreview {
public:
    static void install(QQmlEngine *engine);
    static QString text(const QString &path);
};

} // namespace HyprShelld
