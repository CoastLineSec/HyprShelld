# Preview, save or recover window effects

[User guide](../index.md) · [Appearance](../appearance.md)

## Understand the preview

The pinned **Window preview** is illustrative and never changes live windows.
Watch the Dwindle preview split a full-width tile into two before one closes. Use **Pause motion** / **Play motion**. Disabling
**Animations** leaves a stable image.

The illustration compares basic borders, corners, blur/shadow switches,
focused/unfocused opacity and inactive dimming. During opening, the original
tile moves toward inactive opacity and gains the chosen dimming overlay. The
new tile uses active opacity. The single-window state has no inactive overlay.

It does not evaluate Window Rules or reproduce custom curves, animation speeds,
styles/order, corner power, precise shadow geometry or inner glow. Blur tuning,
X-ray, menus/input methods, true fullscreen, modal/special-workspace and
Dim-around contexts are not simulated either. Its accessible text reports
detailed values—or an invalid draft—without claiming to render them. Use a real
window after saving to judge the result. The four-layout demonstration is on
[Windows & Layout](../windows-layout.md).

## Draft, save, and apply

**Visuals** and **Animations** share one draft. Navigation between tabs or
Settings pages preserves it. It is not saved automatically.

| Action | Result |
| --- | --- |
| Discard draft | Restore the current loaded baseline without writing |
| Reset to defaults | Prepare defaults for direct visual controls, retain synchronized geometry, restore the saved curve collection, and clear authored animation rules |
| Save & apply | Save the complete valid Appearance draft, apply reloadable settings, and stage any remaining configuration for the next normal sign-in |
| Load current settings | Explicitly discard a conflicted draft and load the newer saved configuration |

Save the draft to keep a reset. It does not reset shell
colors or scheduling, turn off synchronization, delete saved curves, or edit
`user-custom.lua`. Saving the default for an option removes its override.

Saving happens before activation. If Apply or staging fails, your choices may
be saved without being active or ready for the next sign-in. Check the outcome before continuing.
**Retry apply** retries the exact saved whole-compositor revision, including
one saved from another page, without saving an unsaved draft or creating a new
revision.

Successful reloadable changes can take effect now while startup/session-only
choices remain staged. Check the [status messages](saving.md) to see which changes took effect. HyprShelld does not restart the compositor or sign you out.

The sidebar marks a retained draft **Unsaved**. A newer compositor save changes
that to **Review**. Your draft remains separate from the newer configuration. Choose **Load current settings** only when ready to discard it.
Display tests, synchronization changes and other compositor operations can
temporarily lock editing or saving.

## Restore the last working configuration

**Restore last working configuration** opens a confirmation, with Cancel
available before any change. This restores the last verified
configuration for **all managed Hyprland pages** and can replace pending
Displays, Input, Windows & Layout, Workspaces and Rules choices too.

A confirmed recovery saves a new revision and applies it when safe. Cancellation
does nothing. An uncertain recovery response is not automatically retried.
Current shared border and spacing settings are reasserted if their respective
synchronization switches remain on.

Managed state normally lives in
`~/.local/state/hyprshelld/compositor/desired.json` and
`~/.local/state/hyprshelld/compositor/last-good.json`. XDG overrides may change the base
directory. Do not edit those files as a normal settings workflow. See
[Displays](../displays.md) for managed file locations and
[Troubleshooting](../troubleshooting.md) for recovery guidance.

## Troubleshooting

- **Controls are unavailable** Read the status at the top. Finish an active
  display test, resolve a draft conflict, or use **Refresh**. If the page reports
  an unavailable or incompatible settings catalog, do not force-write files.
  Use matching installed Settings and compositor-service versions. Other
  Settings pages may remain usable.
- **A saved effect is not visible** Check the Apply status, its parent switch,
  the relevant translucent/special/fullscreen context, and any Window/Layer
  Rules or custom Lua overrides.
- **The shell and windows differ** Check each synchronization group's status
  and whether an override is intentional. A shell save can succeed while
  compositor synchronization remains unavailable.
- **Save is unavailable** Finish every invalid numeric field, curve and rule
  on both tabs, repair an enabled glow range below 10, and resolve conflicts or
  an unsettled synchronization operation.
- **The preview does not reflect a detailed effect** It is an illustration.
  Check a live window after saving.

Continue with [Windows & Layout](../windows-layout.md),
[Window and Layer Rules](../rules.md), or the [user guide](../index.md).
