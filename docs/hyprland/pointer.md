# Mouse, touchpad and cursor

[User guide](../index.md) · [Input](../input.md)

Open **Input → Global**. Change one behavior at a time, choose **Save &
apply** and try it in an app. To affect a single mouse or touchpad, use
[Device profiles](devices.md).

## Make movement predictable

Start with **Pointer sensitivity** at 0. Choose **Flat** for a constant
response or **Adaptive** for acceleration. If both controls are disabled,
turn off **Raw cursor movement**. Hyprland then uses your saved settings
again. **Pointer rotation** turns movement clockwise on supported devices.

For left-handed use, switch primary and secondary buttons. For middle-click
paste, remember that disabling it affects the next time an app tries to set
the primary selection.

## Adjust scrolling

Mouse and touchpad have separate **Natural scrolling** and **Scroll speed**
controls. Try 1.0 first. On a touchpad, reversing horizontal or vertical
movement changes pointer motion independently.

- Select **Two-finger**, **Edge** or **Button scrolling** for a supported
  device. Button 0 uses the device default. **Keep button scrolling active**
  lets you release the button.
- If an app misses wheel events, check **High-resolution wheel compatibility**.
  The default translates events when needed.
- On 0.57.2, choose custom acceleration in **All Hyprland options → Input &
  Gestures**. For `input:scroll_points` enter a positive step followed by
  at least two speeds, such as `0.5 0 0.5 1`. Check the curve preview.

## Tap, click and drag

Enable **Tap to click** to choose the tap button order. **Click with
fingers** separately maps physical presses with one, two or three fingers
to primary, secondary or middle click. For **Drag lock**, enable both
**Tap to click** and **Tap and drag**. Multi-finger drag works independently.

## Keep track of the cursor

If the cursor disappears, check the separate hide switches for keyboard,
touch and tablet input. Touch hiding starts enabled. Move the mouse again
if the first movement doesn't reveal it. A timeout of zero disables only
inactivity hiding.

**Edge padding** keeps the pointer away from outside edges where possible.
**Remember position in each window** changes where a requested jump lands.
**Suppress ordinary pointer jumps** still allows forced movement, including
a return to the last physical mouse position after other input when enabled.

[Change which window receives focus](../windows-layout.md)
