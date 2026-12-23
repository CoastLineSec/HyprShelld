# Style a bar or launcher

[User guide](../index.md) · [Rules](../rules.md)

Layer surfaces identify themselves by namespace. Open the bar or launcher
and inspect its namespace while it is visible.

```sh
hyprctl layers
```

## Try a blur rule

1. Open **Rules → Layer Rules → Add layer rule** and give it a unique name.
2. Include **Layer namespace**. For a surface reporting `hyprshelld:bar`,
   enter `^hyprshelld:bar$`. Use the actual namespace you found.
3. Enable **Blur behind surface**. To affect its popups too, include
   **Blur popups**. An opaque background can hide the effect.
4. Check **Rule enabled**, choose **Done** and **Save & apply**.
5. Check the surface against a detailed background. Adjust **Blur alpha
   threshold** between 0 and 1 to exclude low-opacity areas.

To change how a surface appears, choose **Animation style** and try
**Slide**, **Pop in** or **Fade**. Moving a rule down the list changes
which matching effect wins. **Rule order value** controls surface ordering
separately.

## Keep the lock screen private

Leave **Above-lock level** at **Level 0**. Level 1 allows a surface to
appear over the lock screen. Level 2 also allows interaction. Use a narrow
namespace and verify the actual result if you change this setting.

**Exclude from screen sharing** requests exclusion from Hyprland. Verify
it in each capture workflow before relying on it.

## Undo a rule

Turn off **Rule enabled** and save to keep the rule for later. Removing
it and saving deletes it from your list. A reset also clears Window Rules
but keeps the shell's built-in [wallpaper](../wallpaper.md) transition rules.
