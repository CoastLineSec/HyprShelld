# Window and Layer Rules

[User guide](index.md) · [Settings basics](settings.md)

Use **Settings → Rules** for exceptions to your normal window behavior: place
an application on a particular workspace, float a utility window, adjust its
opacity, or style a layer-shell panel. **Window Rules** targets application
windows; **Layer Rules** targets surfaces such as bars, launchers, and wallpapers.

To change a workspace's layout or display assignment, use
[Workspaces → Workspace Rules](workspaces.md#create-a-workspace-rule).
To change all windows, start with [Windows & Layout](windows-layout.md) or
[Appearance](appearance.md).

This page requires [managed Hyprland configuration](displays.md). If it is
unmanaged, select **Review takeover in Displays** and review that separate
decision first. Custom `user-custom.lua` loads after managed rules and can
override them. There is no match preview or window-selection picker in this
editor; verify a narrow rule against the real application.

## Work with the combined draft

Both tabs share one draft. Adding, editing, enabling, disabling, removing, or
moving a rule changes that draft, not the running desktop.

1. Choose **Window Rules → Add window rule** or **Layer Rules → Add layer rule**.
2. Replace the rule name with a descriptive, unique name, such as
   `Browser on workspace 3`.
3. Select at least one matcher checkbox and enter its value.
4. Select at least one effect checkbox and configure it.
5. Review the scope, then turn on **Rule enabled**.
6. Select **Done** or **Back to rules**, then **Save & apply**.

**Done** closes the editor without saving. New rules start disabled with a
generated name and empty matcher/effect sets; they do not begin as a broad,
active rule. Complete every rule before saving, even disabled ones. Names must
be nonempty, at most 256 characters, and unique within their tab. Each tab
accepts up to 4096 rules.

The checkbox labeled with a field's name includes or removes that field.
For a Boolean field, the nested **Value** switch sets On or Off. Included Off
is explicit `false`; clearing the outer checkbox removes the field entirely.
For example, **Floating state → Value: Off** matches non-floating windows;
it does not mean “ignore floating state.”

Use **Edit** to reopen a rule. **Move up** and **Move down** change its position;
**Remove** or the editor's **Remove from draft** removes it locally. A disabled
rule retains its values and order. Renaming or moving a rule keeps its internal
identity automatically.

**Discard draft** restores both saved collections. **Reset to defaults** prepares
empty Window and Layer Rule lists; it does not reset only the current tab, and
does not change the desktop until you save.

## Match windows

All effective matchers in one rule must match the same window. Begin with the
application's class and add a title or state only when you need a narrower rule.

The following read-only commands can help identify a window:

```sh
hyprctl activewindow
hyprctl clients
```

They report application identities and titles from the running session.
Review their output before sharing it; titles may contain private document
names or page addresses. Copy the reported class, not a desktop-entry filename
or the application's display name.

### Identity and state

| Matcher | What to enter or select |
| --- | --- |
| **Window class**, **Window title** | RE2 patterns for the current class or title. |
| **Initial class**, **Initial title** | Patterns for the identity captured when the window appeared. Useful when titles change later. |
| **Window tag** | One tag token, not a regular expression. |
| **Content type pattern** | A pattern such as `^game$` or `^(photo\|video)$`. This matches content reported by the application. |
| **XDG tag pattern** | A pattern for the application's XDG tag, if it supplies one. |
| **XWayland window**, **Floating state**, **Fullscreen state**, **Pinned state**, **Focus state**, **Grouped state**, **Modal state** | Include the field, then select On to require that state or Off to exclude it. |
| **Internal fullscreen mode**, **Client fullscreen mode** | **None**, **Maximized**, or **Fullscreen**. Internal state and the state reported to the client are separate. |
| **Workspace** | An exact selector such as `3`, `name:work`, `special`, or `special:scratchpad`. |

Hyprland ignores Namespace for ordinary windows, so a rule could affect more
windows than intended. Settings excludes this matcher from new Window Rules. Use a
class/title matcher for windows and **Layer namespace** for layer surfaces.

If a saved Window Rule already contains Namespace, Settings shows its exact
pattern read-only with a warning. Remove that matcher and choose a supported
matcher, or disable or remove the rule. Saving unrelated changes preserves
the existing record; it does not repair an enabled rule automatically. An
enabled rule retaining Namespace cannot be edited while it stays enabled.
A disabled rule can keep the old pattern while you edit its other fields, but
cannot be re-enabled until you remove Namespace. The pattern itself cannot be
changed or added again.

Workspace numbers must be 1–2147483647. Names follow the
[Workspace Rule name restrictions](workspaces.md#choose-an-exact-target);
here you enter the full `name:` or `special:` selector yourself.
`special` selects the unnamed special workspace, not every named scratchpad.
The editor does not accept range or compound workspace selectors.

### Write a precise pattern

Patterns match the entire value, not just a substring:

| Intention | Pattern example |
| --- | --- |
| One exact class | `^org\.example\.Notes$` |
| Either of two exact classes | `^(firefox\|org\.mozilla\.firefox)$` |
| A title containing a word | `.*Meeting.*` |
| Exclude a matching value | `negative:.*Private.*` |

Enter patterns directly, without Lua quotes or slash delimiters. A literal dot
needs one backslash in the Settings field: `\.`. Replace example classes
with identities actually reported by your applications.

Pattern fields accept up to 512 characters. The final save checks RE2 syntax
before replacing saved settings; malformed patterns leave the draft intact
with an error. RE2 is not JavaScript regular-expression syntax. A valid
pattern proves syntax, not that an application matches it.

## Place an application on a workspace

For a browser that reports class `firefox`, for example:

1. Add a Window Rule and name it `Browser on workspace 3`.
2. Under **Identity matchers**, include **Window class** and enter `^firefox$`.
3. Under **Placement effects**, include **Move to workspace** and replace its
   initial `unset` target with `3`.
4. Turn on **Move without switching** if the launch should not switch your
   view to that workspace.
5. Enable the rule, return to the list, and select **Save & apply**.
6. Open a new browser window to check placement. Save your work before closing
   any existing window.

Placement is evaluated when a new window appears; saving the rule is not an
instruction to move every already-open window. To assign workspace 3 to a
particular display as well, add a [Workspace Rule](workspaces.md).

For a small utility window, use a similarly narrow class matcher, then include
**Set floating** and **Center window**, both with **Value** On. Avoid including
contradictory placement effects such as Set floating and Set tiled in the same
rule.

## Apply Window Rule effects

The editor groups its supported effects into these cards:

| Card | Available effects |
| --- | --- |
| **Placement effects** | Floating, tiled, fullscreen, maximized, centered, pseudo-tiled and pinned state; internal/client fullscreen pair; position, size, monitor and workspace targets. |
| **Focus and input effects** | Initial focus, input allowance, focus on activation, focus blocking, pointer-follow exclusion, persistent focus, pointer confinement, shortcut inhibition. |
| **Appearance effects** | Corner radius/power, border size/gradient, active/inactive/fullscreen opacity, decorations, surrounding dimming, animation/blur/dimming/shadow disablement, opaque and X-ray treatment, unfocused rendering, RGBX and nearest-neighbor scaling. |
| **Behavior effects** | Suppressed events, content classification, closing delay, Scrolling column width, mouse/touchpad scroll factors, animation style, idle inhibition, tags, size limits/memory, aspect ratio, maximum-size hints, fullscreen synchronization, immediate presentation, screen-sharing exclusion, VRR/automatic HDR disablement and tone mapping. |

On Hyprland 0.57.2, **Disable glow** and **Disable wobble** apply to just
the matching windows. Under **Behavior effects**, **Block app-initiated drags**
prevents an application from requesting a window drag through its own title bar.

### Targets and numeric values

**Move to workspace** accepts an exact numeric/named/special selector, or
`previous`, `previous_per_monitor`, `next`, `empty`, or `unset`.
**Move to monitor** accepts a connector such as `DP-1`, `desc:` followed by an
exact description, `current`, `left`, `right`, `up`, `down`, a nonnegative
monitor ID, a relative target such as `+1` or `-1`, or `unset`.
The explicit **Move without switching** choice is retained with each target.
`unset` clears a previous target; it does not choose a display or workspace.

Position and size fields take exact numeric X/Y or width/height pairs, not
Lua expressions, percentages, or cursor-position formulas. Each component
accepts −1000000 through 1000000. Use sensible positive dimensions for ordinary
sizes; acceptance by the editor is not a guarantee of useful geometry.

**Corner radius** accepts 0–20, **Rounding power** 1–10, **Scrolling column
width** 0–1, and mouse/touchpad scroll factors 0.01–10. **Delay closing** is
in milliseconds, from 0 to 2147483647. **Content type** offers **None**,
**Photo**, **Video**, and **Game**; **Idle inhibition** offers **Never**,
**Always**, **While focused**, and **While fullscreen**. **Tone mapping**
offers **On**, **Off**, **Clamp**, and **Limited**.

Decimal fields retain finite values within their range without forcing them
onto slider steps. **Border size** accepts canonical whole numbers from
−9007199254740991 through 9007199254740991. Use `0`, `2`, or `-1` notation:
plus signs, leading zeros, negative zero, fractions, exponents, surrounding
spaces, and overflow are rejected.

### Opacity, gradients, and animation

Include **Window opacity**, then choose **Active opacity**. **Set inactive
opacity** and **Set fullscreen opacity** add their own values. Each ranges
from 0 to 1 and has a separate **Override … opacity** switch. Without an
override, opacity combines with other applicable opacity settings; use the
override when you want that value to be exact instead of multiplied.
When a separate inactive or fullscreen value is not included, that state uses
the active numeric value, with its own override choice.

**Border gradient** accepts one to ten colors in order, in uppercase
`0xAARRGGBB` form, plus an angle from −3600 to 3600 degrees. For example,
`0xFF00E5CF` is opaque turquoise: the first byte is alpha. Use **Add color**
and each color row's remove action to adjust the list. This is a rule-specific
literal gradient, not a Colors palette role or a shared shell-border setting.

**Animation style** offers **Default**, **Slide**, **Pop in**, **GNOME**, or
**GNOME down** for windows. Slide can specify a direction; Pop in can
specify a size percentage from 0 to 100. It chooses a built-in style, not
a custom curve or an arbitrary animation string.

**Suppress events** requires at least one selected event when included:
fullscreen, maximize, activate, activate-focus, fullscreen-output, or X11
configure-request. It does not accept an empty selected list.

For **Change window tag**, use `+utility` to add a tag or `-utility` to remove
it. A bare `utility` token toggles that tag; it does not replace every other
tag on the window. Prefer explicit add/remove forms when composing rules.

### Rule order and when effects take effect

Managed rules are evaluated in their saved order. Later matching rules can
replace earlier values for the same effect, so put broad defaults before
narrow exceptions. Reordering a rule does not change which fields it includes.

Initial placement effects—such as floating, size, monitor/workspace assignment,
initial focus, closing delay, and starting Scrolling width—apply when a window
appears. Open a new window to check them. Dynamic effects such as border,
opacity, blur, and focus policy can be reevaluated for existing windows as
their matching state changes. Applying the configuration does not mean every
effect retroactively replays a window's launch.

Use caution with **Block focus**, **Allow input**, **Confine pointer**, and
**Stay focused**: broad rules can make ordinary interaction difficult.
**Exclude from screen sharing** is compositor behavior, not a general privacy
barrier against every screenshot or capture tool. Verify your actual capture
workflow before relying on it.

## Match and style layer surfaces

Layer-shell bars and launchers are not ordinary application windows.
To inspect their namespaces without changing the session, run:

```sh
hyprctl layers
```

Add a Layer Rule, include **Layer namespace**, and enter a narrow RE2 pattern
for the reported namespace. For example, `^hyprshelld:bar$` targets that exact
bar namespace. Do not assume the executable name is the namespace. The same
full-value matching and save-time validation described above applies.

| Effect | Use |
| --- | --- |
| **Disable animation** | Disable the compositor animation for matching layer surfaces. |
| **Blur behind surface**, **Blur popups** | Apply blur to the surface or its popups. An opaque surface may hide the result. |
| **Blur alpha threshold** | Exclude low-alpha pixels from blur; accepts 0–1. |
| **Dim around surface** | Dim surrounding content. |
| **X-ray blur** | Select X-ray blur behavior. |
| **Animation style** | **Default**, **Slide**, **Pop in**, or **Fade**, with the applicable direction/percentage choices. |
| **Rule order value** | Set the signed layer ordering value; distinct from this rule's position in the list. |
| **Above-lock level** | **Level 0**, **Level 1**, or **Level 2**; see the warning below. |
| **Exclude from screen sharing** | Request compositor screen-sharing exclusion for the surface. |

**Rule order value** uses the same signed safe-integer bounds and ordinary
decimal notation as Window Rule border size. Its ordering effect depends on
the layer-shell arrangement; moving the rule up or down instead changes which
matching rule value wins.

Leave **Above-lock level** at **Level 0** unless you deliberately want a surface
visible over the lock screen. Level 1 allows rendering above it; Level 2 also
allows interaction there. Exposing a launcher or other interactive surface
while locked can undermine your intended lock-screen boundary.

HyprShelld's wallpaper transition rules are generated separately. Resetting
the user Layer Rules does not remove that integration. Custom rules may still
interfere with wallpaper presentation; see [Wallpaper](wallpaper.md).

## Save, conflicts, and recovery

**Save & apply** validates and saves both ordered collections together while
preserving other compositor settings, then attempts to activate reloadable
changes. If other saved settings need a fresh session, they are prepared for
the next normal sign-in, not activated by automatically restarting Hyprland.
Check the status before assuming the whole saved configuration is active;
see [saving compositor changes](settings.md#save-changes).

The sidebar shows **Unsaved** for a local draft. If another compositor page
or Settings window saves a newer configuration, **Review** appears and both
draft collections remain intact. **Load current settings** explicitly replaces
them with saved values; there is no silent merge.

When the page cannot validate its settings definitions or saved configuration,
it becomes read-only and shows the error. Other pages may still be readable.
A service outage, read-only configuration, display test, shared visual-setting
change, or another compositor operation can also temporarily lock editing.
Use **Refresh** after the cause is resolved; do not edit service-owned JSON
or generated Lua to bypass a rejected rule.

If Save succeeds but activation fails, **Retry apply** retries the saved
configuration, including pending settings from other compositor pages.
**Restore last working configuration** asks for confirmation because it can
replace all pending compositor settings, not only rules. It is not an undo
button for a single rule or for first-time takeover. See
[configuration recovery](troubleshooting.md#configuration-recovery-messages).

### Troubleshoot a rule

- **Save is unavailable:** check every rule in both tabs. Even a disabled rule
  needs a unique name, one complete matcher, and one complete effect.
- **Save reports a pattern error:** correct the RE2 expression, then retry.
  No saved configuration is replaced by a pattern-validation failure.
- **Too many windows match:** narrow the class/title pattern, check state
  switches, and remove reliance on the unsupported Window Namespace matcher.
- **A new placement rule seems ignored:** test a newly opened window and use
  its actual initial class/title. Existing windows are not automatically moved.
- **An effect disappears or differs:** check later matching rules, relevant
  global settings, whether the effect applies to that window state, and
  custom Lua loaded after the managed configuration.

## Related guides

[Workspaces](workspaces.md) · [Windows & Layout](windows-layout.md) ·
[Appearance](appearance.md) · [Displays](displays.md)

For compositor background, see the official
[Window Rules](https://wiki.hypr.land/configuring/core/rules/window-rules/) and
[Layer Rules](https://wiki.hypr.land/configuring/core/rules/layer-rules/) guides.
The wiki defaults to latest git; select your version before using examples.
HyprShelld uses a bounded subset: the editor does not offer arbitrary Lua
expressions, commands, plugin effects, group-rule mini-languages, fullscreen
mode 3, or general workspace-selector expressions.
