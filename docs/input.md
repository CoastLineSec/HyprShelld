# Input

[User guide](index.md) · [Configure Hyprland](hyprland.md)

You can inspect connected devices before taking control. Persistent changes
require a [managed configuration](hyprland.md#compositor-compatibility).

Use **Input** to adjust typing, pointer movement, touchpads, touch screens,
tablets, cursor behavior, and touchpad gestures. Global settings and gestures
share one local draft until you select **Save & apply**. Global keyboard layouts
have their own **Save layouts** action. For one keyboard, use **Update draft**
and then **Save device settings** from the profile list.

| What you want to change | Where to go |
| --- | --- |
| Repeat speed, pointer sensitivity, tapping, cursor visibility | **Input → Global** |
| Inspect connected-device names and saved-profile matches | **Input → Devices**; read-only diagnostics |
| Add, edit, or remove one device's overrides | **Hyprland → Per-device Input → Open Device Profiles**, or **Manage device profiles** from diagnostics |
| Create touchpad actions | **Input → Gestures** |
| [Keyboard layouts, variants and switching shortcuts](#change-keyboard-layout-or-use-an-xkb-keymap) | **Input → Global → Keyboard layouts…** |
| [Select a connected keyboard or reopen an offline profile](#choose-a-keyboard) | **Input → Devices → Manage device profiles → Choose keyboard…** |
| [Layouts and shortcuts for one keyboard](#customize-one-keyboard) | **Manage device profiles → Choose keyboard… → select a keyboard → Keyboard layouts…** |
| Custom keymap file, physical tablet area, or other editable input options | **Hyprland → Input & Gestures → Explore category** |
| Change shortcut chords or keyboard modes | [Shortcuts and submaps](keyboard-shortcuts.md) |
| Tune workspace-swipe behavior | [Workspaces](workspaces.md) |

The guided Global page covers everyday controls; the Hyprland category exposes
the remaining scalar options for your Hyprland version. Device profiles
are a separate saved collection, not a fourth Global tab. A control's presence
does not prove that attached hardware supports it.

Input becomes editable only after HyprShelld manages the Hyprland entrypoint
and has a current trusted option catalog. If management has not started, open
**Displays**, review the takeover confirmation, and decide whether to allow it.
Input never starts takeover implicitly.

## Change a global setting

1. Open **Input → Global** and find the keyboard, mouse, touchpad, or other
   relevant card below.
2. Change the value. Disabled dependent controls retain their saved choices;
   for example, raw cursor movement temporarily disables acceleration controls.
3. Select **Save & apply** and read the status. Reloadable changes are applied
   now; any saved startup-only choices are prepared for the next normal sign-in.
4. Try the setting on your device. Input has no simulated hardware test or
   automatic Keep/Revert countdown. If the result is unsuitable, change it back
   and save again.

Use **Discard draft** to abandon edits, or **Reset to defaults** to prepare
the guided Global defaults **and remove all managed gestures**. Reset is not
saved until Save & apply. It does not clear saved per-device profiles or all
other Input-category options.

## Session device diagnostics

A keyboard whose name contains control or formatting characters is omitted
from device selection. HyprShelld cannot safely use that name as a profile
selector. The other keyboards remain available.

Open **Input → Devices** to inspect the latest checked query of the current
Hyprland session. The observation is a snapshot rather than a live
connection monitor. This tab uses **Observed** and **Not observed when last
checked** for that snapshot. Select **Refresh** to check again, or **Manage
device profiles** to [choose a keyboard](#choose-a-keyboard) and edit its settings.

Addressable devices are grouped as Keyboards, Pointing devices, Touch devices,
and Tablets. A keyboard can include its reported active keymap as diagnostic
text. That text is not proof that a saved keymap was applied. Switches, tablet
pads, and tablet tools that cannot be matched to saved settings appear only in
a count summary.

**Other saved device settings** preserves the exact saved order and identifies:

- **Not observed when last checked** for an addressable saved selector absent
  from the latest successful observation;
- **Connection unknown** when Hyprland cannot expose a matchable selector for
  that saved kind;
- **Saved kind differs** when the exact selector appears in another coarse
  device class; and
- **Connection status unavailable** when no current authenticated observation
  exists.

Hyprland device names are session-assigned diagnostic selectors, not stable
hardware identities. Identical devices can receive numbered names according
to which devices are attached and their connection order. HyprShelld therefore
does not guess, repair, or reassign a saved selector. This diagnostic tab has
no editing or Forget action; use **Manage device profiles** deliberately to
change the saved records.

Discovery and saved-record verification are independent. If live discovery
fails, saved records remain visible with connection status unavailable. If a
saved record is invalid, the live observation remains visible with its saved-
settings association unavailable. Neither condition hides the Global Input
values. The complete Global-and-Gestures draft remains preserved and marked
while Devices is open.

The enabled value shown for a saved record is desired configuration, not an
observation of the device's current enabled state. The device inventory is not
a device-support or capability test.

## Editable per-device profiles

Use **Hyprland → Per-device Input → Open Device Profiles**, or **Manage device
profiles** from Input's Devices tab. Profiles match exact device names, not
hardware serial numbers. Check the latest diagnostics before selecting a name,
especially when identical devices have been reconnected.

### Choose a keyboard

The list uses Hyprland’s keyboard names and categories. It can include
virtual keyboards and devices such as the power button. Check the name before
creating a profile, especially if several keyboards look alike.

1. Select **Choose keyboard…**. Settings asks Hyprland for the keyboards in
   your current session. Check **Last checked** and select **Refresh** after
   plugging in or unplugging a keyboard.
2. Under **Connected**, choose a keyboard with **Add profile**. Settings fills
   in its exact name and category. A new profile starts enabled and inherits
   global settings. The active keymap in the list is for reference only.
3. If a profile exists, **Edit** opens it with its current settings, even
   when the profile is disabled. Returning to an unsaved profile reopens the
   same draft. **Offline · Saved profiles** lists keyboards absent at the
   last successful check. You can edit them while they are unplugged.
4. Choose [keyboard layouts and shortcuts](#customize-one-keyboard) or adjust
   other overrides. Use **Back to devices → Save device settings** to save
   the draft. Changes apply at your next sign-in.

**Connected** and **Offline** reflect the last check. They do not indicate
whether a profile is enabled. If the check fails, the profile list shows
**Unknown** and keeps your saved settings. A device name already used by a
different type or affected by conflicting draft edits cannot be added again.
Review that profile in the device list before continuing.

### Enter a device name manually

1. Select **Add device**, or **Edit** on an existing row.
2. Enter **Hyprland device selector** using the device's exact session name.
   Replace the new row's `new-device-N` placeholder. Select **Device category**:
   Keyboard, Pointing device, Touchpad, Touch device, Drawing tablet, Tablet
   tool, Switch, or Other. The category is a label for the saved record, not
   hardware detection.
3. For a keyboard, you can [choose layouts and shortcuts visually](#customize-one-keyboard).
   For other changes, check **Override** beside the fields you want, then enter
   their values. Unchecked fields inherit the matching global choice or
   Hyprland default; a checked value is explicit even if it equals a default.
4. Select **Done** or **Back to devices**, review the ordered list, and choose
   **Save device settings**. Neither Done nor leaving the editor saves it.
5. Wait for successful staging before your next normal sign-in. There is no
   timed device test or automatic physical-input confirmation.

**Device record enabled** is not the same as excluding a profile. Turning it
off keeps the record and generates `enabled = false`, which can disable input
for matching devices where Hyprland supports that field. To stop overriding a
device and return to inheritance, use **Remove from draft** or **Remove** on the
list, then save. Do not disable your only usable keyboard or pointer.

The list supports **Move up**, **Move down**, and up to 256 records. Selectors
must be non-empty, at most 256 characters, and free of control or formatting
characters. Duplicate selectors are rejected, including spellings that differ
only by spaces versus hyphens. Record IDs are managed for you. Ordering is
saved exactly; Settings never silently retargets a profile.

**Reset to defaults** clears the entire device-profile draft, restoring
inheritance after saving and signing in again. **Discard draft** restores the
saved list instead. An unchecked override is removed from the draft: checking
it again starts with the editor's initial value, not the value just removed.

### Customize one keyboard

For example, you can keep the laptop keyboard on the global settings and
give an external keyboard a different layout order and switching shortcut.

1. Open **Input → Devices → Manage device profiles**. Use **Choose keyboard…**
   to [select the external keyboard](#choose-a-keyboard), then choose
   **Keyboard layouts…** in its editor.
2. Turn off **Use global layouts and variants** to customize the list. Use
   **Add layout** to search and preview a layout or variant. You can keep up
   to four. The first is primary. Moving a layout moves its variant with it.
3. To change just the shortcut, leave global layouts on. Turn off **Use
   global keyboard options** and choose **Switch layouts with**. **None**
   disables layout switching shortcuts on this keyboard, even when a global
   shortcut exists.
4. Choose **Update draft**, then **Back to devices → Save device settings**.
   The saved profile takes effect at your next sign-in. **Cancel** closes the
   layout editor without changing the profile draft.

The two checkboxes work independently. Turn either back on to follow future
global changes. Hyprland stores the shortcut and other key remaps together.
Choosing a local shortcut keeps the other remaps in a separate copy. Restoring
global options replaces that entire copy. Repeat timing, Num Lock and other
profile settings stay in place.

The [advanced fields](#choose-per-device-overrides) remain available under
**Keyboard and keymap**. An active custom keymap file or custom rules prevent
visual editing. If only the layout or variant was overridden manually, the
other still follows the global value until you edit the list.

### Choose per-device overrides

Hyprland 0.57.2 has 42 per-device fields. The 0.56 catalog supports 39.
Every override starts unchecked on
a new record. Values in the last column are the value inserted when checking
an absent override, **not a reading of the device or inherited global value**.

| Keyboard and keymap | Accepted value | Initial override |
| --- | --- | --- |
| Keymap file | XKB keymap path; empty uses XKB fields | Empty |
| Keyboard layout | XKB layout names, such as `us` or `us,de` | `us` |
| Keyboard variant | Variants aligned with the layout list | Empty |
| Keyboard options | XKB options, such as `caps:escape` | Empty |
| Keyboard rules / Keyboard model | XKB rules/model name | Empty |
| Repeat rate | 0–200 repeats/second | 25 |
| Repeat delay | 0–2000 milliseconds | 600 |
| Num Lock by default | On/off; Off does not clear an already active lock | Off |
| Resolve keybinds by symbol | Follow the active layout for symbol bindings | Off |

The six XKB text fields accept up to 256 characters per device. Saving a path
does not confirm the file exists or that the keymap compiles. A non-empty
keymap file takes precedence over the ordinary layout fields.

| Pointer, touchpad, and scrolling | Accepted value | Initial override |
| --- | --- | --- |
| Pointer sensitivity | −1 through 1 | 0 |
| Acceleration profile | Device default, Adaptive, Flat, or Custom curve on 0.57.2 | Device default |
| Scroll curve (0.57.2) | Scroll speeds for a custom acceleration profile | Empty |
| Device rotation | 0–359° clockwise | 0 |
| Natural scrolling | On/off | Off |
| Tap button map | Device default, Left · Right · Middle, Left · Middle · Right | Device default |
| Disable while typing | On/off | On |
| Clickfinger behavior | Finger-count physical clicking | Off |
| Middle-button emulation | Left + right together makes a middle click | Off |
| Tap to click / Tap and drag | Independent on/off choices | On |
| Drag lock | Off, On (timed), Sticky | Off |
| Left-handed buttons | Swap primary/secondary | Off |
| Scroll method | Device default, Two-finger, Edge, Hold button, No scrolling | Device default |
| Scroll button | Linux button code 0–300; 0 uses device default | 0 |
| Scroll-button lock | Keep button scrolling active | Off |
| Scroll factor | 0–100; the guided Global range is narrower | 1 |
| Reverse horizontal axis / Reverse vertical axis | Independent axis reversal | Off |
| Multi-finger drag | Off, Three fingers, Four fingers | Off |

With **Custom curve**, enter a positive step followed by 2–64 nonnegative
speeds, separated by single spaces. For example, `0.5 0 0.5 1` defines three
speeds with a step of 0.5. You can give **Scroll curve** its own values or
leave the override empty for flat scrolling.

| Touch and tablet mapping | Accepted value | Initial override |
| --- | --- | --- |
| Mapped display (0.57.2) | Connector such as `DP-1`, `current` for a tablet or `[[Auto]]` for a touchscreen | Empty |
| Input transform | −1, or transform codes 0–7 | Device default (−1) |
| Mapped-region position | Two finite coordinates in logical layout units | 0, 0 |
| Absolute region position | Interpret position as compositor coordinates | Off |
| Mapped-region size | Two finite logical dimensions | 0, 0 |
| Relative tablet input | Use deltas instead of absolute placement | Off |
| Active-area position / Active-area size | Two finite physical tablet dimensions, in millimeters | 0, 0 |

Mapped region chooses where pen motion lands on the desktop; active area
chooses which physical portion of the tablet is used. The per-device vector
editor accepts finite signed values without a slider grid; validation is not
proof that an unusual physical size is sensible. Code 7 is Flipped 270°.
An explicit −1 transform skips matrix assignment, rather than explicitly
applying the identity matrix. Use code 0 for Normal.

Leaving **Mapped display** explicitly empty maps across displays. Uncheck
**Override** to inherit the global choice. Use the Input & Gestures category
for tablet-tool eraser and pressure settings.

| Virtual input and compatibility | Accepted value | Initial override |
| --- | --- | --- |
| Device tags (0.57.2) | Comma-separated names such as `desk, editing` for [shortcut filters](keyboard-shortcuts.md) | Empty |
| Participate in keybinds | Allow this device to trigger bindings | On |
| Share virtual-keyboard states | Never, Always, Except input methods | Never |
| Release keys when closed | Release held keys when the virtual keyboard disconnects | Off |

**Multi-finger drag** selects the finger count, independently of **Drag lock**.
**Share virtual-keyboard states** combines pressed keys and modifiers with other
keyboards: Never disables sharing, Always includes input-method clients, and
Except input methods excludes those clients. Sharing is chosen when a virtual
keyboard connects; release cleanup is checked when it closes. These meanings
match [Hyprland's input options](https://wiki.hypr.land/configuring/core/config-options/#input).

Unchecked virtual-keyboard overrides follow the global settings, whose defaults
are **Except input methods** for sharing and **Off** for release cleanup.
Checking an absent override explicitly starts at **Never** and **Off**,
respectively. Existing saved values are preserved, including an explicit On
release-cleanup choice saved with an earlier version of Settings.

The editor illustration explains matching and saved overrides; it does not
show live hardware state. Unsupported capabilities can be ignored by Hyprland
or libinput even when the profile is valid.

Per-device changes are held for the next normal sign-in because some device
options cannot safely return to their inherited value during a live reload.
A successful save/apply stages the complete Lua configuration while retaining
the current session's device profiles. It does not prevent ordinary global
Input or Appearance changes from applying now, and it never signs you out or
restarts Hyprland. Saved selectors remain exact; staging does not turn them
into stable hardware identities.

If another compositor page saves while this draft is open, review the warning
before **Load current settings** replaces the draft. Failed saves keep the
draft; a saved but unstaged revision uses **Retry apply** when available. That
retries the complete saved compositor configuration, not just the profile.

## Gestures

Open **Gestures** to create, edit, remove, and reorder up to 64 managed
touchpad gesture bindings. The collection is ordered because an earlier broad
finger, direction, and modifier match can shadow a later one. Settings allows
a move only when the complete resulting order remains valid.

For example, to add workspace navigation:

1. Select **Input → Gestures → Add gesture**.
2. Choose a finger count, **Horizontal swipe**, and **Navigate workspaces**.
   Leave **Allow while compositor gestures are inhibited** off unless you need
   to override an application's gesture inhibition.
3. Select **Done**, review the list, and select **Save & apply**.
4. Test on the touchpad. Adjust workspace swipe distance and related behavior
   in [Workspaces](workspaces.md), not by adding a second overlapping gesture.

**Remove** and **Move up/Move down** change only the draft. Global Input edits
are saved together with these gestures, even while a different tab is visible.

New bindings use the first unused stable name in the `gesture-N` sequence.
Choose:

- two through nine fingers;
- a general swipe, an exact left, right, up, or down swipe, a horizontal or
  vertical swipe, or a general, inward, or outward pinch;
- any combination of Shift, Caps Lock, Ctrl, Alt, Mod2, Mod3, Super, and Mod5;
- a swipe scale from 0.1 through 10; and
- whether the binding may run while an application inhibits compositor
  gestures.

On Hyprland 0.57.2, **Reverse swipe movement** flips the sign of the scale
while keeping the selected speed. Uncheck it to restore normal movement.
Pinch scale is fixed at 1 and is not shown as an editable field. The inhibit
override is advanced: it can activate a managed gesture during an interaction
that expects compositor gestures to remain reserved.

The available actions are:

- **Close**, using **Close timeout** from 10 through 2000 milliseconds
  (default 1000);
- **Cursor zoom**, with Toggle, Multiply, and Live pinch modes and a zoom level
  from 0.01 through 100; Live is available only for pinch directions;
- **Floating state**, with Float, Tile, and Toggle modes;
- **Fullscreen state**, with Fullscreen and Maximize modes;
- **Move window** and **Resize window**;
- **Move scrolling window**, which accepts swipe directions but not pinch;
- **Special workspace**, with one exact non-empty special-workspace name; and
- **Navigate workspaces**.

These actions have dedicated controls rather than a command field. Changing
an action also adjusts an incompatible
direction safely—for example, choosing Live cursor zoom selects a pinch and
choosing Move scrolling window replaces a pinch with a swipe.

An existing core-valid row that uses `unset`, a non-unit pinch scale, a pinch
for Move scrolling window, or Live cursor zoom outside a pinch appears as
**Compatibility record — read only**. Settings preserves its exact fields and
order during ordinary edits and saves. You can remove it, and you can reorder
it only when the complete candidate remains valid, but you cannot edit or
duplicate it or create another compatibility-only row.

The editor validates the saved configuration; it is not a hardware test.
Check finger detection, conflicts, and gesture direction on your own touchpad.

## Keyboard

- **Repeat rate** controls how many repeats a held key sends each second. Its
  range is 0 through 200 and its default is 25.
- **Repeat delay** controls how long a key must be held before repetition
  begins. Its range is 0 through 2000 milliseconds and its default is 600.
- **Num Lock by default** asks Hyprland to engage Num Lock whenever it
  configures a keyboard. It is off by default. Turning the setting off does
  not clear a Num Lock state that is already active.
- **Shortcuts follow the active layout** is off by default. Resolve symbol-
  based shortcuts from each keyboard's active layout instead of the primary
  globally configured layout. Exact saved per-device values win. Keycode-
  based shortcuts are unchanged.

### Change keyboard layout or use an XKB keymap

Open **Input → Global** and select **Keyboard layouts…** in the Keyboard
card. You can also open the same editor from **Hyprland → Input & Gestures
→ Explore category**. Save or discard any pending Input or Input & Gestures
draft first.

1. Choose **Add layout**. Search by language, layout code or variant, such as
   `de` or `us dvorak`. Select a result to preview it, then choose **Add**.
   You can keep one to four layouts. Different variants of the same layout
   can appear together.
2. Select a row to see its typing keys. Accent-colored symbols use **Shift**.
   The diagram uses standard PC key positions. Physical key shapes and
   additional layers such as AltGr can differ.
3. Use the up and down arrows to reorder layouts. The first layout is primary.
   The **×** button removes a row. At least one layout must remain.
4. Choose **Switch layouts with** to assign a keyboard shortcut, or **None**
   to remove layout switching shortcuts. Some shortcuts temporarily change
   layouts while a key is held. Check the selected description. If several
   shortcuts were configured, leave **Keep existing** selected to retain them.
5. Select **Save layouts** to validate the combination and apply it. **Cancel**
   discards the layout draft. Other keyboard options and saved device profiles
   are preserved. A [keyboard profile](#customize-one-keyboard) can override
   the global choices.

Use the [Keyboard Layout widget](bar.md#switch-keyboard-layouts) to switch
the main keyboard or a specific keyboard without changing the saved order.
You can put a separate widget on the bar for each keyboard, even without
creating device profiles.

#### Advanced keyboard settings

A custom keymap file, custom rules or an unrecognized layout can prevent
visual editing. The editor leaves these values intact. Choose **Advanced
keyboard settings…** before editing, or open **Hyprland → Input & Gestures
→ Explore category** and search for
`input:kb_`. This is the global fallback; a checked per-device keymap or layout
override still takes precedence.

| Option path | What to enter | Default |
| --- | --- | --- |
| `input:kb_layout` | Layout names, for example `us` or `us,de` | `us` |
| `input:kb_variant` | Variants in the same order as layouts | Empty |
| `input:kb_options` | XKB options, for example `caps:escape` | Empty |
| `input:kb_rules` | XKB rules name | Empty |
| `input:kb_model` | Keyboard model name | Empty |
| `input:kb_file` | Existing XKB keymap file; empty uses the fields above | Empty |

Each global field accepts up to 4096 characters. Change the related fields
together, select **Save Category**, and read the apply status. Validation of a text field
does not prove the layout, variant, or file works on your keyboard. A non-empty
keymap file takes precedence over the ordinary XKB fields; clear it if you
want those fields to control the layout again.

Use **Reset** on an option to prepare its default in the category draft,
then Save Category. Resetting the guided Input page does not reset these six
additional fields. See [Settings](settings.md) for category drafts and conflicts.

## Virtual keyboards

These global choices remain available without device discovery. They apply to
compatible on-screen keyboards and input methods when those clients use the
virtual-keyboard protocol.

- **Share key states** chooses whether pressed keys and modifiers are combined
  with other keyboards. It offers Never, Always, and Except input methods.
  Except input methods is the default. A changed sharing mode takes effect
  when the virtual keyboard next connects.
- **Release held keys on close** sends release events for keys that remain
  pressed when a virtual keyboard closes. It is off by default and is checked
  when the current virtual keyboard closes; reconnecting first is not required.
- **Name after creating application** gives newly connected virtual keyboards
  a device name based on the creating process instead of a generic name. It is
  on by default and does not rename an already connected keyboard. Because the
  device name can be used for matching, this choice can affect which future
  per-device rules apply.

## Mouse

- **Pointer sensitivity** ranges from -1.00 through 1.00 in 0.05 interaction
  steps. Its default is 0.00.
- **Acceleration profile** offers Automatic, Adaptive, and Flat. Automatic is
  the default and leaves profile selection to the input stack.
- **Natural scrolling** moves content in the same direction as the scroll
  gesture. It is off by default.
- **Left-handed buttons** swaps the primary and secondary buttons. It is off
  by default.
- **Scroll speed** multiplies external-mouse scroll movement from 0.0 through
  2.0 in 0.1 interaction steps. Its default is 1.0.

## Pointer behavior

These global choices remain visible without device discovery. HyprShelld does
not claim that a particular pointing device is present or supports rotation.

- **Raw cursor movement** makes Hyprland move its compositor cursor with the
  device's unaccelerated motion. It is off by default. While it is on,
  **Pointer sensitivity** and **Acceleration profile** remain saved but their
  controls are unavailable and they do not affect that cursor. Turning raw
  movement off restores both controls with their retained values. This setting
  describes the compositor cursor; it does not claim to change an
  application's relative-pointer behavior.
- **Pointer rotation** rotates motion clockwise from 0 through 359 degrees and
  defaults to 0. Hyprland applies it only to compatible pointing devices;
  unsupported devices ignore it.
- **Middle-click paste** allows applications to update the primary selection
  used for middle-click paste. It is on by default. Turning it off takes effect
  when an application next tries to set that selection rather than promising
  an immediate change when the draft is saved.

## Cursor visibility and placement

The cursor visibility controls apply to later input events and to Hyprland's
periodic hide-state check:

- **Hide after keyboard input** is off by default. When enabled, a keyboard key
  event hides the cursor until physical mouse movement.
- **Hide after touch input** is on by default. Hyprland can consume the retained
  touch condition before clearing it, so the cursor can remain hidden through
  the first following physical mouse movement. A subsequent movement reveals
  it.
- **Hide after tablet input** is off by default and has the same first-motion
  ordering as touch input.
- **Inactivity timeout** accepts 0 through 20 seconds in 0.1-second interaction
  steps and defaults to 0. An exact valid off-grid saved value remains unchanged
  until this slider is moved. Zero disables only inactivity-based hiding; it
  does not override any of the three input-triggered hide reasons. Pointer,
  touch, or tablet movement and a physical pointer-button event restart the
  timer. Wheel scrolling alone does not.

Hyprland evaluates the combined hide state every 500 milliseconds. The timeout
therefore has 500-ms evaluation resolution rather than a sub-500-ms boundary,
and disabling a hide reason can take until the next check to reveal a stationary
cursor.

The placement controls are independent and remain editable together:

- **Edge padding** accepts 0 through 20 logical pixels and defaults to 0. On
  the next pointer move or warp, Hyprland checks the corners of a
  hotspot-centered square against the combined active display layout and moves
  it away from an outside edge when possible. At an adjacent-display seam, the
  square can span both displays. This does not change cursor artwork or theme
  padding and does not retroactively move a stationary pointer.
- **Suppress ordinary pointer jumps** is off by default. When enabled, it
  suppresses ordinary compositor-requested warps. A suppressed request can
  still update monitor focus. Explicit Force paths and raw pointer-manager
  warps bypass it, so this switch does not block every possible pointer move.
- **Remember position in each window** is off by default. On the next eligible
  window-warp request, Hyprland uses a remembered window-relative point only
  when it is strictly inside that window; otherwise it chooses the center. This
  setting selects the destination and does not create a warp. Ordinary jump
  suppression still wins, while a Force request can use the remembered point.
- **Restore mouse position after other input** is off by default. After
  non-mouse pointer input, the next physical mouse motion, button, or wheel
  event raw-warps to the stored physical-mouse position. That return
  intentionally bypasses ordinary jump suppression, but the target still
  passes through the current display-layout and hotspot-padding clamp.

These settings control cursor behavior only. Other cursor and rendering
options are under **Hyprland → Appearance & Motion**, not this guided page.

## Touchpad

Touchpad choices remain visible whether or not a touchpad is currently
connected. HyprShelld preserves them and Hyprland uses them whenever a
touchpad is present.

- **Tap to click** is on by default.
- **Tap and drag** is on by default.
- **Natural scrolling** is off by default.
- **Disable while typing** is on by default.
- **Scroll speed** ranges from 0.0 through 2.0 in 0.1 interaction steps and
  defaults to 1.0.

### Buttons and touchpad behavior

These choices remain visible without hardware detection. Hyprland applies
them only when the connected touchpad and its input capabilities support the
requested behavior.

- **Click with fingers** uses finger count for physical clickpad presses:
  one, two, and three fingers produce primary, secondary, and middle clicks.
  It is off by default, so supported devices use button areas instead.
- **Tap button order** offers Automatic, Primary/Secondary/Middle, and
  Primary/Middle/Secondary. It is editable only while **Tap to click** is on;
  turning tapping off preserves the selected order.
- **Two-button middle click** treats a simultaneous primary-and-secondary
  physical-button press as a middle click. It is off by default.
- **Drag lock** offers Off, Timed, and Sticky. It is editable only while both
  **Tap to click** and **Tap and drag** are on. Turning either prerequisite
  off preserves the chosen lock mode for later.
- **Multi-finger drag** independently offers Off, Three fingers, and Four
  fingers on compatible touchpads. It is off by default.
- **Reverse horizontal movement** and **Reverse vertical movement** invert
  touchpad pointer motion on each axis independently. Both are off by default.

## Touch devices

These values are global fallbacks for compatible libinput-backed touch
devices. They remain available without device discovery, but their presence is
not a claim that a touch device is connected or supports either setting. An
exact saved per-device value takes precedence over the global fallback, and
the Devices tab remains read-only.

- **Enable touch input** allows input from compatible touch devices and is on
  by default.
- **Touch transform code** accepts 0 through 6 and defaults to 0. A compatible
  libinput touch device applies this transform only when it exposes
  calibration-matrix support.

## Drawing tablets

These values are global fallbacks for compatible libinput-backed drawing
tablets. They remain available without device discovery, but their presence is
not a claim that a tablet is connected or supports these settings. An exact
saved per-device value takes precedence over the global fallback, and the
Devices tab remains read-only.

- **Relative tablet motion** is off by default. Off uses absolute pen
  placement; on moves the pointer by pen-motion deltas. A tablet tool reported
  as a mouse tool still moves relatively regardless of this fallback.
- **Left-handed tablet orientation** is off by default. It asks libinput to
  rotate a compatible tablet by 180 degrees.
- **Tablet transform code** accepts 0 through 6 and defaults to 0.

### Tablet mapped region

These additional global fallbacks control absolute pen mapping on compatible
libinput-backed drawing tablets. Exact saved per-device values still take
precedence. While **Relative tablet motion** is on, the mapped-region controls
are unavailable but every exact value remains saved for later absolute use.

- **Mapped position X** and **Mapped position Y** accept exact signed decimal
  logical-layout coordinates from -20000 through 20000 and default to `[0,0]`.
  With an output binding, Hyprland treats the pair as an offset
  within that output. Without an output binding, it offsets the complete
  monitor layout unless **Exact layout position** is on.
- **Exact layout position** is off by default. With no output binding,
  turning it on treats the X and Y pair as exact compositor-space coordinates
  instead of offsets from the complete layout. An output binding always
  takes precedence and keeps the pair as an offset.
- **Mapped width** and **Mapped height** accept exact signed decimal logical-
  layout sizes from -100 through 4000 and default to `[0,0]`. Hyprland replaces
  the selected output/layout dimensions only when both components have
  magnitude at least `0.000000001`; if either is effectively zero, both base
  dimensions remain selected. A negative nonzero width or height is valid and
  reverses that axis.

The four component fields have no invented step or slider grid. Settings
preserves every finite in-range decimal exactly, shows invalid text until it
is corrected, and blocks **Save & apply** while any component is invalid.
Reset restores `[0,0]` and turns **Exact layout position** off; Hyprland
unconditionally reapplies those global fallbacks during input refresh, so the
prior mapped region is cleared. Exact per-device overrides still take
precedence; this does not clear them. Physical active-area controls are
separate and are available in the Input & Gestures category and device editor.

Both transform controls use the same exact codes:

- 0 — identity (**Normal**);
- 1 — **Rotate 90°**;
- 2 — **Rotate 180°**;
- 3 — **Rotate 270°**;
- 4 — **Flipped**;
- 5 — **Flipped + 90°**; and
- 6 — **Flipped + 180°**.

Resetting a Global transform to 0 actively prepares the identity fallback; it
does not edit a saved device record. An exact per-device transform remains in
control, including an explicit per-device `-1` value that skips matrix
assignment. Use of the Global controls therefore neither repairs nor tests a
per-device record.

## Advanced scrolling

These global choices apply to compatible pointing devices. A device may ignore
a method it does not support; HyprShelld does not claim that a particular
device is present or compatible.

- **Scroll method** offers Automatic, Two-finger, Edge, Button scrolling, and
  Disabled. Automatic is the default and uses the device's default method.
- **Scroll button** accepts button numbers from 0 through 300. Zero uses the
  device default. **Keep button scrolling active** lets the method remain
  active without holding the selected button and is off by default. Both
  controls are editable only while Button scrolling is selected; choosing
  another method preserves their values.
- **Scroll outside a window** chooses whether an event is ignored, sent to the
  window, clamped to its edge, or moves the pointer to its edge. Sending the
  event is the default.
- **High-resolution wheel compatibility** controls whether Hyprland
  synthesizes traditional wheel steps. It can be Off, apply When needed to
  non-standard events (the default), or apply to All wheel events.

Input has no illustrative preview. A simulated input surface would not verify
actual Hyprland or device behavior. Changing a Global control or gesture
binding creates only one local aggregate draft until you select
**Save & apply**.

## Additional input and tablet options

Open **Hyprland → Input & Gestures → Explore category** to search exact option
paths, then **Save Category** after editing. **Reset** beside a changed option
changes only that category draft. The guided Input page's Reset does not clear
these additional options.

| Task | Options and defaults |
| --- | --- |
| Limit the physical tablet area | `input:tablet:active_area_position` and `input:tablet:active_area_size`; each pair accepts 0–500 mm per axis, default 0, 0 |
| Configure tablet erasers | `input:tablettool:eraser_button_mode`, default 0, accepted 0–6; `eraser_button_override`, default 0, accepted 0–767 |
| Configure pen pressure range | `input:tablettool:pressure_range_min` and `pressure_range_max`; default −1, accepted −1 through 1 |

Output bindings are visible but **read-only** in this category:
`input:touchdevice:output` defaults to `[[Auto]]`, and `input:tablet:output`
defaults to an empty value for the full layout. Settings preserves these values
but cannot edit them. Changing a binding requires deliberate manual Lua using
the exact output name from [Displays](displays.md), outside the managed editor's
validation. An output binding takes precedence when interpreting a tablet's
mapped-region position.

For tablet tools, eraser mode 1 selects button behavior; the other accepted
mode values use the device's default behavior in Hyprland 0.56.2. A zero button
override and negative pressure endpoint select the device defaults. These
options require compatible libinput tablet tools; accepted values alone do not
prove hardware support.

The global physical active area has a reset limitation: when both size
components return to zero, Hyprland can retain the previous crop on a device
already configured in this session. Reconnect the tablet or use a fresh normal
sign-in to restore the device baseline. Do not interpret successful reload
status as a physical tablet-mapping test.

Pointer focus policies are explained in [Windows & Layout](windows-layout.md),
workspace-swipe options in [Workspaces](workspaces.md), and input-capture policy
in [Advanced settings](advanced.md). They also appear in the matching Hyprland
catalog category. The custom scroll-acceleration points field
`input:scroll_points` remains read-only, and the managed acceleration choices
do not offer a custom curve. Such unsupported syntax requires manual Lua,
outside the managed editor's validation.

## Draft, save, and apply

Use:

- **Discard draft** to return to the current authoritative Global values and
  exact ordered gesture collection;
- **Reset to defaults** to prepare the trusted Hyprland scalar defaults and
  clear every managed gesture binding; or
- **Save & apply** to persist and activate the complete validated Global and
  Gestures draft.

Reset removes redundant managed scalar overrides instead of storing copies of
every default and explicitly prepares an empty gesture collection. It changes
only the reviewed Input group and does not edit `user-custom.lua` or any saved
per-device record.

Save checks that the saved configuration has not changed underneath your
draft. It preserves Appearance, Windows & Layout, Displays, custom overrides,
and other managed settings outside this draft.
HyprShelld then applies and verifies the reloadable part of that revision.
If another page has saved changes that need a new session, those choices are
preserved in the Lua configuration staged for the next normal sign-in rather
than blocking the global Input change. **Saved for next sign-in** is distinct
from an active configuration and from a save whose staging failed.
Display tests and other compositor mutations cannot overlap the operation.

Settings preserves an Input draft when you visit another page. The Input item
in the sidebar marks hidden unsaved work. If another page saves a newer
whole-compositor revision while the Input draft is open, the marker changes to
**Review** and Input requires **Load current settings**. HyprShelld never
silently rebases or discards the draft.

The user-owned `user-custom.lua` loads after managed modules and can override
managed Input values. The page represents the desired managed settings, not a
claim that every displayed value is the final runtime value after custom Lua.

## Retry and recovery

If saving succeeds but activation fails, **Retry apply** retries the exact
saved compositor revision without creating another revision. The saved
revision may include a change initiated from another compositor page, so Retry
always describes the whole saved compositor state rather than only Input.

**Restore last working configuration** opens a cancel-first confirmation. This
is whole-compositor recovery: it can replace pending Input, Appearance,
Windows & Layout, Displays, and other managed compositor settings with the last
verified working snapshot. Confirmation attempts to restore that snapshot as
a new saved revision through the shared recovery path. Recovery can be refused
when it cannot safely restore the running configuration; read the result rather
than assuming it succeeded. Canceling leaves desired files and the running
compositor unchanged.

Input uses the same desired-state and last-known-good files as Appearance,
Windows & Layout, and Displays. On a standard installation they are
`~/.local/state/hyprshelld/compositor/desired.json` and
`~/.local/state/hyprshelld/compositor/last-good.json`.

### If a setting does not work

| Symptom | Check |
| --- | --- |
| Global setting has no effect on one device | A checked per-device override or later `user-custom.lua` can take precedence |
| Saved device profile has no effect | Confirm staging and the next sign-in; refresh diagnostics and compare the exact selector, then check hardware support |
| Sensitivity or acceleration is unavailable | Turn off Raw cursor movement if you want those controls to affect the compositor cursor |
| Tap mapping, Drag lock, or mapped region is unavailable | Enable its prerequisite; the previous values are retained |
| Gesture triggers the wrong action | Review earlier broad matches, fingers, direction, modifiers, and application inhibition |
| Save is locked | Correct the draft and review the warning; missing catalogs, newer saved settings, another operation, or a display test can block it |
| Device disappears from diagnostics | Refresh; the previous observation was not continuous connection monitoring, and the saved profile is preserved |

For additional upstream gesture concepts, see [Hyprland's Gestures
guide](https://wiki.hypr.land/Configuring/Advanced-and-Cool/Gestures/). Select
the matching Hyprland version; its free-form Lua examples can exceed the
managed controls described here.

Return to [Settings](settings.md) or the [HyprShelld User Guide](index.md).
