# Troubleshoot a display schedule

[User guide](../index.md) · [Schedules](../appearance-automation.md)

## Location failures

**Finding your location…** means a request is underway. If the request fails,
try these steps.

1. Check that the optional Arch `geoclue` package and your location provider
   are available, and allow access if your desktop asks for permission.
2. Choose **Retry location** in the affected card. This can ask for permission
   again. A request already underway is not duplicated.
3. Use manual coordinates or fixed times if you do not want system location.

Permission denial or a request stopped by the location service does not cause
repeated authorization prompts. Other failures use a bounded four-attempt
retry sequence. An explicit retry does not change saved schedules and updates
both schedules currently using GeoClue. It does not copy a result into the
manual fields.

Without a usable automatic Night Light schedule, the filter is not applied.
Its saved temperatures and enabled choice remain available for repair. Mode
switching reports its own schedule status separately from a filter failure.

<a id="runtime-ownership-and-upstream-boundary"></a>

## Avoid conflicts with another Night Light app

HyprShelld starts `hyprsunset` only when the filter needs to run and no other
process with that name is running for the same user. An existing owner produces
**Managed by another hyprsunset session**. HyprShelld does not take it over,
stop it or change its temperature. Stop the other owner using whatever started
it before asking HyprShelld to manage the filter.

If you deliberately want HyprShelld to replace an enabled standalone systemd
user service, check its status first.

```sh
systemctl --user status hyprsunset.service
```

Disable this service only if you intend to stop this instance.

```sh
systemctl --user disable --now hyprsunset.service
```

This command does not stop a copy launched by another shell or a compositor
startup command. Remove its startup action through the owning configuration
instead of killing unrelated processes.

Disabling Night Light requests a neutral display transform and stops only the
process HyprShelld started. HyprShelld calculates its own schedules and does
not replace `~/.config/hypr/hyprsunset.conf`. Failed temperature application is
reported separately from mode scheduling. It does not rewrite your saved choices.

Night Light belongs to the shell configuration service. Closing Settings
leaves that service running. Stopping the shell also stops its Night Light
worker. Starting the shell again resumes previously enabled schedules. To
keep Night Light off across shell starts, turn it off in Settings. See [Managing HyprShelld](../managing.md).

## Required software

The current package targets `hyprsunset` 0.4.0 with Hyprland 0.57.2. It requires
`hyprsunset`, `hyprctl` from the `hyprland` package, and `pgrep` from `procps-ng`
to check for an existing owner. An incompatible or unavailable executable can
still produce a runtime error even if Settings opens.

`geoclue` is optional. Manual coordinates and fixed times work without it.
Missing `hyprsunset` disables Night Light controls, while independent custom
appearance scheduling remains available. See [Installation](../installation.md)
for version requirements.
