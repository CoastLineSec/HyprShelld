-- Used only when the selected account has no ordinary Hyprland Lua entrypoint.
-- The fixed session launcher starts HyprShelld after compositor initialization.
hl.monitor({output = "", mode = "preferred", position = "auto", scale = 1})
hl.config({misc = {disable_hyprland_logo = true, disable_splash_rendering = true}})
