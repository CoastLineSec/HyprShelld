# Appearance

[User guide](index.md) · [Desktop](desktop.md)

Start in **Settings → Appearance**. Choose a control style, pick a palette, then try the result in a bar panel or the Calendar. These preferences work with your existing Hyprland configuration.

The first page lets you switch modes, match wallpaper colors, choose an accent and change the connected frame. Open **Colors** for individual overrides. Your saved colors and placements continue to take priority over new defaults.

First-party applications use their own light and dark artwork. With the HyprShelld palette each app has its own highlight color. Choosing another primary color brings the apps together under that accent. Other desktop environments can use the installed light icon as a fallback.

## Preview your desktop

The Light and Dark thumbnails use the wallpaper assigned to the display containing Settings. Automatic shows both sides of the pair. **Bar & dock** shows more of the image. Move Settings to another monitor to inspect that display. With rotation, the preview uses the last image accepted by the wallpaper service. It never advances the rotation. An unavailable or unmanaged image leaves a palette background.

Try a color, font, icon theme or layout change to see its effect. An **Unsaved preview** can include valid drafts from other pages. Discard a draft on its own page to return to the saved value. Quick controls that normally apply immediately still do so.

The checkmark identifies your saved mode. When you choose **Automatic**, the label also shows which mode is in use. A custom accent has its own checked swatch. **Preview** identifies a draft and **Custom** shows a saved color. Press Enter on that swatch to open **Colors**.

Open **Bar & dock → Frame settings** to adjust the frame. Use **Alt+Left** to return to the previous page or **Ctrl+F** to search. If window settings are unavailable, the compact notice leaves the shell controls accessible. **Refresh** checks the window settings again.

The desktop miniatures represent window borders, gaps and opacity with sample windows. Widget symbols occupy their configured regions without starting the widgets. Shadows and blur are approximations. The interactive layout and widget demonstrations use example activity so you can explore behavior without opening your own windows or messages.

## Share light and dark mode with applications

Open **Settings → Appearance → All appearance settings**. Under **Application themes**, turn on **Share the shell’s color mode**. Sharing is off by default.

- Choose **Light** or **Dark** to share that preference. With **Automatic**, a custom schedule or Night Light shares the mode when the schedule is ready. Previews and fallback colors stay in the shell.
- **Automatic · Desktop** always follows the desktop. If the desktop has **No preference**, the shell falls back to Dark and an application may choose Light. Select a fixed mode or a schedule to let the shell make the choice.
- In Chromium, select **Device** under **Appearance**. A manual browser choice or a website’s own theme can still take priority.

Check **Desktop preference** and the sync status. Sharing needs a writable color scheme from `gsettings-desktop-schemas` and a working GTK Settings portal on Hyprland. On Arch, use `dconf` for persistent user settings. Sharing leaves portal routing, browser profiles and Hyprland dialogs alone.

If you change the desktop preference elsewhere, sharing pauses. Choose **Use shell mode** to resume with that preference as the new recovery point. Turning sharing off leaves the current desktop setting in place. **Restore preference** returns to the previous value, including an unset preference, while the last value written by the shell remains unchanged.

## Choose a control style

Open **All appearance settings**. Select a preview under **Control style** or use the arrow keys while a preview has focus.

| Style | Controls across HyprShelld | Inside Settings |
| --- | --- | --- |
| **Simple** (default) | Soft corners and filled switches | A soft sidebar highlight, relaxed groups and filled tabs |
| **Fluid** | Rounded buttons, subtle highlights and wider switch handles | An inset sidebar, an accent pill for the current page, tinted cards and rounded tabs |
| **Structured** | Defined fields and slim switches with On and Off labels where space allows | A line beside the current page, distinct control rows and underlined tabs |
| **Precise** | Fine outlines, compact switches and distinct hover borders | Tighter spacing, smaller headings and outlines around the current page, groups and tabs |

Try the same slider in each style. Simple fades, Fluid adds a slight spring to dialogs, Structured uses faster transitions and Precise responds immediately. **Reset** returns to Simple while keeping your colors, fonts and desktop layout. [Keyboard navigation and motion](desktop/typography.md).

## Give the desktop a palette

[Choose colors](colors.md) or generate them from your [wallpaper](wallpaper.md). Set light and dark times yourself or [switch at sunset](appearance-automation.md). The same mode controls both the palette and any wallpaper set to **Follow appearance**.

## Shared fonts and icons

Open **Appearance → Text & accessibility**. Choose an installed font and icon theme, then **Save typography and icons**. The next lock screen uses your choices. [Check missing fonts or restore defaults](desktop/typography.md#shared-fonts-and-icons).

## Hyprland dialogs

The share picker and Hyprtoolkit authentication dialogs follow your saved choices. Polkit window corners follow normal windows. [Test a dialog or restore personal settings](desktop/typography.md#hyprland-dialogs).

## Change how windows look

With a [managed Hyprland configuration](getting-started.md#before-managing-hyprland), adjust [borders, spacing and corners](desktop/window-borders.md), [shadows, blur and dimming](desktop/window-effects.md) or [animation curves](desktop/animations.md). Visuals and Animations share a draft. Review both before choosing **Save & apply**.

## Restore the last working configuration

If activation fails, check [save and recovery options](desktop/appearance-recovery.md). **Restore last working configuration** affects all managed compositor settings, including pending display and input changes.
