# Create a keyboard mode

[User guide](../index.md) · [Shortcuts](../keyboard-shortcuts.md)

A *submap* gives familiar keys different jobs temporarily. For example, enter
a resize mode with Super+R, use the keys you've assigned to resize the window,
then press Escape to return to your usual shortcuts.

## Give the mode an exit first

1. In **Shortcuts & Submaps → Submaps**, choose **Add Submap**. Name it
   `resize` and leave **Reset target** at **Stay in submap**.
2. On **Shortcuts**, add a binding in `resize`. Use `Escape` with no
   modifiers. Give it the description `Leave resize mode`.
3. Choose **Hyprland action → Submap**. Enter `{"name":"reset"}`,
   then **Apply Arguments → Done**.
4. Add a **Global** binding with an unused key such as Super+R. Use the same
   action with `{"name":"resize"}`. Apply the arguments and give it a description.
5. Add a binding in `resize` for `Right` with no modifiers. Choose
   **Hyprland action → Window Resize** and apply `{"x":100,"y":0,"relative":true}`.
   Give it a description and choose **Done**.
6. **Save Shortcuts** and check the status. After the next sign-in test
   entry and Escape first. Then try the Right arrow inside the mode.

Choose **Global** as the reset target for a one-action mode. A named target
passes control to another submap. An explicit switch takes precedence.
Reset targets cannot form a loop. The name `reset` is reserved.

## Refine the trigger

Use **Input devices (optional)** to include or exclude exact device names
separated by commas. Hyprland 0.57.2 also accepts shared [device tags](devices.md).
Clear the field to remove the filter.

- **Universal** makes a binding available across modes. **Transparent**
  continues checking lower-priority bindings.
- **Click** and **Drag** each require **On release**. Pick one. **Repeat**
  conflicts with release, click, drag and long press.
- On 0.57.2, **Mouse handling** needs a separate button selection and
  excludes repeat, locked and release. **DPMS** affects every display.
  **Force Idle** may lock or suspend even during playback. Both actions
  have a half-second delay.
- Leave **Locked**, **Ignore inhibitor** and **Input capture** off unless
  you explicitly want the shortcut available in those circumstances.

## Rename or remove a mode

Renaming updates its bindings, entry actions and reset targets. To remove a
mode, first reassign or remove references, including disabled ones. An
enabled mode needs at least one enabled shortcut. Settings accepts up to
256 submaps and 2,048 user shortcut records.
