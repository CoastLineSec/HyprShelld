# Preview or publish a login appearance

[User guide](../index.md) · [Lock & Login](../lock-login.md)

## Add the optional login screen

The separate `hyprshelld-login` package supplies a native Hyprlogin-based
frontend, greetd integration and the packaged HyprShelld desktop session. Manual and automatic locking work without the package. Installing or upgrading
the package does not select a new display manager or interrupt your session.
See [Installation](../installation.md) for package instructions.

Choose what you want to change.

| Choice | What it changes |
| --- | --- |
| **Login draft** | A personal preview of the layout you are editing. |
| **Login appearance** | A public copy of saved settings for the computer's login screen. |
| **Login at startup** | Which display manager is selected for a later boot. |

The preview's username, session labels and controls illustrate the native
layout. They are not interactive authentication controls. **Published login**
is read-only and shows the inspected public copy, with its own colors, clock
format, typography and default wallpaper. Unsaved personal changes do not alter
that preview. This preview uses a neutral user symbol so inspecting another
published icon theme cannot change Settings' own theme. Native login resolves
the published system icon theme. Native font rendering and blur can differ
slightly from QML.

### Share a saved appearance

1. Save your preferred layout and shared appearance settings.
2. In **Login appearance**, select **Share automatically** or **Share manually**.
3. Read the privacy notice, then authorize the change as an administrator.
4. With manual sharing, select **Publish saved appearance**. Automatic sharing
   publishes later saved changes while the shell configuration service runs.
   You can close Settings after saving.
5. Check publication status and select **Published login** to inspect the copy.

Only one account supplies the public appearance. Enrolling another account
replaces the previous account's permission to publish. The existing public
appearance stays in place until a new one is published successfully. Changing
automatic/manual mode also requires administrator approval. Publishing from
the enrolled account does not request administrator approval again.

**Public means readable before sign-in and by other local accounts.** Publication
copies sanitized wallpaper images and shares palette, font/icon names, time
format and layout data. It does not publish home-directory paths, original image
metadata, private font files, account photos, location coordinates, passwords or
arbitrary configuration commands. Choose only images you want to make public.
System-installed fonts and icon themes are used when available. Otherwise the
greeter uses safe fallbacks. Private or encrypted home directories need not be
available for the published appearance to load.

Default and per-output images, including paired light/dark images, are copied.
An already-accepted desktop rotation image can be published. Publication does
not start a rotation or run a slideshow before sign-in. A fixed light/dark time
schedule selects the appearance when the login screen opens, using the system
clock. An already-open login screen keeps its prepared appearance. The clock
itself continues updating. The published preview represents the next login. Solar scheduling and following
the desktop retain the last published effective mode. Login does not calculate
your location or start the desktop color service.

Missing images, unavailable color data or a failed publication retain the last
valid public copy. Status explains when publication is waiting or failed.
**Publish saved appearance** lets you retry after resolving the cause. A request
being accepted is not the same as a completed publication.

Preparing that appearance when login opens has a short, bounded allowance for
display discovery and image loading. If preparation fails or takes too long,
login uses an opaque fallback so authentication remains available. This is
separate from lock-screen timing and does not impose a password-entry timeout.

**Stop sharing** revokes future publication permission. It deliberately retains
the last published appearance and does not change the display-manager selection.
It is not an image-deletion or privacy-erasure action. Re-enroll and publish a
nonpersonal appearance before stopping sharing if you no longer want your
previous images displayed publicly.

[Select the next login screen or restore the previous one](login-startup.md)
