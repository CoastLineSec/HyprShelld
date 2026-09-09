#pragma once

namespace HyprShelld {
// These rules are emitted only by the managed Lua renderer. They do not
// authorize adoption/reload of an unmanaged compositor configuration.
inline constexpr auto wallpaperTransitionLayerRules =
    "-- HyprShelld wallpaper presentation policy v1\n"
    "hl.layer_rule({ name = \"hyprshelld-wallpaper-presentation\", match = { namespace = \"hyprshelld:wallpaper-transition\" }, no_anim = true, order = 100 })\n"
    "hl.layer_rule({ name = \"hyprshelld-wallpaper-underlay\", match = { namespace = \"hyprpaper\" }, no_anim = true })\n";
inline constexpr auto wallpaperPresentationService = "org.hyprshelld.WallpaperPresentation1";
inline constexpr auto wallpaperPresentationPath = "/org/hyprshelld/WallpaperPresentation1";
inline constexpr auto wallpaperCoordinatorService = "org.hyprshelld.Coordinator1";
inline constexpr auto wallpaperCoordinatorPath = "/org/hyprshelld/Coordinator1/Wallpaper";
inline constexpr auto wallpaperInterface = "org.hyprshelld.Wallpaper1";
}
