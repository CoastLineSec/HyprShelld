# Generate a palette from wallpaper

[User guide](../index.md) · [Colors](../colors.md)

Open **Settings → Appearance → Colors**.

## Use colors from a wallpaper

1. Set **Generate colors from** to **Wallpaper**.
2. Select the **Color-source image** for your palette.

   | Option | Image used for the palette |
   | --- | --- |
   | **Configured default** | The default assignment saved in Wallpaper settings. |
   | **Configured display** | The saved assignment for the exact connector you enter, such as `DP-1`, or that display's normal default fallback. It does not follow the focused display. |
   | **Choose images** | The originals selected with **Choose light image…** and **Choose dark image…**. Choose both. The same image may be used for both modes. |

3. Wait for analysis and inspect both previews. Use **Analyze source images**
   to refresh the draft preview when needed.
4. Choose **Save colors**.

All monitors share one palette pair. A single wallpaper generates both palettes from that image.
A light/dark assignment uses each mode's original image. Saving Colors does not
change the assignments in [Wallpaper settings](../wallpaper.md).

Static and light/dark sources work with wallpaper management off. For a
**Folder rotation** assignment, Colors instead needs the original image last
accepted by the running wallpaper controller for that saved assignment. Both
palettes derive from that selected original. It does not analyze the folder or
start the shell to obtain a selection. Until a matching selection is available,
the existing usable palette is retained and the source status explains why.
Use **Choose images**, a preset or custom colors if you want to work independently
of the running rotation.

## Image requirements and privacy

Check that your PNG or JPEG originals meet each size limit.

- 32 MiB per file
- 32 megapixels when decoded
- 16,384 pixels on either axis.

Analysis respects image orientation and converts tagged images to sRGB.
Untagged images are treated as sRGB. Fully transparent pixels are ignored and
partially transparent pixels contribute according to their opacity. Extraction
samples the original image, so selected accents can differ from the largest visible
area of a cropped wallpaper.

Analysis is local, with at most 150 × 150 samples and 32 extracted swatches.
It creates no persistent image database and requires no online color service,
Matugen or ImageMagick. The saved preferences retain your selected image paths.
The palette service's systemd unit restricts new sockets to Unix sockets.
Each image worker receives the
selected path and a fixed locale. Its launch closes inherited file descriptors
and clears desktop environment variables, including session bus and agent addresses.
