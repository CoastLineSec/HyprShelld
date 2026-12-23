# Save, reset and recover preferences

[User guide](../index.md) · [Settings](../settings.md)

Use **System → Desktop services** to check whether the service behind a control is running. Clicking the status at the bottom of the sidebar opens the same view.

## What changes immediately?

| Kind of change | What to expect |
| --- | --- |
| Bar placement, height and workspace-switcher preferences | Placement saves when selected. Releasing the height slider saves its value. Workspace preferences save automatically. |
| Time formatting and **Show seconds** | Saved automatically from the same Time page. Each Reset affects only its named preferences. |
| Preferences with a **Save** action | Remain a local draft until that action succeeds. A preview is not a save. |
| Managed compositor **Save & apply** | Saves the draft, then attempts to activate reloadable changes and prepare other changes for next sign-in. |
| **Save Category**, **Save Shortcuts**, and **Save permissions** | Also attempt apply after saving. A failed apply keeps the saved choices available for retry. |
| **Test changes** in Displays | Tests the layout for 15 seconds. Choose **Keep changes**, or **Revert now**. An unconfirmed test rolls back. |

A successful save and a successful activation are different results. Read the
status to see what changed.

- **Verified reload** means the reloadable configuration was checked in the
  current session.
- **Staged** means some settings have been prepared for the next normal
  sign-in.
- **Observed at startup** means the staged configuration was seen at startup.
  It is not a fresh verification of every physical behavior.

HyprShelld does not sign you out or restart Hyprland automatically. Later
changes can replace a staged configuration. Display tests wait until the
complete baseline is current. See [Displays](../displays.md).

## Resolve a conflict

If another window saved a newer value, compare it with your draft before choosing **Load current settings**. That button replaces the draft. If the editor offers to retain your edits, review the differences before saving.

**Discard draft** or **Discard changes** returns the page to its saved values. Each **Reset** names the group it affects. On compositor pages, reset prepares a draft. Immediate controls such as bar height also save their reset immediately.

## When a control is dimmed

1. Check for an off switch on the parent card. Re-enable a disabled built-in feature under **Apps & accounts → Components**.
2. If window borders or spacing follow the bar, use **Appearance → Borders & spacing** to edit the shared values.
3. Read any validation message, then check **Desktop services**. Select the affected service to start or restart it. Leave service-owned files intact.

## If a reload fails

Choose **Retry apply** to retry the saved configuration. **Restore last working configuration** can replace pending changes across multiple compositor pages. It keeps HyprShelld in control of Hyprland. Read [configuration recovery](../troubleshooting.md) before confirming.

## Open a page from a shortcut

```sh
hyprshelld-settings --route settings.searchd
hyprshelld-settings --route settings.appearance.colors --anchor colors
hyprshelld-settings --route settings.wallpaper
hyprshelld-settings --route settings.frame
hyprshelld-settings --route settings.audio
hyprshelld-settings --route settings.bluetooth
hyprshelld-settings --route settings.authentication
hyprshelld-settings --route settings.screen-sharing
hyprshelld-settings --route settings.power
hyprshelld-settings --route settings.notifications
hyprshelld-settings --route settings.time
hyprshelld-settings --route settings.online-accounts
hyprshelld-settings --route settings.lock-login
```
