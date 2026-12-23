# Install on Arch Linux

[User guide](index.md) · [First launch](getting-started.md#first-launch) · [Update or remove](setup/packages.md)

This is a development snapshot for **Arch Linux x86-64**. Use a working
Hyprland desktop and keep a backup. A complete clean-machine install,
upgrade and removal cycle still needs testing. There is no supported release
or one-command installer.

## Requirements

Check for **Hyprland 0.57.2** with Lua, **Quickshell 0.3.2** and
**hyprsunset 0.4.0**. Run these checks again after a Qt update.

```sh
pacman -Q hyprland quickshell hyprsunset
quickshell --version
quickshell --private-check-compat
```

The last command should finish silently. If versions differ, use a matching
environment. Avoid partial downgrades or bypassing the version checks.

Review the [Arch recipe](../packaging/arch/PKGBUILD.in) and install the listed
runtime, build and check dependencies. See [optional integrations](setup/integrations.md)
for hardware, audio, network and account requirements. Browser sign-in for
some providers requires [registration at build time](accounts/browser.md).

## Build a local package

From the root of a trusted source checkout, as your normal user, prepare a
snapshot. This includes local changes. Wait for it to finish before editing the source.

```sh
package_stage=$(mktemp -d /tmp/hyprshelld-arch.XXXXXX)
bash tools/prepare-arch-package.sh "$package_stage"
cd "$package_stage"
```

Inspect the generated `PKGBUILD`, then run the checks and build.

```sh
makepkg --verifysource
makepkg
makepkg --packagelist
```

The build downloads and verifies pinned Hyprlock and Hyprlogin sources.
Save the archives for `hyprshelld` and `hyprshelld-login` and the snapshot
outside the temporary directory. The login companion is optional.
No redistribution license has been selected for the project source.
[Package notes](packaging.md)

## Check for an existing installation

```sh
type -a hyprshelld-settings
pacman -Q hyprshelld
pacman -Qo /usr/bin/hyprshelld-settings
systemctl --user show hyprshelld-configd.service -p FragmentPath
```

Missing files are normal on a first install. For an existing package, use
[Update](setup/packages.md#update). If a manual copy or user unit takes
precedence, check its original installation manifest before proceeding.
Don't force an overwrite.

## Install the package deliberately

Replace the example path with the **exact base package** from
`makepkg --packagelist`. Review its details and the proposed transaction.

```sh
pacman -Qip /absolute/path/to/hyprshelld-package.pkg.tar.zst
sudo pacman -U /absolute/path/to/hyprshelld-package.pkg.tar.zst
systemctl --user daemon-reload
```

Installation leaves your Hyprland configuration and running session alone.
Continue with [First launch](getting-started.md#first-launch).

## Optional login companion

To install the companion, pass both exact archive paths from the same build
to `sudo pacman -U` and review the transaction.

The matching `hyprshelld-login` package adds a dedicated greeter account
and a private greetd configuration. It requires greetd 0.10.3 and Polkit.
Installation leaves your login manager active. Before choosing **Use at next
boot…**, read [Lock & Login](lock-login.md#add-the-optional-login-screen)
and make sure you have local administrator recovery access.

[Hyprlogin license](../packaging/native/hyprlogin.LICENSE)

## Source-only and manual installations

The installed manual is not a complete buildable checkout. To compile without
installing, use the [build guide](../tools/BUILDING.md) in the source tree.
For manual installs, configure the intended prefix at build time and keep
`install_manifest.txt` and any backups. Pacman cannot remove unowned files.
