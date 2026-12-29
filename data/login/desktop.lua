-- HyprShelld starter configuration. Press Super+Space and search for Settings.
-- Choose Displays → Take control to switch to the managed configuration.
hl.monitor({output = "", mode = "preferred", position = "auto", scale = 1})
hl.config({misc = {disable_hyprland_logo = true, disable_splash_rendering = true}})

hl.bind("SUPER + space", hl.dsp.global("hyprshelld:launcher"), {description = "Open the application launcher"})
hl.bind("SUPER + q", hl.dsp.window.close(), {description = "Close the focused window"})
hl.bind("SUPER + f", hl.dsp.window.fullscreen({mode = "maximized", action = "toggle"}))
hl.bind("SUPER + SHIFT + f", hl.dsp.window.fullscreen({mode = "fullscreen", action = "toggle"}))
hl.bind("SUPER + SHIFT + t", hl.dsp.window.float({action = "toggle"}))
hl.bind("SUPER + mouse:272", hl.dsp.window.drag(), {mouse = true})
hl.bind("SUPER + mouse:273", hl.dsp.window.resize(), {mouse = true})

for _, key in ipairs({"Left", "Down", "Up", "Right"}) do
    local direction = key:lower()
    hl.bind("SUPER + " .. key, hl.dsp.focus({direction = direction}))
    hl.bind("SUPER + SHIFT + " .. key, hl.dsp.window.move({direction = direction}))
    hl.bind("SUPER + CTRL + SHIFT + " .. key, hl.dsp.window.move({monitor = direction}))
end

for i = 1, 9 do
    local workspace = tostring(i)
    hl.bind("SUPER + " .. workspace, hl.dsp.focus({workspace = workspace}))
    hl.bind("SUPER + SHIFT + " .. workspace, hl.dsp.window.move({workspace = workspace}))
end
