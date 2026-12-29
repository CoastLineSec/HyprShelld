hl.monitor({output = "", mode = "preferred", position = "auto", scale = 1})
hl.config({
    misc = {disable_hyprland_logo = true, disable_splash_rendering = true, disable_watchdog_warning = true},
    animations = {enabled = false},
})
hl.on("hyprland.start", function()
    hl.exec_cmd("/usr/lib/hyprshelld/login-run-greeter")
end)
