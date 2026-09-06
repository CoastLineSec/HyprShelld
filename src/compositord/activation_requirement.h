#pragma once

#include "hyprland/catalog.h"
#include "hyprland/desired_state.h"

#include <QString>

namespace HyprShelld::Compositor {

enum class ActivationRequirement {
    None,
    Reload,
    Restart,
    Session,
};

[[nodiscard]] QString activationRequirementName(ActivationRequirement value);

[[nodiscard]] ActivationRequirement activationRequirementForDesiredState(
    const Hyprland::DesiredState &state,
    const Hyprland::Catalog &catalog
);

// A null baseline is reserved for positively proven first adoption. Missing,
// corrupt, or otherwise unprovable applied state must not use that shortcut.
[[nodiscard]] ActivationRequirement activationRequirementForDelta(
    const Hyprland::DesiredState *before,
    const Hyprland::DesiredState &after,
    const Hyprland::Catalog &catalog
);

// A runtime candidate for an already managed session. Preserve Desired's
// revision and metadata, but retain the known session values for changes
// whose activation requires another sign-in. This never modifies either input.
// Callers must validate the resulting complete snapshot before activation.
[[nodiscard]] Hyprland::DesiredState reloadableDesiredState(
    const Hyprland::DesiredState &baseline,
    const Hyprland::DesiredState &desired,
    const Hyprland::Catalog &catalog
);

} // namespace HyprShelld::Compositor
