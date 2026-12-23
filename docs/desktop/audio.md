# Sound and microphones

[User guide](../index.md) · [Settings](../settings.md)

Add **Audio** and **Microphone** separately under **Settings → Apps & accounts → Components → Bar Widgets**. Scroll over either icon to adjust its level by five points. Middle-click to toggle mute.

## Switch the output or microphone

Open the speaker or microphone. Click a device or use **Tab** to focus the list, arrow keys to navigate and **Enter** to select. The checkmark follows the server's confirmed default. If a change fails, choose **Retry**.

Some apps choose their own output. Check the app’s settings if it stays on speakers after you select headphones. Each output keeps its own level.

### Adjust an application's volume

Click the speaker, then **Applications**. Each active playback application
has its own volume slider and mute button. For example, you can mute a
browser while music continues at its current level. **Outputs** takes you
back to the device list. The slider above the application list still
controls the default output. In the application list, use the up and down
arrow keys to choose a row. Space toggles mute. Enter focuses its slider
so the left and right arrow keys can adjust the level.

Streams with the same application ID share one row. If an application
omits its ID, streams from the same sound-server client share a row.
The slider shows the loudest channel in the group and preserves the
relative levels as you adjust it. A group shows **Muted** when all its
streams are muted. Rows disappear when their last playback stream ends.

### Show a number beside the speaker or microphone

In **Settings → Desktop & panels → Widgets**, choose **Configure…** beside the
Audio or Microphone instance you want to change. Each starts with an icon.
Turn on **Show level** to add a number. Choose **Side by side** or **Stacked**,
place either part first, and choose equal emphasis, a larger icon or a larger
value. The preview follows your choices before you save. On a narrow side
bar the pair stacks when it needs more room, keeping the selected order.
Use **Stack alignment** to align the icon and value with the left edge,
center or right edge of that widget. Each instance remembers its choice.

**Percentage** shows the same level as the slider. **Decibels** shows the
gain setting of the loudest channel. Normal gain (100%) is 0 dB, 50% is
about −18.1 dB and zero gain is −∞ dB. Muting preserves the gain and changes
the icon. An unavailable device shows a dash. Devices without a decibel
scale show a percentage while the preference remains saved.
[PulseAudio volume reference](https://www.freedesktop.org/software/pulseaudio/doxygen/volume.html)

## Adjust microphone gain and choose an input

Place **Microphone** independently in **Settings → Desktop & panels → Widgets**.

- **Middle-click the microphone** to mute or unmute the default input. A slash means
  it is muted. Hover over the icon to read the mute state and gain.
- **Scroll** to adjust input gain in five-point steps, or **click** to open the
  gain slider. Adjusting gain leaves a muted microphone muted.
- **Choose an input** from the panel. If the current microphone is muted, the
  shell mutes the selected input before switching to it. With the microphone
  unmuted, switching preserves the destination's own mute setting.

The icon shows the selected device's mute state. HyprShelld reads device
settings without opening a recording stream. The list includes hardware and
virtual microphones and omits output monitors.

## Customize audio devices

Open **Settings → Displays & sound → Audio**, or search for **Audio** in the launcher. The page
identifies the connected sound server and separates outputs from microphones.

![Audio settings showing a renamed speaker, separate output limits, the default microphone and a duplex sound card](../assets/guides/audio-settings.png)

- **Rename** a device to use a familiar name such as *Desk speakers*. The
  editor shows its original name. Clear the custom name to restore it. The new
  label appears in HyprShelld's device menus.
- **Hide** removes a device from the shell's pickers. Its audio keeps working.
  Expand **Hidden** in Settings to restore it. **Show virtual devices** controls
  the visibility of software endpoints, including bridges. It starts enabled.
- Each output has its own **Maximum volume**, from 100% to 200% in five-point
  steps. The bar slider and desktop volume keys follow the selected output’s
  limit. Other mixers can still set levels independently. Microphone gain and
  per-application playback controls have their own ranges.
- **Mono audio** mixes the left and right channels on supported ALSA and
  Bluetooth outputs. The control shows its availability for the connected
  server. Virtual outputs, encoded passthrough and direct JACK playback may
  bypass the hardware mix.
- **Disable** switches an entire sound card to its off profile, including
  its inputs. Confirm the change in the dialog. Use **Enable** to restore
  the previous output profile when available. These controls appear for
  cards that offer suitable profiles.

The desktop controls use the PulseAudio protocol. They work with native
PulseAudio and with PipeWire running `pipewire-pulse`. A standalone JACK
server can expose a desktop output and input using a PulseAudio JACK bridge
or a PipeWire JACK tunnel. HyprShelld can control the endpoints and playback
streams that the connected server exposes. Use a JACK patchbay for direct
JACK client routing. [JACK bridge documentation](https://jackaudio.org/faq/pulseaudio_and_jack.html) · [PipeWire JACK tunnel](https://docs.pipewire.org/page_module_jack_tunnel.html)
