# Change a shortcut

[User guide](../index.md) · [Shortcuts](../keyboard-shortcuts.md)

Open **Settings → Input & devices → Shortcuts & Submaps → Shortcuts**.
Start with **Changed** to see your overrides, disabled defaults and new
shortcuts. Clear the search and select **All** to reorder custom bindings.

## Give the compact Search bar its own key

1. Check that Alt+Space is free, including in your [own Lua](../custom-lua.md).
2. Choose **Add Shortcut**. Replace the suggested combination with **Alt**
   and key `space`. Leave the submap at **Global**.
3. Enter `Open Search bar` as the description. Choose **Hyprland action →
   Global** and enter `{"name":"hyprshelld:search-bar"}`.
4. Click **Apply Arguments**, then **Done**. Typing alone leaves the old
   arguments in place. Switching actions clears them.
5. Choose **Save Shortcuts**. Once you see **Saved for next sign-in**, sign
   out and back in. The shell must be running to open Search.

To follow your preferred Search interface, choose **HyprShelld action →
Launcher**. For a Hyprland action with no parameters, apply `{}`.

## Choose a key

Type a key name such as `Return`, `comma`, `F13` or `k`. A physical keycode
such as `code:38` keeps its position across keyboard layouts. For a pointer,
try `mouse:272` or a wheel direction like `mouse_up`. Use `catchall` only
in a [submap](submaps.md).

## Add volume keys

Choose **HyprShelld action** and add a shortcut for each key you want.

| Key | Action |
| --- | --- |
| `XF86AudioRaiseVolume` | Media Volume Up |
| `XF86AudioLowerVolume` | Media Volume Down |
| `XF86AudioMute` | Media Toggle Mute |

Each step adjusts the default output by five percentage points without
changing mute. The default ceiling is 100%. Change it per output in **Audio**.
These keys work while unlocked. A separate Play key can use **Hyprland
action → Global → Play**.

## Undo or troubleshoot

- Choose **Disable Default** to suppress a binding or **Reset to Default**
  to restore its original key and action. Use **Remove Shortcut** for a
  custom row. Save afterward.
- If a chord conflicts, check disabled entries in the same submap too.
  Disable unavailable actions or choose supported replacements. For arbitrary
  commands use [custom Lua](../custom-lua.md).
- **Discard** reverts the entire shortcuts and submaps draft. If someone
  else saved changes, **Load Current** replaces your draft with those changes.
- If staging fails, use **Retry apply** after saving or discarding edits.
  [Recovery](../displays.md#status-and-recovery-messages) can affect all
  managed Hyprland settings.
