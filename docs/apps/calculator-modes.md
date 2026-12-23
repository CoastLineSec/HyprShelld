# Angles, units and binary numbers

[User guide](../index.md) · [Calculator](../calculator.md)

| Shortcut | Mode | Try it |
| --- | --- | --- |
| **Ctrl+2** | Scientific | Compare degrees with radians. |
| **Ctrl+3** | Convert | Send a converted value back to Standard. |
| **Ctrl+4** | Programmer | Interpret the same bits as different numbers. |

## Scientific calculations

Switch between Scientific and Standard with **Ctrl+2** and **Ctrl+1**. Both modes use the same expression. Choose **DEG** for degrees or **RAD** for radians. For example, `sin(30)` in degrees and `sin(pi/6)` in radians both give **0.5**.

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

## If an expression fails

Use explicit multiplication and parentheses around negative bases. Calculator keeps expressions available for correction if they exceed 1,024 characters or nest too deeply. If History warns that a saved list could not be read, Calculator leaves that file untouched.
