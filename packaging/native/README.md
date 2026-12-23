# Native lock and login controls

These downstream builds retain native authentication and add the bounded
HyprShelld controls, keyboard focus, and cancel-first power confirmations.
They do not replace `/usr/bin/hyprlock`, install PAM policy, enable greetd, or
replace an existing login manager. The distribution `hyprlock` package remains
required for the native lock's PAM policy and dependencies.

The action helper runs as the invoking account. It accepts only fixed action
identifiers, honors logind capability and block-inhibitor checks, and requests
no interactive authorization. Unsupported or administrator-only actions are
unavailable on the lock screen. User-session audio uses WirePlumber's `wpctl`
when a default audio sink exists; no audio session is opened before login.

## Build the private binaries

Install the upstream build dependencies for the pinned source, plus CMake,
Ninja and patch. Download the appropriate source archive:

| Native base | Archive | SHA-256 |
| --- | --- | --- |
| Hyprlock 0.9.6 | [v0.9.6 source](https://github.com/hyprwm/hyprlock/archive/refs/tags/v0.9.6.tar.gz) | `7f653b87765bcfff7c1f8e04af326a7e73bbcacd1fb7d4436f6a16624a2247bb` |
| Hyprlogin | [pinned source](https://github.com/AuthenticSm1les/hyprlogin/archive/13d62762dc3be409e935fcb038ba9135b4a2daba.tar.gz) | `47a865ea4c3980505bde4ac52e441ed534198ee56ce17b386c4c773b9b9b2cdc` |

From the HyprShelld source directory, use an output directory that does not
already exist:

```sh
bash packaging/native/build-native.sh hyprlock /path/to/v0.9.6.tar.gz /tmp/hsd-native-lock-build
```

The result is `build/hyprshelld-hyprlock` beneath the selected directory.
The script checks the source checksum, applies the matching patch, builds,
runs the included native tests, and verifies the private controls identity.
It does not install or activate anything. Run the same command with
`hyprlogin` and its pinned archive to build `hyprshelld-hyprlogin`.

Both native builds include headless tests for bounded control/status text and
asynchronous resource publication. These use the native build dependencies
already listed by upstream; they do not launch a lock or authenticate an account.

The default manual installation destination is `/usr/libexec/hyprshelld/`; the
native action helper lives there as `hyprshelld-lock-control`. When the private
Hyprlock binary is included through `HYPRSHELLD_NATIVE_HYPRLOCK`, CMake also
installs its [upstream license](hyprlock.LICENSE) under
`share/licenses/hyprshelld/hyprlock.LICENSE` within the selected prefix. This is
the unchanged `LICENSE` from the pinned Hyprlock 0.9.6 source above; the build
script verifies that the copy matches the downloaded, checksum-qualified source.
The Arch package preserves the same notice. A package distributing Hyprlogin
must also preserve that archive's upstream notices and license. The
Hyprlogin patch also includes its bounded authentication-conversation and
startup-feedback corrections. Login configuration and activation remain owned
by the separate login companion; building this binary does not activate login.

Pass a fourth argument when the product uses a different helper path, such as
`/usr/lib/hyprshelld/hyprshelld-lock-control` for the Arch recipe or an absolute
user-prefix path. The binary's `--hsd-controls-version` response includes its
compiled helper path, and the product rejects mismatched-prefix artifacts.
The normal Arch development recipe builds the pinned lock derivative itself;
there is no separate manual native installation step for that package.

## Optional login companion

The Arch recipe also builds a separate `hyprshelld-login` package. Installing
it is inert: it does not select, start or stop a display manager. Its private
`hyprshelld-login.service` uses stock greetd with package-owned
`/usr/share/hyprshelld/login/greetd.toml`; `/etc/greetd/config.toml` is untouched.
Administrator-authorized enablement changes only the next-boot
`display-manager.service` alias. The pre-transaction removal hook refuses
removal while this login manager is active or its state cannot be established,
and safely restores the recorded alias before files are removed.

The companion requires `/usr` and `CMAKE_INSTALL_LIBEXECDIR=lib`. Build its
native frontend with `/usr/lib/hyprshelld/hyprshelld-lock-control` as the fourth
argument above, then configure the product with `HYPRSHELLD_BUILD_LOGIN=ON`
and `HYPRSHELLD_NATIVE_HYPRLOGIN` pointing to that binary. It must report both
the matching controls identity and `--hsd-login-version`; the latter confirms
the qualified fixed startup-feedback entrypoint. A default CMake install still
omits this component; install it explicitly with `--component Login`. The
[upstream Hyprlogin BSD notice](hyprlogin.LICENSE) is included in the optional component.

The package launcher retains an existing user's ordinary `hyprland.lua` as
Hyprland's real main config, without modifying or adopting it. If absent,
the launcher installs a private copy of the starter `desktop.lua` at the
user's normal path without replacing any file. When that path cannot be
created, the session can still start directly from the package copy. The fixed shell
startup command is sent once to the launcher's authenticated compositor
instance. Custom startup directives remain intact and may launch another
shell or produce arbitrary output; they are outside the quiet packaged-default
guarantee. An already running HyprShelld target is started idempotently, never
restarted to make advisory startup reporting succeed.

The native license applies to the upstream code it accompanies; it does not
provide a redistribution license for the entire HyprShelld project.

## Native limits

Keyboard and pointer controls do not imply full screen-reader or on-screen-
keyboard integration. Power availability is a current observation, rechecked
when a request is made; a successful request is not proof that the machine
completed the requested transition. Audio controls adjust the existing default
sink in five-percent steps and cap increases at 100 percent. No mixer daemon,
pre-login audio server, authentication override or passwordless policy is added.

Native status and confirmation text use a bounded layout. The authentication
conversation remains upstream-owned, including its supported PAM or greetd
conversation behavior; arbitrary third-party PAM modules are not certified by
these controls.
