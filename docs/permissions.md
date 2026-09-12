# Hyprland permissions

[User guide](index.md) · [Hyprland configuration](hyprland.md)

Use **Settings → Hyprland → Permissions** to write ordered rules for Hyprland's
screen capture, cursor-position, plugin, keyboard and input-capture requests.
These are compositor permissions, not file permissions, an application sandbox,
or [component package trust](components.md).

## Before enabling enforcement

The rule editor does not turn permission enforcement on. The separate
`ecosystem:enforce_permissions` option defaults off; find it under
**Hyprland → Session & Security**, then save that category if you deliberately
want enforcement. Both this option and the ordered rules must be successfully
prepared for the next sign-in before relying on the new policy.

Hyprland needs a working `hyprland-dialog` permission prompt from
**hyprland-guiutils**. HyprShelld declares this package as a required dependency
and checks for the executable when configuring a source build. These are
dependency checks, not a guarantee that a prompt can open in your session.

**Hyprland 0.56.2 can crash when a permission request needs the missing helper.**
Do not assume **Ask** fails closed when the helper is missing or broken.
This upstream defect is not patched by HyprShelld. Settings warns beside both
Ask and the enforcement option; it does not automatically test a prompt or
change your saved policy.

Before enabling enforcement, check the package and executable without opening
a prompt:

```sh
pacman -Q hyprland-guiutils
command -v hyprland-dialog
```

These checks must succeed, but do not prove that Hyprland has the same `PATH`,
that the helper's libraries and graphical environment work, or that a user can
respond to a prompt. Keep enforcement off until prompt behavior has been
checked in a disposable session with a safe way to leave it. Do not test the
known missing-helper failure by removing the helper from a session with
enforcement on. The prompt is supplied by Hyprland, not HyprShelld.

Review [compositor takeover](displays.md#before-the-first-change-take-control)
before managing these settings. A rule cannot provide protection while
enforcement is off. Saving a policy does not revoke existing session decisions
or permissions immediately.

## Add a rule

1. Select **Add permission**. The new row starts with an example pattern,
   **Screen capture**, and **Ask**; replace the example deliberately.
2. Select **Capability**. The pattern field's label and explanation change to
   identify the target for that capability.
3. Enter a narrow full-match regular expression for that target, such as
   `^/usr/bin/example$` for a hypothetical application named `example`, then
   select **Decision**.
4. Select **Done** to close the row editor. Review the full ordered list.
5. Select **Save permissions**. Wait for successful next-sign-in preparation,
   then sign out and back in normally when your work is saved.

The illustration displays an equivalent `hl.permission(...)` statement; it is
not a second file you must edit. **Done** changes only the local draft.

### Choose the right target and capability

| Capability label | What the pattern matches |
| --- | --- |
| Screen capture | The requesting application's executable path |
| Cursor position | The requesting application's executable path |
| Input capture | The requesting application's executable path |
| Plugin loading | The plugin path or the requesting loader's executable path |
| New keyboards | Hyprland's keyboard name, **not an executable path** |

Screen capture, Cursor position and Input capture use **Executable path
pattern (RE2)**. New keyboards uses **Keyboard name pattern (RE2)**: enter
the name reported by Hyprland, not an application path. A keyboard name is
not tamper-proof hardware identity.

Plugin loading uses **Plugin or loader path pattern (RE2)**. A pattern can
match the plugin path, such as `^/path/to/example\.so$`, or the requesting
loader's executable path when Hyprland can resolve it. A loader-path rule
can cover multiple plugins, so prefer a narrow plugin-path rule when that
is your intention.

Changing capability preserves the pattern you entered; it does not replace it
with an example or convert it to a different target. Review the pattern for
the new capability before saving.

Patterns use RE2 full matching. A plain `example` does not match an entire
`/usr/bin/example` path. Escape a literal dot as `\.` when needed; broad `.*`
patterns match many targets. The form accepts a nonempty pattern up to 512
characters without control characters; saving also checks actual RE2 syntax.
The same exact pattern and capability pair cannot appear twice. There can be
up to 256 rules.

### Choose a decision and order

- **Ask** requests an interactive decision when no remembered decision applies.
- **Allow** grants the matching capability without a prompt.
- **Deny** refuses the matching capability.

For configured rules, Hyprland uses the first matching rule for the capability.
Use **Move up** and **Move down** to put narrow exceptions before broad
fallbacks. A broad Allow above a specific Deny can make the Deny ineffective.
Plugin loading and input-related Allow rules are particularly sensitive.

In the supported runtime, an unmatched keyboard request is allowed; other
unmatched request classes ask. An empty managed list is therefore **not** a
deny-all policy. Hyprland can remember decisions within the running session;
this editor does not display or clear that runtime decision history.

## Edit, remove, and reset

Choose **Edit** to change a row, or **Remove** to remove it from the draft.
Use **Discard draft** to restore the saved list. **Reset to defaults** clears
the draft list without saving and without changing the separate enforcement
option. Save to prepare the new list for next sign-in.

Current requests keep the current session policy while changes are staged.
Do not use a policy edit as an emergency revocation action. Later saves may
replace the prepared configuration before you sign in again.

## Troubleshooting

- **Save is unavailable:** finish invalid rows, remove duplicate pattern/type
  pairs, and read the page warning. Management, service availability, a display
  test, or an external edit can prevent saving.
- **Another edit arrived:** **Load current settings** discards this draft and
  loads the newer saved policy. **Refresh** updates the service information.
- **Saved but not prepared:** use **Retry apply**, then check the next-sign-in
  status. A saved list alone does not mean the running session uses it.
- **A rule appears ineffective:** check enforcement, whether the prepared policy
  has reached a new session, earlier matching rules, the actual target identity,
  remembered decisions, and any [custom Lua](custom-lua.md).
- **Ask does not show a prompt:** check hyprland-guiutils and Hyprland's error
  messages. Do not interpret missing prompts as successful denial.

**Restore last working configuration** restores the whole managed compositor
snapshot, not only permissions. Review the
[recovery warning](troubleshooting.md#configuration-recovery-messages) first.

See the [Hyprland 0.56 permission reference](https://wiki.hypr.land/0.56.0/Configuring/Advanced-and-Cool/Permissions/)
for upstream concepts. This guide checks HyprShelld's actual controls and
0.56.2 behavior; the linked wiki snapshot is 0.56.0.
