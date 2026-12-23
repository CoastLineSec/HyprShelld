# Window and layer rules

[User guide](index.md) · [Hyprland](hyprland.md)

Use **Settings → Windows & workspaces → Rules** to give an app its own
placement, focus or appearance. Choose **Window Rules** for apps and
**Layer Rules** for surfaces such as bars and launchers. To put a whole
workspace on one display, use [Workspace Rules](hyprland/workspace-rules.md).

## Place an application on a workspace

First find the app's window class. Run the following in a terminal and
locate your window. Review the output before sharing it because titles can
contain document names or addresses.

```sh
hyprctl clients
```

For a browser reporting the class `firefox`, try this example.

1. Choose **Window Rules → Add window rule**. Name it `Browser on workspace 3`.
2. Under **Identity matchers** check **Window class** and enter `^firefox$`.
   Substitute your actual class. [Write a precise match](hyprland/window-rules.md)
3. Under **Placement effects** check **Move to workspace** and replace
   `unset` with `3`. Enable **Move without switching** to stay where you are.
4. Turn on **Rule enabled**, select **Done** and choose **Save & apply**.
5. Open a **new** browser window. Placement runs when a window appears.
   Already open windows stay where they are.

For a small utility window, try **Set floating** and **Center window**
with both values on. Keep the matcher narrow, especially when changing
which windows receive input or focus.

## If a rule seems to do nothing

Check that the rule is enabled and all its matchers apply to the **same**
window. Later matching rules can replace earlier effects. Put specific
exceptions last and check [custom Lua](custom-lua.md) for overrides.

Both tabs save together. Even disabled rules need a unique name within
their tab, one matcher and one effect. **Discard draft** returns to the
saved lists. **Reset to defaults** clears both lists if saved.

[Match and style windows](hyprland/window-rules.md) · [Style a bar or launcher](hyprland/layer-rules.md) · [Recover after a failed change](displays.md#status-and-recovery-messages)
