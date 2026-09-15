#pragma once

#include "lock_login/lock_request.h"
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {

class LockClient final : public LockRequest {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
public:
    explicit LockClient(QObject *parent = nullptr)
        : LockRequest(QDBusConnection::sessionBus(), parent) {}
};

} // namespace HyprShelld
