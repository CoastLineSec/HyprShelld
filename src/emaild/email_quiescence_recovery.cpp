#include "email_quiescence_recovery.h"

namespace HyprShelld::Emaild {

QuiescenceRecoveryAction decideQuiescenceRecovery(
    const EmailStorageSnapshot &snapshot,
    const ComponentAuthorityProjection &authority,
    const bool watchdogExpired) {
  if (!authority.available)
    return QuiescenceRecoveryAction::FailClosed;
  if (!snapshot.quiesced)
    return authority.enabled ? QuiescenceRecoveryAction::Operate
                             : QuiescenceRecoveryAction::ExitDisabled;
  if (!authority.enabled) {
    return authority.revision >= snapshot.quiesceGeneration
               ? QuiescenceRecoveryAction::ExitDisabled
               : QuiescenceRecoveryAction::ServeQuiesced;
  }
  if (authority.revision >= snapshot.quiesceGeneration || watchdogExpired)
    return QuiescenceRecoveryAction::ResumeAndOperate;
  return QuiescenceRecoveryAction::ServeQuiesced;
}

} // namespace HyprShelld::Emaild
