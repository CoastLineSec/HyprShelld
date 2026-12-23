# Match and style windows

[User guide](../index.md) · [Rules](../rules.md)

## Write a precise pattern

Start with the class from `hyprctl clients`. Add a title or state only when
you need a narrower match. **Initial class** and **Initial title** use
the values at launch, which helps when the title changes afterward.

Patterns use RE2 and match the whole value. Enter them without quotes or
slash delimiters. Use a single backslash before a literal dot.

- `^org\.example\.Notes$` matches that exact class.
- `^(firefox|org\.mozilla\.firefox)$` accepts either class.
- `.*Meeting.*` finds Meeting anywhere in a title.
- `negative:.*Private.*` excludes titles containing Private.

Patterns can contain up to 512 characters. A syntax error leaves your draft
available to correct. If your rule has an old **Namespace** matcher, remove
it and add a supported matcher before enabling the rule. Hyprland ignores
Namespace for ordinary windows, which can make a rule apply too widely.

For **Workspace**, enter the full selector, such as `3`, `name:work` or
`special:scratchpad`. To match only tiled windows, include **Floating state**
with **Value** off. Clearing its checkbox ignores floating state.

## Pick an effect

| Goal | Choice |
| --- | --- |
| Move a new window | **Move to monitor** with `DP-1` or `current`, or **Move to workspace** with `3` or `next` |
| Float at a fixed size | **Set floating** and a numeric width and height in **Placement effects** |
| Prevent idle during a movie | **Idle inhibition → While fullscreen** |
| Mark a utility | **Change window tag** with `+utility` to add or `-utility` to remove |
| Remove glow or wobble | **Disable glow** or **Disable wobble** on 0.57.2 |

Use **Window opacity** to choose an active value from 0 to 1. Inactive and
fullscreen states use that value unless you set their own. Enable their
respective override switches for exact values. Otherwise opacity can multiply
with other settings.

For **Border gradient**, enter one to ten colors in uppercase `0xAARRGGBB`
order. For example, `0xFF00E5CF` is opaque turquoise.

Save and open a new window to test placement. Appearance and focus effects
can also change as existing windows gain or lose focus. If you request
**Exclude from screen sharing**, verify the result in your actual capture
app before sharing anything private.
