# Calculator

Open **Calculator** from the launcher or run `hyprshelld-calculatord`. If it is disabled, enable it under **Settings → Components → Shell Applications**. Calculator runs locally and closes with its window.

## Calculate and copy

Type an expression or use the keypad. Edit anywhere with the arrow keys, selection, Backspace and Undo. The result updates as you type. Press **Enter** or **=** to finish. A following operator continues from the displayed result. Type a digit to start again. **AC** or **Esc** clears the calculation.

Use **Copy** or **Ctrl+C** with no selection to copy the number into Notepadd or another application. With text selected, **Ctrl+C** copies the selection. **Ctrl+V** pastes a single line into the editor.

- `(12.5 + 7.5) * 3` gives **60**. Use explicit multiplication between parentheses.
- `200 + 10%` gives **220**. Adding or subtracting a percentage changes the preceding subtotal. `200 * 10%` gives **20**.
- `sqrt(81)` gives **9**. Use **x²**, **√x**, **1/x** or **±** on the selection or the last number.
- `2^3` gives **8**. Powers take whole-number exponents. `1.5e3` means **1,500**.

The keypad follows your decimal separator. Omit thousands separators. Decimal arithmetic uses exact fractions until a result needs rounding. Results show up to 16 significant digits. **≈** marks an approximate result and is omitted when copying. Expressions are limited to 1,024 characters. Calculator rejects overly large or deeply nested operations and leaves the expression available for correction.
