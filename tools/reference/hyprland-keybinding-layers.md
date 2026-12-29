# Hyprland keybinding layers

HyprShelld ships a managed baseline of 65 typed Hyprland shortcuts adapted from
the 117-row Legacy HyprGlassShell (HGS) keybinding receipt. Sixty-three carry
over the original behavior. **Super+Q** requests a graceful window close.
The additional **Super+Space** shortcut adapts
Legacy ordinal 2 to Hyprland's native `global` dispatcher and the current
default Searchd interface; it does not execute a process or retain the Legacy
IPC command. The baseline contains no shell command or active-layout-specific
message.

The immutable Legacy receipt remains an embedded provenance artifact, not a
standalone installed file. To inspect it, use
`src/hyprland/resources/keyboard-shortcuts-reference-v1.json` in the matching
source checkout.
The compiled managed baseline is
[`default_keybindings.cpp`](../../src/hyprland/default_keybindings.cpp). The
Legacy receipt is provenance, not an editable or active configuration file.

## Managed 65-row baseline

New profiles with the reviewed action catalog start with seven editable
records in the user layer. The two brightness keys target
`hyprshelld:brightness-up` and `hyprshelld:brightness-down`. The five
[media keys](../../docs/keyboard-shortcuts.md#use-the-media-keys) target
Bard’s shared MPRIS selection. Both sets use ordinary non-repeating
shortcuts on the unlocked desktop. Existing profiles keep their user choices.

Some earlier Shortcuts editors copied the whole baseline into saved overrides.
On the first profile check only, a stored Super+Q record identical in every
field to the old default inherits the graceful close action. Any changed field
keeps the override, including a changed ID, label, chord or enabled flag.
Later saves always take precedence, even if you explicitly choose Window Kill
with exactly the old defaults.

If the compositor cannot confirm a healthy session, the service checks again
at the next sign-in. Each legacy generation gets one automatic reload attempt.
After a failed reload, Settings warns that Super+Q may still force quit
applications. Resolve any configuration errors and explicitly apply a shortcut
change before relying on Super+Q.

First adoption accepts both the original brightness-only set and the current
seven records for reload. Changes to a saved shortcut set still require a
new session.

The first managed record is:

| Legacy intent | Managed chord | Managed native action |
| --- | --- | --- |
| 2, open the application launcher | `SUPER + space` | `hl.dsp.global("hyprshelld:launcher")` |

The remaining 64 records use these Legacy ordinals in order:

`14; 28–32; 34–49; 52–65; 83–100; 104–112; 117`

The table shows the original Lua actions for comparison with the receipt.
Ordinal 28 is the deliberate exception to preserving behavior. The managed
binding gives applications a chance to handle unsaved work. The managed
records use the desired-state contract's canonical spellings, lowercase XKB letter
keys, title-case arrow keysyms, canonical modifier order, and full direction
or monitor names such as `left` instead of `l`. The inert Legacy `mouse`
option on rows 105–106 is not persisted; the `mouse:272` and `mouse:273` key
tokens carry the behavior.

| Ordinal | Legacy chord | Legacy native action |
| ---: | --- | --- |
| 14 | `SUPER + SHIFT + E` | `hl.dsp.exit()` |
| 28 | `SUPER + Q` | Legacy `hl.dsp.window.kill()` → managed `hl.dsp.window.close()` |
| 29 | `SUPER + F` | `hl.dsp.window.fullscreen({ mode = "maximized", action = "toggle" })` |
| 30 | `SUPER + SHIFT + F` | `hl.dsp.window.fullscreen({ mode = "fullscreen", action = "toggle" })` |
| 31 | `SUPER + SHIFT + T` | `hl.dsp.window.float({ action = "toggle" })` |
| 32 | `SUPER + W` | `hl.dsp.group.toggle()` |
| 34 | `SUPER + left` | `hl.dsp.focus({ direction = "l" })` |
| 35 | `SUPER + down` | `hl.dsp.focus({ direction = "d" })` |
| 36 | `SUPER + up` | `hl.dsp.focus({ direction = "u" })` |
| 37 | `SUPER + right` | `hl.dsp.focus({ direction = "r" })` |
| 38 | `SUPER + H` | `hl.dsp.focus({ direction = "l" })` |
| 39 | `SUPER + J` | `hl.dsp.focus({ direction = "d" })` |
| 40 | `SUPER + K` | `hl.dsp.focus({ direction = "u" })` |
| 41 | `SUPER + L` | `hl.dsp.focus({ direction = "r" })` |
| 42 | `SUPER + SHIFT + left` | `hl.dsp.window.move({ direction = "l" })` |
| 43 | `SUPER + SHIFT + down` | `hl.dsp.window.move({ direction = "d" })` |
| 44 | `SUPER + SHIFT + up` | `hl.dsp.window.move({ direction = "u" })` |
| 45 | `SUPER + SHIFT + right` | `hl.dsp.window.move({ direction = "r" })` |
| 46 | `SUPER + SHIFT + H` | `hl.dsp.window.move({ direction = "l" })` |
| 47 | `SUPER + SHIFT + J` | `hl.dsp.window.move({ direction = "d" })` |
| 48 | `SUPER + SHIFT + K` | `hl.dsp.window.move({ direction = "u" })` |
| 49 | `SUPER + SHIFT + L` | `hl.dsp.window.move({ direction = "r" })` |
| 52 | `SUPER + CTRL + left` | `hl.dsp.focus({ monitor = "l" })` |
| 53 | `SUPER + CTRL + right` | `hl.dsp.focus({ monitor = "r" })` |
| 54 | `SUPER + CTRL + H` | `hl.dsp.focus({ monitor = "l" })` |
| 55 | `SUPER + CTRL + J` | `hl.dsp.focus({ monitor = "d" })` |
| 56 | `SUPER + CTRL + K` | `hl.dsp.focus({ monitor = "u" })` |
| 57 | `SUPER + CTRL + L` | `hl.dsp.focus({ monitor = "r" })` |
| 58 | `SUPER + SHIFT + CTRL + left` | `hl.dsp.window.move({ monitor = "l" })` |
| 59 | `SUPER + SHIFT + CTRL + down` | `hl.dsp.window.move({ monitor = "d" })` |
| 60 | `SUPER + SHIFT + CTRL + up` | `hl.dsp.window.move({ monitor = "u" })` |
| 61 | `SUPER + SHIFT + CTRL + right` | `hl.dsp.window.move({ monitor = "r" })` |
| 62 | `SUPER + SHIFT + CTRL + H` | `hl.dsp.window.move({ monitor = "l" })` |
| 63 | `SUPER + SHIFT + CTRL + J` | `hl.dsp.window.move({ monitor = "d" })` |
| 64 | `SUPER + SHIFT + CTRL + K` | `hl.dsp.window.move({ monitor = "u" })` |
| 65 | `SUPER + SHIFT + CTRL + L` | `hl.dsp.window.move({ monitor = "r" })` |
| 83 | `SUPER + 1` | `hl.dsp.focus({ workspace = "1" })` |
| 84 | `SUPER + 2` | `hl.dsp.focus({ workspace = "2" })` |
| 85 | `SUPER + 3` | `hl.dsp.focus({ workspace = "3" })` |
| 86 | `SUPER + 4` | `hl.dsp.focus({ workspace = "4" })` |
| 87 | `SUPER + 5` | `hl.dsp.focus({ workspace = "5" })` |
| 88 | `SUPER + 6` | `hl.dsp.focus({ workspace = "6" })` |
| 89 | `SUPER + 7` | `hl.dsp.focus({ workspace = "7" })` |
| 90 | `SUPER + 8` | `hl.dsp.focus({ workspace = "8" })` |
| 91 | `SUPER + 9` | `hl.dsp.focus({ workspace = "9" })` |
| 92 | `SUPER + SHIFT + 1` | `hl.dsp.window.move({ workspace = "1" })` |
| 93 | `SUPER + SHIFT + 2` | `hl.dsp.window.move({ workspace = "2" })` |
| 94 | `SUPER + SHIFT + 3` | `hl.dsp.window.move({ workspace = "3" })` |
| 95 | `SUPER + SHIFT + 4` | `hl.dsp.window.move({ workspace = "4" })` |
| 96 | `SUPER + SHIFT + 5` | `hl.dsp.window.move({ workspace = "5" })` |
| 97 | `SUPER + SHIFT + 6` | `hl.dsp.window.move({ workspace = "6" })` |
| 98 | `SUPER + SHIFT + 7` | `hl.dsp.window.move({ workspace = "7" })` |
| 99 | `SUPER + SHIFT + 8` | `hl.dsp.window.move({ workspace = "8" })` |
| 100 | `SUPER + SHIFT + 9` | `hl.dsp.window.move({ workspace = "9" })` |
| 104 | `SUPER + CTRL + F` | `hl.dsp.window.fullscreen({ mode = "maximized", action = "set" })` |
| 105 | `SUPER + mouse:272` | `hl.dsp.window.drag()` |
| 106 | `SUPER + mouse:273` | `hl.dsp.window.resize()` |
| 107 | `SUPER + code:20` | `hl.dsp.window.resize({ x = -100, y = 0, relative = true })` |
| 108 | `SUPER + code:21` | `hl.dsp.window.resize({ x = 100, y = 0, relative = true })` |
| 109 | `SUPER + minus` | `hl.dsp.window.resize({ x = -100, y = 0, relative = true })` |
| 110 | `SUPER + equal` | `hl.dsp.window.resize({ x = 100, y = 0, relative = true })` |
| 111 | `SUPER + SHIFT + minus` | `hl.dsp.window.resize({ x = 0, y = -100, relative = true })` |
| 112 | `SUPER + SHIFT + equal` | `hl.dsp.window.resize({ x = 0, y = 100, relative = true })` |
| 117 | `SUPER + SHIFT + P` | `hl.dsp.dpms({ action = "toggle" })` |

## The 21 blocked native rows

The Legacy receipt contains 85 non-`exec_cmd` rows. The 64 above correspond
to managed dispatchers. The remaining 21 are intentionally omitted.

| Legacy ordinals | Count | Why they are blocked |
| --- | ---: | --- |
| 50–51 | 2 | `focus({ window = "first" })` and `focus({ window = "last" })` are not variants in the pinned `focusArguments` schema. The records cannot pass desired-state validation. |
| 66–73 | 8 | These focus or move with workspace selectors `e+1` and `e-1`. The pinned `workspaceSpec` deliberately excludes those selectors. Mapping them to `next` or `previous` would change behavior: `e±1` cycles existing workspaces and wraps, while `next`/`previous` do not preserve that contract. |
| 75–82 | 8 | These are the Page Up/Down, letter, and wheel variants of the same `e+1`/`e-1` behavior and are blocked for the same reason. |
| 101–103 | 3 | `layout("preselect l")`, `layout("preselect r")`, and `layout("togglesplit")` use active-layout or plugin-specific message mini-languages. The action catalog explicitly excludes `layout` as non-portable managed v1 state. |

## Classification of the 32 process-command rows

Legacy ordinal 2 is the one adapted process-command row in the shipped
baseline: its old `hgs ipc` command is replaced by the typed native global
shortcut described above. The other 31 `exec_cmd` rows remain excluded. The
action catalog does not admit arbitrary commands into managed desired state.
Sixteen of the remaining rows have a direct catalog-level semantic destination.
The renderer accepts typed shell actions with registered global shortcuts and
reports `renderer.broker-unavailable` for actions without a handler. Display
brightness uses a five-percent step rounded to the panel's hardware range.
Play/Pause, Previous and Next use the existing typed actions. Dedicated
Play, Pause and Stop use the native `global` dispatcher with one `name`
argument. The stock Play key toggles playback. The separate Play action
is available for custom assignments.

| Legacy ordinals | Count | Corresponding typed destination |
| --- | ---: | --- |
| 1 | 1 | `defaultApp.terminal` |
| 6 | 1 | `hyprshelld.settings` |
| 11 | 1 | `hyprshelld.sessionMenu` |
| 12 | 1 | `hyprshelld.shortcutGuide` |
| 13 | 1 | `hyprshelld.lock` |
| 16–17 | 2 | `hyprshelld.media.volumeUp` / `hyprshelld.media.volumeDown` |
| 18–19 | 2 | `hyprshelld.media.toggleMute` / `hyprshelld.media.toggleMicMute` |
| 20–21 | 2 | `hyprshelld.media.playPause` |
| 22–23 | 2 | `hyprshelld.media.previous` / `hyprshelld.media.next` |
| 26–27 | 2 | `hyprshelld.display.brightnessUp` / `hyprshelld.display.brightnessDown` |
| 113 | 1 | `hyprshelld.screenshot.region` |

Legacy ordinal 3 now has an exact native runtime destination but is not shipped
as a second product default. Users can author its **Alt+Space** chord through
the existing expert `global` action with `name` set to
`hyprshelld:search-bar`; that opens Searchd's distinct compact Search bar and
does not use the Legacy IPC command.

Five rows have only behavior-changing approximations and therefore must not be
seeded:

| Legacy ordinals | Count | Why the nearby catalog action is not equivalent |
| --- | ---: | --- |
| 5, 15 | 2 | `defaultApp.systemMonitor` launches an external application; it is not the HGS Process List overlay. |
| 8 | 1 | `defaultApp.textEditor` launches an external application; it is not the HGS Notepad overlay. |
| 114 | 1 | `hyprshelld.screenshot.full` captures all displays; Legacy captured the focused output. |
| 115 | 1 | `hyprshelld.screenshot.window` selects a window interactively; Legacy captured the focused window. |

The remaining nine rows have no catalog counterpart:

| Legacy ordinals | Count | Legacy-only behavior |
| --- | ---: | --- |
| 4 | 1 | Clipboard overlay |
| 7 | 1 | Notification overlay |
| 9 | 1 | Wallpaper browser |
| 10 | 1 | Overview overlay |
| 24–25 | 2 | Per-player MPRIS volume adjustment, which is not equivalent to system output volume |
| 33 | 1 | Window-rules overlay |
| 74 | 1 | Interactive workspace-rename overlay |
| 116 | 1 | Output-profile cycling |

These must not be approximated as a text editor, system monitor, ordinary
volume action, or another superficially similar operation. They can be added
later only after a typed action with the same contract exists. Users who need
the old command immediately may author it explicitly in `user-custom.lua`.

## Sparse desired-state semantics

The desired-state `bindings` array is the persistent **user layer**, not a
materialized copy of the 65 defaults. An empty array means “use every shipped
default.” The Settings projection merges the compiled baseline with that
sparse array.

| UI state | Persisted user-layer record | Effective result |
| --- | --- | --- |
| Default | None | The compiled default is shown and rendered. |
| Override | One record with the default's stable `hyprshelld.default.*` ID | The matching baseline record is skipped and the replacement is rendered once. |
| Disabled default | The same stable ID with `enabled: false` | The baseline is skipped and no replacement bind is rendered. |
| Custom | A non-default stable ID | The custom record is rendered after the remaining baseline. |
| Reset | Delete the override or disabled record | Absence restores the current compiled default. |

For compatibility with snapshots created before layering, a global record that
matches a shipped default's normalized chord is treated as its override even
when it has an older ID. New Settings saves use the shipped stable ID. IDs are
the durable identity: if a future default chord changes, an existing override
or disable remains attached to the intended default.

The renderer first determines which default IDs are replaced, omits those
records from the baseline, and then renders enabled user records. It does not
emit `hl.unbind`. Hyprland's unbind operation is not submap-scoped and could
remove the same display chord from unrelated maps, so omission is the safe and
deterministic negative-override representation.

## Generated Lua and the manual escape hatch

There is deliberately no hand-owned `keybinds-user.lua`. Desired state is the
source of truth, and each active configuration is an immutable, receipt-checked
generation. Both logical layers are rendered into
`modules/70-keybinds.lua` in this order:

1. Managed `binds` scalar configuration, when present.
2. Shipped defaults that are not replaced or disabled.
3. Persisted user overrides, disabled-default omissions, custom bindings, and
   submap definitions.

The entrypoint requires every managed module in order and requires the
user-owned `user-custom.lua` last. HyprShelld preserves that file and does not
store or hash its contents as desired state. It remains the escape hatch for
raw process commands, layout messages, experimental Lua, and other deliberately
unsupported behavior. Changes made there do not appear as editable Settings
records and do not gain managed validation or reset behavior.

## Renderer-v1 pinning assumption

The compiled 65-row set affects active renderer-v1 output but is not copied
into desired-state JSON and is not independently named in the snapshot digest.
This implementation therefore relies on one explicit compatibility assumption:
the current branch is completing renderer v1 before that exact output contract
is treated as externally shipped. Under that assumption, the baseline may be
introduced without migrating existing sparse snapshots. The pre-release
Super+Q correction keeps renderer v1 and the original receipt. It refreshes
legacy generated output through the normal activation transaction.

Once released, the ordered 65 records—their stable IDs, chords, actions,
payloads, and options—are pinned renderer behavior. A later material change
requires a renderer-version bump or a new receipt/digest migration that binds
the defaults explicitly. Changing the compiled set while continuing to call it
renderer v1 would allow equal desired state and catalogs to produce different
Lua bytes and would prevent exact re-render verification of earlier v1
generations.

Dormant renderer-v2 qualification output intentionally does not inherit this
active baseline. That preserves its previously frozen bytes while the active
Settings implementation is completed.
