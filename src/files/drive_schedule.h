#pragma once

#include "application/sync_conditions.h"
#include <QString>
#include <atomic>

namespace HyprShelld::Drives {

bool scheduled();
bool setSchedule(bool value);
bool eligible(const SyncConditions &conditions);
void synchronize(const std::atomic_bool &stop);

} // namespace HyprShelld::Drives
