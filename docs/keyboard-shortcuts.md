# Shortcuts and submaps

The **Shortcuts & Submaps** page is the active editor for the managed
Hyprland Lua configuration. It edits the ordered `bindings` and `submaps`
collections in desired state and saves them as one validated transaction.

Each shortcut has a stable ID, ordered modifiers, a reviewed key token, an
action type and reviewed action, typed action arguments, a description,
enabled state, optional submap, and the complete supported binding behavior:
repeat, locked, release, non-consuming, auto-consuming, transparent,
ignore-modifiers, do-not-inhibit, long-press, universal-submap, click, drag,
input-capture, and an optional inclusive or exclusive device list.

The editor rejects duplicate enabled chords in the same submap, unknown
actions, invalid key or mouse codes, incompatible repeat/release/click/drag
combinations, duplicate device names, missing submaps, and catch-all bindings
outside a submap. Actions come from the pinned reviewed action catalog; the UI
does not offer an arbitrary command field.

The **Submaps** tab creates, orders, renames, enables, and removes modal
shortcut layers. A submap may reset to global bindings or another known
submap. Removing a referenced submap also removes that reference from its
shortcuts so the saved collection cannot dangle.

Saving preserves every unrelated scalar option and structured configuration
surface. HyprShelld conservatively holds binding and submap changes for the next
normal sign-in: changing the definitions of an active submap during reload can
leave shortcuts in a removed modal layer. A successful save/apply prepares the
complete Lua configuration for that next start while applying the changes that
are safe in the current session. It does not restart Hyprland or sign you out.

**Saved for next sign-in** means the Lua generation has actually been staged,
not merely saved as JSON. The current keymap stays in effect until that sign-in.
Settings distinguishes the later observed startup configuration from a verified
live reload. If preparation fails, the draft's desired revision remains saved
but is not represented as staged; use the reported retry action.

The former 117-row bundled keybinding table remains a source fixture for
compatibility tests only. It is no longer the Settings navigation destination
and is not treated as the user's active keymap.
