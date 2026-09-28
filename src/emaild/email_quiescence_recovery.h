#pragma once

#include "email_storage.h"

#include <QtTypes>

namespace HyprShelld::Emaild {

struct ComponentAuthorityProjection final {
  bool available = false;
  bool enabled = false;
  quint64 revision = 0;
};

enum class QuiescenceRecoveryAction {
  Operate,
  ResumeAndOperate,
  ServeQuiesced,
  ExitDisabled,
  FailClosed,
};

[[nodiscard]] QuiescenceRecoveryAction decideQuiescenceRecovery(
    const EmailStorageSnapshot &snapshot,
    const ComponentAuthorityProjection &authority,
    bool watchdogExpired = false);

} // namespace HyprShelld::Emaild
