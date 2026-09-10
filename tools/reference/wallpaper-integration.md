# Wallpaper integration reference

The [Wallpaper user guide](../../docs/wallpaper.md) owns setup, daily use,
limitations, and recovery instructions. This reference records the integration
details needed to maintain those guarantees.

## Ownership and preparation

Config1 is the sole saved-preferences writer. `WallpaperController` runs inside
the existing coordinator and controls one fixed `hyprshelld-hyprpaper.service`.
Systemd supervises upstream hyprpaper; there is no separate wallpaperd process.
The package declares hyprpaper and Hyprwire dependencies. Native IPC, image
validation, folder enumeration, and transition preparation use bounded,
short-lived helpers rather than additional persistent daemons.

Settings consumes validated, in-memory thumbnails rather than independently
decoding original files in QML. Rotation and browsing share explicit-folder
enumeration; they do not use Searchd. Active originals are checked against source
identity, and cancellation rejects superseded work. Original files are never
rewritten by palette extraction or transition preparation.

Relevant code: [wallpaper preferences](../../src/config/wallpaper_config.h),
[controller](../../src/wallpaper/wallpaper_controller.cpp),
[image helper](../../src/wallpaper/image_main.cpp),
[rotation](../../src/wallpaper/rotation.cpp), and
[clock scheduling](../../src/wallpaper/rotation_schedule.cpp).

## Transition presentation

Hyprpaper remains the permanent renderer. Surfaced owns a temporary,
input-transparent transition behind normal windows and default-order Bottom
controls, with no keyboard focus or reservation. The managed Lua renderer emits
`no_anim` rules for `hyprpaper` and `hyprshelld:wallpaper-transition`, plus the
transition's ordering rule. The readiness check requires those rules in the
applied managed generation; installation alone does not establish readiness.
User-custom rules load last and can override the policy. Arbitrary third-party
layer ordering is not guaranteed.

Cover, Contain, and Tile retain the chosen fit during preparation. One output
transitions at a time; multi-output changes are not frame-atomic. Output or
service loss releases temporary images. Source replacement, cancellation, and
newer requests invalidate pending preparation before an old image can apply.

The visual duration is followed by a 500 ms endpoint hold before the temporary
surface retires. That hold is a practical settling allowance, not a frame
receipt. Neither the endpoint, an IPC acknowledgement, nor hyprpaper's accepted
path proves physical presentation. Reported paths do not verify fit or color
management.

Relevant code: [layer policy](../../src/wallpaper/transition_policy.h),
[prepared images](../../src/wallpaper/transition_images.cpp),
[surface](../../src/surfaced/WallpaperTransitionSurface.qml), and
[shared effects](../../src/qml/HyprShelld/UI/WallpaperTransition.qml).

## Assets and compatibility

Quiet Peaks installs under `share/hyprshelld/wallpaper/backgrounds` within the
installation prefix. The Client library resolves assets from its own prefix;
an incomplete installed tree does not silently borrow a different installation.
The two native PNGs remain unchanged; they are not 4K originals.

Stretch is absent because the supported hyprpaper IPC and renderer do not agree
on its fit token. Static changes remain the fallback when motion cannot be
prepared; wallpaper-assignment failure and animation fallback are separate
states.

## Verification boundary

Single images, appearance pairs, folder browsing, rotation, transitions, and
their Settings workflows have isolated configuration, runtime, and QML tests.
Rotation includes injected-clock interval/DST cases and private-bus colord
integration checks. Synthetic nested GPU tests cover transition presentation.
These checks do not replace live multi-monitor, physical display, or human
visual acceptance.

Focused tests include [image validation](../../tests/wallpaper_image_test.cpp),
[folder library](../../tests/wallpaper_library_test.cpp),
[rotation](../../tests/wallpaper_rotation_test.cpp),
[controller](../../tests/wallpaper_controller_test.cpp),
[client](../../tests/wallpaper_client_test.cpp),
[presentation](../../tests/wallpaper_presentation_test.cpp),
[Colors integration](../../tests/colord_wallpaper_test.cpp), and
[Settings](../../tests/qml/tst_wallpaper_page.qml).
