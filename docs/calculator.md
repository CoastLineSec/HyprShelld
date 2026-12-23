# Calculator

Open **Calculator** from the launcher or run `hyprshelld-calculatord`. If it is disabled, enable it under **Settings → Components → Shell Applications**. Calculator runs locally and closes with its window.

## Calculate and copy

Type an expression or use the keypad. Edit anywhere with the arrow keys, selection, Backspace and Undo. The result updates as you type. Press **Enter** or **=** to finish. A following operator continues from the displayed result. Type a digit to start again. **AC** or **Esc** clears the calculation.

Use **Copy** or **Ctrl+C** with no selection to copy the number into Notepadd or another application. With text selected, **Ctrl+C** copies the selection. **Ctrl+V** pastes a single line into the editor.

- `(12.5 + 7.5) * 3` gives **60**. Use explicit multiplication between parentheses.
- `200 + 10%` gives **220**. Adding or subtracting a percentage changes the preceding subtotal. `200 * 10%` gives **20**.
- `sqrt(81)` gives **9**. Use **x²**, **√x**, **1/x** or **±** on the selection or the last number.
- `2^3` gives **8**. Use parentheses around a negative base. `1.5e3` means **1,500**.

The keypad follows your decimal separator. Omit thousands separators. Decimal arithmetic uses exact fractions until a result needs rounding. Results show up to 16 significant digits by default. **≈** marks an approximate result and is omitted when copying. Expressions are limited to 1,024 characters. Calculator rejects overly large or deeply nested operations and leaves the expression available for correction.

## Reuse a number

**MS** stores the displayed result in memory. **M+** adds to it, **M−** subtracts from it and **MR** brings the number back into the editor. **MC** clears memory. Closing Calculator also clears memory.

Open **History** or press **Ctrl+H** to see up to 100 completed calculations, newest first. Choose an expression to edit it again, reuse just the result, or copy it. Remove individual entries or confirm **Clear all** to remove them all.

History starts fresh each session. Turn on **Keep history after closing** to save the current list and future calculations locally. Turning it off deletes the saved list and keeps the entries in the open window until you clear them or close Calculator. If Calculator cannot read the saved file it leaves that file alone and shows a warning in History.

## Scientific calculations

Choose **Scientific** or press **Ctrl+2** for the extra keys. **Ctrl+1** returns to Standard. Both modes use the same expression. Choose **DEG** for degrees or **RAD** for radians. For example, `sin(30)` in degrees and `sin(pi/6)` in radians both give **0.5**.

- Use `sin`, `cos`, `tan` and their inverses `asin`, `acos`, `atan`. Angles apply in both directions.
- Use `log(100)` for a base-ten logarithm, `ln(e)` for a natural logarithm and `exp(2)` for e squared.
- Enter `pi` or `π` for the circle constant. Write multiplication explicitly, as in `2*pi`.
- Try `abs(-8)`, `cbrt(-27)`, `9^0.5` or `5!`. Factorials accept whole numbers from 0 to 1,000.

Choose **10**, **16** or **34 digits** to change the number of significant digits. Calculator remembers precision and angle settings even if history is off. **Edit** in History restores the original settings along with the expression. **Use result** keeps your current settings.

## Convert units

Choose **Convert** or press **Ctrl+3**. Choose a measurement, set **From** and **To**, then enter one number. For example, select **Temperature**, Celsius and Fahrenheit, and enter **20** to see **68**. **Swap units** or **Ctrl+S** reverses the unit pair and keeps the entered amount.

**Use calculator result** brings in the current calculation. **Copy** copies just the converted number. **Use in calculator** or **Enter** sends it back to Standard for more arithmetic. Conversions leave your calculation history alone.

Conversions work offline for length, temperature, mass, area, volume, speed, time, energy, power, pressure, data and angles. Check the unit labels carefully. A decimal megabyte (MB) contains 1,000,000 bytes, while a binary mebibyte (MiB) contains 1,048,576.

## Work with integers and bits

Choose **Programmer** or press **Ctrl+4**. Set a word size of 8, 16, 32 or 64 bits and choose signed or unsigned decimal. The same bits are shown as hexadecimal, decimal, octal and binary. For example, hexadecimal **FF** in 8 bits is **255** unsigned and **−1** signed. Choose another base on a result row to convert both inputs. Copy the representation you need directly from its row.

Use **AND**, **OR**, **XOR** or **NOT** to change bits. Shift counts are decimal, starting at zero and ending one below the word size. A right shift in signed mode extends the sign bit. Addition, subtraction, multiplication and left shifts keep only the selected number of bits, so adding 1 to an unsigned 8-bit 255 gives 0.

**Use in calculator** transfers the full decimal integer. Select **34 digits** in Standard to display every digit of large 64-bit results.

Press **Enter** or **=** to continue with the result. **Esc** clears the inputs. Open **Edit bits** to toggle individual bits, with the highest bit first.
