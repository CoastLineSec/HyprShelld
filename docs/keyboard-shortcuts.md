# Shortcuts and submaps

[User guide](index.md) · [Configure Hyprland](hyprland.md)

Starting the shell leaves existing Lua bindings in place. It does not import shortcuts or redirect calls
to another desktop shell. The defaults and controls below apply to
[managed configurations](hyprland.md#compositor-compatibility).

Open **Hyprland → Shortcuts & Submaps → Explore category**, then **Open Guided
Page** to edit individual shortcuts and named keyboard modes. The category's
options control global binding behavior instead.

Shortcuts have a shipped default layer and a persistent user layer. Editing a
default keeps the original available for Reset. The page shows managed saved
settings and your draft, not a live capture of every binding in the session.

Before editing, HyprShelld must manage the Hyprland configuration. Review the
[Displays takeover explanation](displays.md) first if management is off; opening
this page does not take control automatically. Shortcut changes take effect at
the **next normal sign-in**, after saving and staging succeed. HyprShelld does
not sign you out or restart the compositor.

## Use the default shortcuts

The managed baseline contains 65 shortcuts. New managed profiles also start
with two editable brightness keys and five editable playback keys. `Super`
usually means the key with the Windows or system logo.

| Shortcut | Action |
| --- | --- |
| Super + Space | Open the preferred [Searchd interface](launcher.md) |
| Super + Q | Close the active window |
| Super + F | Toggle maximized mode |
| Super + Shift + F | Toggle fullscreen |
| Super + Shift + T | Toggle floating |
| Super + W | Toggle a window group |
| Super + arrow, or Super + H/J/K/L | Focus left/down/up/right |
| Super + Shift + arrow, or Super + Shift + H/J/K/L | Move the window in that direction |
| Super + 1–9 | Focus workspace 1–9 |
| Super + Shift + 1–9 | Move the window to workspace 1–9 |
| Super + left/right mouse button | Drag/resize the window |
| Super + Shift + P | Toggle display power |
| Brightness Up / Brightness Down | Brighten or dim the built-in panel |
| Play/Pause, Pause, Previous, Next, Stop | Control the [selected media player](bar.md#control-media-playback) |
| Super + Shift + E | Exit Hyprland; save your work first |

Search the list to inspect the remaining monitor-focus, monitor-move, and
incremental-resize shortcuts. Defaults apply only when the managed Lua
configuration is actually in use. Installing or starting the shell alongside
another shell does not attach these shortcuts to that shell's configuration.

The default map does not include terminal, volume, or screenshot
shortcuts. The compact Search bar has no separate shipped shortcut; you can
add one using the example below.

### Use the media keys

If you already have a managed profile, open **Shortcuts**, choose **Add media
keys**, review the additions and select **Save Shortcuts**. Sign in again
after staging succeeds. The button appears when there are shortcuts to add.
It skips existing assignments in your managed draft, including disabled and
remapped actions and common XKB keycodes. Check any hand-written bindings
separately. HyprShelld leaves those files alone.

| Keyboard key | Action | Global shortcut for a custom configuration |
| --- | --- | --- |
| `XF86AudioPlay` | Toggle play and pause | `hyprshelld:media-play-pause` |
| `XF86AudioPause` | Pause only | `hyprshelld:media-pause` |
| `XF86AudioPrev` | Previous track | `hyprshelld:media-previous` |
| `XF86AudioNext` | Next track | `hyprshelld:media-next` |
| `XF86AudioStop` | Stop playback | `hyprshelld:media-stop` |

For a separate **Play** key, edit a shortcut and choose **Hyprland action →
Global → Play** (`hyprshelld:media-play`). You can use the same preset menu
to assign any playback action to another key.

Each press controls the app selected in [Media Player](bar.md#control-media-playback),
even if you hide or disable the widget. With **Automatic**, pressing Play/Pause
again resumes the app you just paused if no other app is playing. The keys
do nothing while locked, when no player is available or when the player
doesn't support the action. They never start a new app.

### Use the display brightness keys

On an existing managed profile, open the **Shortcuts** tab, select **Add
brightness keys**, then **Save Shortcuts**. The button adds each available
direction and preserves existing assignments, including disabled or remapped
shortcuts. The new bindings take effect at the next normal sign-in.

`XF86MonBrightnessUp` and `XF86MonBrightnessDown` use the same panel as
**Settings → Displays & sound → Displays**. Each press requests about five
percentage points, or one hardware step on panels with few levels.
Brightness Down stops at the lowest nonzero level. The shortcuts work on the unlocked desktop, including with the
Power widget disabled.

If your laptop changes brightness itself, HyprShelld checks for a matching
hardware response before adjusting the panel. If a press consistently changes
the level twice on your laptop, disable the two shell shortcuts to leave the
keys to firmware. For a hand-written Hyprland configuration, the global
shortcut targets are `hyprshelld:brightness-up` and `hyprshelld:brightness-down`.

## Change or disable a shortcut

1. Open the **Shortcuts** tab. Use **Search shortcuts…** and the **All**,
   **Changed**, **Defaults**, or **Custom** filter to find a row.
2. Select the row. Change its modifiers and **Key**, choose a submap or keep
   **Global**, and give it a clear **Description**.
3. Choose **Hyprland action** and an action. If it needs arguments, enter a JSON
   object in the arguments box and select **Apply Arguments**. This updates the
   draft only; typing in the box without that button does not update the saved
   arguments. Selecting a different action clears the previous arguments.
4. Select **Done** to return to the list, then **Save Shortcuts**. Check the
   status before signing out.

Keys are typed names, not recorded key presses. Examples are `k`, `comma`,
`Return`, `Escape`, `F13`, `code:38`, and `mouse:272`. Wheel tokens include
`mouse_up`, `mouse_down`, `mouse_left`, and `mouse_right`. `catchall` is only
valid inside a submap. Modifier choices are Shift, Caps, Ctrl, Alt, Mod2, Mod3,
Super, and Mod5. Symbol-based shortcuts can follow the active keyboard layout
through [Input](input.md#keyboard); keycode shortcuts remain independent of
that choice.

There is no arbitrary command field. **HyprShelld action → Launcher** opens
Searchd using its configured default surface through the shell's existing
global shortcut. The **Global** action below lets you choose either surface
explicitly. The shell must be running to handle these shortcuts.

For output sound, select **HyprShelld action** and choose **Media Volume Up**,
**Media Volume Down** or **Media Toggle Mute**. You can use the keys
`XF86AudioRaiseVolume`, `XF86AudioLowerVolume` and `XF86AudioMute` if
your keyboard provides them. Check for existing bindings first. The default
map leaves these keys free. The corresponding **Global** targets are
`hyprshelld:volume-up`, `hyprshelld:volume-down` and `hyprshelld:toggle-mute`.

Volume keys change the default output by five percentage points. Adjusting
the level keeps mute in its current state. The default limit is 100%. You can
raise it separately for each output in [Audio settings](settings.md#customize-audio-devices).
The indicator shows levels above 100% in the warning color. If another mixer
raises volume above the chosen limit, Volume Up preserves the current level
and Volume Down returns it to the allowed range.

Volume and mute changes, including changes from other mixers, appear for
three seconds near the bottom of the focused display. The indicator lets
clicks through. It closes when you change displays, switch audio outputs or
lock the session. Desktop volume shortcuts are inactive while locked.

Default-application actions and HyprShelld actions without shortcut handlers
are marked **unavailable**. They cannot be
enabled and saved. You can preserve an existing disabled record, disable an
unavailable enabled record, or choose a supported action. This does not change
your saved shortcuts automatically.

### Defaults, overrides, and Reset

| Row label | What it means |
| --- | --- |
| Shipped default | No user override; the project default is used |
| User override | Your replacement for one shipped shortcut |
| Default disabled by user | Your saved choice suppresses that default |
| Custom shortcut | An additional shortcut you created |

Use **Disable Default** or the **Enabled** switch to suppress a default.
**Reset to Default** restores that one default in the draft, including its
chord, action, and enabled state. Save afterward. A custom row instead has
**Remove Shortcut**; it has no project default to restore. There is no
page-wide reset that silently removes all your shortcuts and submaps.

The **Changed** filter includes overrides, disabled defaults, and custom
shortcuts. **Defaults** includes default-derived rows even when changed or
disabled. Clear the search and use **All** before reordering custom rows;
filtered views do not offer reordering. Shipped defaults retain their project
order, and custom bindings are rendered after the remaining defaults.

### Add a Search bar shortcut

This example makes Alt + Space open the compact Search bar. Choose a different
chord if another application or your custom Lua already uses it.

1. Select **Add Shortcut**. Replace the automatically chosen placeholder chord
   with modifier **Alt** and key `space`; keep submap **Global**.
2. Set the description to `Open Search bar`.
3. Choose **Hyprland action → Global** and enter:

   ```json
   {"name": "hyprshelld:search-bar"}
   ```

4. Select **Apply Arguments**, **Done**, then **Save Shortcuts**.
5. Wait for the staged status, then use your next normal sign-in to activate
   the shortcut. Searchd's shell surface must be running when you use it.

Use `hyprshelld:launcher` to open the preferred interface, or
`hyprshelld:full-launcher` to always open the Full launcher. The separate
standalone picker entrypoint is described in
[Colors](colors.md#open-the-standalone-picker).

**Add Shortcut** creates an enabled draft with an unused function-key chord
and a default action. Review both before saving; the placeholder is not a
suggested final binding. For an action with no parameters, use `{}` and select
**Apply Arguments**.

## Binding behavior and device filters

Leave these advanced flags off unless the action needs them:

| Control | Effect |
| --- | --- |
| Repeat | Repeat while held |
| Locked | Allow the binding while the session is locked |
| On release | Trigger when the key is released |
| Non-consuming | Pass the event onward |
| Auto-consuming | Consume the event when handled |
| Transparent | Continue matching lower-priority bindings |
| Ignore modifiers | Permit additional held modifiers |
| Ignore inhibitor | Permit use when an application inhibits shortcuts |
| Long press | Trigger after a hold |
| Universal | Make the binding available in every submap |
| Click / Drag | Select mouse click or drag behavior |
| Input capture | Permit the binding during input capture |
| Mouse handling (0.57.2) | Mark the binding as a mouse action. Choose a button separately in the key field. |

**Mouse handling** cannot be combined with **Repeat**, **Locked** or
**On release**. On Hyprland 0.57.2, **DPMS** and **Force Idle** run half a
second after the shortcut triggers. DPMS controls all displays. Force Idle can
trigger a lock or sleep even if an application is keeping the session awake.

**Locked**, **Ignore inhibitor**, and **Input capture** intentionally cross
normal shortcut restrictions. They do not grant applications capture permission
or make an unsafe action appropriate for the lock screen.

Click and Drag are mutually exclusive and require On release. Repeat conflicts
with On release, Click, Drag, and Long press. The controls clear conflicting
flags for the common combinations; the complete collection is validated again
before saving.

Under **Input devices (optional)**, enter comma-separated exact device names
and choose **Only** or **Except**. On Hyprland 0.57.2 you can also enter a
tag shared by several keyboards or pointers in [device profiles](input.md#choose-per-device-overrides).
Leave the field empty to remove the filter.
The editor trims names and removes repeated entries; at most 64 names of up to
512 characters are accepted. Names are session selectors, not hardware serial
numbers; see [device diagnostics](input.md#session-device-diagnostics).

## Create a submap

A submap is a named keyboard mode, such as `resize`. Bindings assigned to that
mode are used while it is active. Plan an entry shortcut and an exit shortcut
before using it.

1. Open **Submaps → Add Submap**. Set **Submap name** to `resize`, leave it
   enabled, and keep **Reset target** set to **Stay in submap**.
2. Return to **Shortcuts** and create a binding with no modifiers, key
   `Escape`, submap `resize`, and description `Leave resize mode`.
3. Choose **Hyprland action → Submap**, enter `{"name":"reset"}`, and select
   **Apply Arguments**, then **Done**.
4. Add a global entry binding, for example Super + R if unused. Choose
   **Hyprland action → Submap**, enter `{"name":"resize"}`, and select
   **Apply Arguments**. Give it a description and select **Done**.
5. Add the actions you want inside `resize`, then select **Save Shortcuts**.
   Activate the saved result at the next normal sign-in.

An enabled submap must contain at least one enabled binding. Entry actions
cannot point to missing, disabled, or empty submaps. **Reset target** has three
choices:

- **Stay in submap** keeps the mode active until an explicit action changes it.
- **Global** returns to the ordinary shortcut map after an ordinary binding runs.
- A named submap switches to that mode after an ordinary binding runs.

Automatic reset does not override an action that has already changed maps;
reset targets cannot form a cycle. Keep an explicit **Submap** action with
`{"name":"reset"}` as an exit path, as in the Escape example. Previously saved
empty reset targets retain their behavior and appear as **Stay in submap**.

Renaming a submap updates its member bindings, other submaps' reset targets,
and the `name` argument of every **Hyprland action → Submap** entry/exit binding
in the draft. Other action arguments and shortcut ordering are preserved.
The name `reset` is reserved for the global map.

**Remove** is unavailable while a shortcut belongs to or enters the submap,
or another submap names it as a Reset target. Move or remove those bindings
and update those targets explicitly first. Disabled references also count.
Removing a submap never makes its shortcuts global or deletes them silently.
Disabling a submap likewise requires disabling or reassociating its enabled
member and entry bindings. All changes remain a draft until saved.

## Save, conflicts, and troubleshooting

**Save Shortcuts** saves the complete shortcuts-and-submaps draft, preserves
unrelated compositor settings, and attempts activation/staging. It does not
save a different page's unsaved draft. **Discard** returns to the saved
shortcuts and submaps. **Refresh** rereads state; if another save conflicts with
your draft, review it before selecting **Load Current**, which replaces the
draft with the newer saved version.

**Saved for next sign-in** means a Lua configuration has been prepared, not
merely that preferences were stored. The current keymap remains active until
sign-in. If staging fails after saving, the desired revision is still saved
but is not reported as staged. Use **Retry apply** in the Shortcuts status card
when offered. Save or discard your local draft first. This retries the complete
saved compositor revision, not only shortcuts, and does not save another draft.
An observed startup configuration is distinguished from a verified live reload.

| Problem | Check |
| --- | --- |
| Save is unavailable | Finish invalid fields, Apply Arguments, and review the page warning; a display test, another compositor operation, read-only state, or missing catalog can lock changes |
| Two shortcuts use one chord | Change or remove the duplicate in that submap; disabled rows can also retain a conflicting chord |
| Saving rejects an action | Check its exact argument names/types and submap targets; an action marked unavailable must remain disabled. HyprShelld Launcher and reviewed Hyprland actions are supported |
| A saved key does nothing | Confirm staging succeeded and you signed in afterward; check that the correct submap/device is active and the shell runs for Searchd actions |
| Behavior differs from Settings | Check application inhibition, keyboard layout, and later manual Lua bindings; Settings does not import other shells' configurations |

The collection supports up to 2,048 user-layer shortcut records and 256 submaps.
Descriptions contain 1–512 characters; submap names contain 1–256. The editor
rejects unknown actions, invalid key or mouse codes, duplicate identities and
chords, malformed arguments, and incompatible flags. A structurally valid
binding still needs the intended key, device, and action to work in Hyprland.

**Restore last working configuration**, available from **Shortcuts** when offered,
is labeled **Restore…** in narrow windows. It is a confirmed whole-compositor
operation, not a reset of this page. It may replace other pending managed
changes. Save or discard your local shortcut draft
first, then review the confirmation; **Cancel** makes no changes. Read
[recovery guidance](troubleshooting.md) first.

## Where your changes are stored

Your overrides, disabled defaults, custom shortcuts, and submaps live in
managed desired state. There is deliberately no manually edited
`keybinds-user.lua`. Generated `modules/70-keybinds.lua` combines the remaining
defaults and your user layer. Do not edit that generated file: a subsequent
generation replaces it.

The user-owned `user-custom.lua` loads last and survives ordinary Settings
saves. It is the manual escape hatch for commands or Lua outside the managed
editor, but those additions do not appear as editable rows and are not covered
by the page's conflict checks or Reset. Read the
[Custom Lua guide](custom-lua.md) before changing it.

For upstream binding syntax and concepts, see [Hyprland's Binds
guide](https://wiki.hypr.land/Configuring/Basics/Binds/) and select the matching
Hyprland version. That reference can describe actions outside the managed UI.

Return to [Settings](settings.md) or the [HyprShelld User Guide](index.md).
