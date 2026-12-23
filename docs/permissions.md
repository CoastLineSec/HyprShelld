# Hyprland permissions

[User guide](index.md) · [Hyprland](hyprland.md)

Open **Settings → Privacy & security → Permissions** to manage what
Hyprland does when an app asks to capture the screen, access input or
load a plugin. [Shell package permissions](components.md) are separate.

## Before enabling enforcement

**Saving rules leaves enforcement unchanged.** The separate
`ecosystem:enforce_permissions` switch defaults to off. Find it under
**All Hyprland options → Session & Security**.

Check that the prompt helper is installed before relying on **Ask**.

```sh
pacman -Q hyprland-guiutils
command -v hyprland-dialog
```

These checks confirm the package and command are available to your shell.
They cannot confirm that a prompt will open in Hyprland. **A missing
helper can crash Hyprland 0.56.2** when a request needs a prompt. Keep
enforcement off until you have checked the prompt in a disposable session
with a safe way out. Never assume that a missing prompt means denial.

## Add a rule

1. Choose **Add permission** and select a capability.
2. Replace the example pattern with a narrow match for the target below.
   Review the pattern again if you change the capability.
3. Select **Ask**, **Allow** or **Deny**. Allow grants access without
   prompting. Ask prompts unless a remembered decision applies.
4. Choose **Done**. Use **Move up** or **Move down** to place specific
   exceptions above broader rules. The **first match** for a capability wins.
5. Choose **Save permissions**. If enabling enforcement, save the separate
   category too. Wait for successful preparation, then sign out and back in.

| Capability | Match this value |
| --- | --- |
| Screen capture, Cursor position, Input capture | Requesting app's executable path |
| Plugin loading | Plugin path or loader executable. A loader may cover several plugins. |
| New keyboards | Hyprland's keyboard name. A name alone cannot prove hardware identity. |

Patterns use RE2 and match the full value. For a hypothetical application
at `/usr/bin/example` use `^/usr/bin/example$`. Escape a literal dot with
`\.`. The editor accepts up to 256 rules with nonempty patterns up to 512
characters. Each pattern and capability pair must be unique.

## Review a decision

Unmatched keyboards are normally allowed. Other unmatched requests can
prompt. An empty list does **not** deny everything. **Reset to defaults**
clears the draft list and leaves enforcement unchanged. **Discard draft**
restores the saved list.

If a rule appears ineffective, check enforcement, sign-in status, earlier
matches and [custom Lua](custom-lua.md). A running session may remember
decisions. Saving cannot revoke them immediately.
