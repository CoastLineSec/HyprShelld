#pragma once

#include <sys/types.h>

struct _GAppLaunchContext;

namespace HyprShelld::Searchd {

void separateLaunchedApplication(pid_t pid);
void watchApplicationLaunches(_GAppLaunchContext *context);

} // namespace HyprShelld::Searchd
