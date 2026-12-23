# Keyboard behavior and custom keymaps

[User guide](../index.md) · [Input](../input.md)

## Set repeat speed and Num Lock

Open **Input → Global → Keyboard**. By default a held key waits 600 ms
then repeats 25 times per second. Increase **Repeat delay** if you often
type double letters unintentionally.

**Num Lock by default** asks Hyprland to engage Num Lock when configuring
a keyboard. Turning it off leaves an already active Num Lock alone.

Enable **Shortcuts follow the active layout** to resolve symbols on each
keyboard's current layout. Physical [keycode shortcuts](shortcut-editor.md)
stay put. Check for an override in **Device profiles** if one keyboard
behaves differently.

## Supply an XKB file

Use this route if the layout editor reports custom rules, a file or an
unknown layout. Save or discard any pending Input changes first.

1. Open **All Hyprland options → Input & Gestures** and search for
   `input:kb_`.
2. Set `input:kb_file` to the path of an existing XKB keymap. Confirm the
   path and keep another way to type available. Settings can accept a path
   even if the file is missing or fails to compile.
3. Select **Save Category**, read the status and test the result.

Clear the file to use the ordinary XKB fields again.

| Option | Example or purpose |
| --- | --- |
| `input:kb_layout` | `us,de` for two layouts |
| `input:kb_variant` | Variants in the same order |
| `input:kb_options` | `caps:escape` to use Caps Lock as Escape |
| `input:kb_rules`, `input:kb_model` | Rules and hardware model |

Use **Reset** on individual fields and save the category to restore its
defaults. The Global page's reset leaves these fields and device profiles
alone. A custom file or rules on one device can also block visual editing
of its layout.

## On-screen keyboards

**Share key states** combines held keys and modifiers with other keyboards.
The default excludes input methods. Changes apply when the virtual keyboard
reconnects, as does naming the keyboard after its creating application.
A changed name can affect which profile matches. **Release held keys on
close** can help when modifiers remain active after disconnecting.
