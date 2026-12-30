"""Local package inputs must match the working tree and preserve ownership."""
import hashlib
from pathlib import Path
import subprocess
import tarfile
import tempfile
import unittest

import package_abi


ROOT = Path(__file__).resolve().parents[1]


class ArchPackageContract(unittest.TestCase):
    def test_snapshot_and_recipe(self):
        with tempfile.TemporaryDirectory(prefix="hyprshelld-package-contract-") as directory:
            stage = Path(directory)
            command = ["bash", str(ROOT / "tools/prepare-arch-package.sh"), str(stage)]
            subprocess.run(command, check=True, capture_output=True, text=True)
            archive = stage / "hyprshelld-source.tar.gz"
            digest = hashlib.sha256(archive.read_bytes()).hexdigest()
            recipe = (stage / "PKGBUILD").read_text()
            self.assertIn(f"pkgver=0.0.0.dev.{digest[:16]}", recipe)
            self.assertIn(f"sha256sums=('{digest}'", recipe)
            self.assertIn("7f653b87765bcfff7c1f8e04af326a7e73bbcacd1fb7d4436f6a16624a2247bb", recipe)
            self.assertNotIn("@SHA256@", recipe)
            self.assertNotIn("SKIP", recipe)
            subprocess.run(["bash", "-n", str(stage / "PKGBUILD")], check=True)
            with tarfile.open(archive) as contents:
                names = contents.getnames()
                for name in names:
                    parts = Path(name).parts
                    self.assertEqual(parts[0], "hyprshelld-source")
                    self.assertNotIn("..", parts)
                    self.assertNotIn(".git", parts)
                    self.assertNotIn("build", parts)
                    self.assertNotIn("__pycache__", parts)
                for name in (
                    "examples/components/unit-converter/manifest.json",
                    "examples/components/unit-converter/payload/widget.json",
                    "packaging/native/hyprlock-controls-v1.patch",
                    "packaging/native/hyprlogin-controls-v1.patch",
                    "packaging/native/hyprlogin-companion-v1.patch",
                    "src/settings/Main.qml",
                    "src/settings/TimeZoneMap.qml",
                    "src/settings/ClockSyncCard.qml",
                    "data/systemd/hyprshelld-auth-agent.service.in",
                    "data/login/auth-agent.in",
                    "tests/session_auth_agent_test.py",
                    "src/settings/AuthenticationPage.qml",
                    "src/settings/HyprtoolkitCard.qml",
                    "src/configd/hyprtoolkit_file.cpp",
                    "src/configd/hyprtoolkit_sync.cpp",
                    "src/qml/HyprShelld/Client/authentication_readiness.cpp",
                    "src/qml/HyprShelld/Client/hyprtoolkit_client.cpp",
                    "tests/authentication_readiness_test.cpp",
                    "tests/hyprtoolkit_sync_test.cpp",
                    "tests/qml/tst_authentication.qml",
                    "tests/qml/tst_hyprtoolkit_card.qml",
                    "src/settings/ScreenSharingPage.qml",
                    "src/qml/HyprShelld/Client/screen_portal.cpp",
                    "src/qml/HyprShelld/Client/screen_portal.h",
                    "tests/screen_portal_test.cpp",
                    "tests/qml/tst_screen_sharing.qml",
                    "src/settings/ManualClockEditor.qml",
                    "src/settings/SystemTimeLocaleCard.qml",
                    "src/settings/TimeFormatSharingRow.qml",
                    "src/qml/HyprShelld/Client/time_format_sharing.cpp",
                    "src/configd/hour_cycle_publisher.cpp",
                    "src/time/wall_clock_timer.cpp",
                    "src/time/wall_clock_timer.h",
                    "src/qml/HyprShelld/Client/system_time_locale.cpp",
                    "src/qml/HyprShelld/Client/manual_clock.cpp",
                    "src/qml/HyprShelld/Client/clock_sync.cpp",
                    "src/settings/TimeZoneLand.js",
                    "data/timezones/README.md",
                    "data/timezones/land.bin",
                    "tools/build-time-zone-index.py",
                    "src/files/main.cpp",
                    "src/files/Main.qml",
                    "data/applications/hyprshelld-files.desktop.in",
                    "data/components/io.github.coastlinesec.hyprshelld.files/manifest.json",
                    "data/components/io.github.coastlinesec.hyprshelld.files/settings.schema.json",
                    "data/systemd/hyprshelld-files.service.in",
                    "src/weather/main.cpp",
                    "src/weather/Main.qml",
                    "src/weather/MapLand.js",
                    "src/weatherd/main.cpp",
                    "src/qml/HyprShelld/UI/WeatherPanel.qml",
                    "data/applications/hyprshelld-weather.desktop.in",
                    "data/components/io.github.coastlinesec.hyprshelld.weatherd/manifest.json",
                    "data/components/io.github.coastlinesec.hyprshelld.weather/manifest.json",
                    "data/dbus/org.hyprshelld.Weather1.service.in",
                    "data/systemd/hyprshelld-weather.service.in",
                    "data/systemd/hyprshelld-weatherd.service.in",
                    "docs/weather.md",
                    "src/clock/main.cpp",
                    "src/clock/Main.qml",
                    "src/clockd/main.cpp",
                    "data/applications/hyprshelld-clock.desktop.in",
                    "data/components/io.github.coastlinesec.hyprshelld.clockd/manifest.json",
                    "data/components/io.github.coastlinesec.hyprshelld.clockd/settings.schema.json",
                    "data/dbus/org.hyprshelld.Clock1.service.in",
                    "data/systemd/hyprshelld-clock.service.in",
                    "data/systemd/hyprshelld-clockd.service.in",
                    "interfaces/dbus/org.hyprshelld.Clock1.xml",
                    "interfaces/dbus/org.hyprshelld.ClockApp1.xml",
                    "docs/clock.md",
                    "src/calculatord/main.cpp",
                    "src/calculatord/Main.qml",
                    "src/calculatord/expression.cpp",
                    "src/calculatord/calculation.cpp",
                    "src/calculatord/units.cpp",
                    "src/calculatord/programmer.cpp",
                    "src/calculatord/HistoryPage.qml",
                    "src/calculatord/ConverterPage.qml",
                    "src/calculatord/ProgrammerPage.qml",
                    "src/calculatord/StandardPage.qml",
                    "data/applications/hyprshelld-calculatord.desktop.in",
                    "data/components/io.github.coastlinesec.hyprshelld.calculatord/manifest.json",
                    "data/components/io.github.coastlinesec.hyprshelld.calculatord/settings.schema.json",
                    "data/systemd/hyprshelld-calculatord.service.in",
                    "interfaces/dbus/org.hyprshelld.CalculatorApp1.xml",
                    "docs/calculator.md",
                    "src/notepadd/main.cpp",
                    "src/notepadd/Main.qml",
                    "data/applications/hyprshelld-notepadd.desktop.in",
                    "data/components/io.github.coastlinesec.hyprshelld.notepadd/manifest.json",
                    "data/components/io.github.coastlinesec.hyprshelld.notepadd/settings.schema.json",
                    "data/systemd/hyprshelld-notepadd.service.in",
                    "interfaces/dbus/org.hyprshelld.Notepadd1.xml",
                    "data/systemd/hyprshelld-filesd.service.in",
                    "interfaces/dbus/org.hyprshelld.Files1.xml",
                    "interfaces/dbus/org.hyprshelld.FilesApp1.xml",
                    "src/searchd/main.cpp",
                    "src/notificationd/main.cpp",
                    "src/audiod/main.cpp",
                    "data/components/io.github.coastlinesec.hyprshelld.audio/manifest.json",
                    "data/components/io.github.coastlinesec.hyprshelld.audio/settings.schema.json",
                    "data/components/io.github.coastlinesec.hyprshelld.microphone/manifest.json",
                    "data/components/io.github.coastlinesec.hyprshelld.privacy-indicator/manifest.json",
                    "data/components/io.github.coastlinesec.hyprshelld.privacy-indicator/settings.schema.json",
                    "src/qml/HyprShelld/UI/privacy_indicator_widget_settings.h",
                    "data/components/io.github.coastlinesec.hyprshelld.network/manifest.json",
                    "data/components/io.github.coastlinesec.hyprshelld.network/settings.schema.json",
                    "data/firewalld/hyprshelld.xml",
                    "data/firewalld/hs-hotspot-fwd.xml",
                    "data/firewalld/hs-hotspot.xml",
                    "data/systemd/hyprshelld-network-usage.service.in",
                    "src/firewall/hyprshelld-incoming-firewall",
                    "src/network/hyprshelld-network-sharing",
                    "src/network/hyprshelld-iwd-enroll",
                    "src/settings/NetworkSharingPage.qml",
                    "src/settings/IncomingFirewallCard.qml",
                    "data/components/io.github.coastlinesec.hyprshelld.microphone/settings.schema.json",
                    "interfaces/dbus/org.hyprshelld.Audio1.xml",
                    "interfaces/dbus/org.hyprshelld.Microphone1.xml",
                    "data/systemd/hyprshelld-audiod.service.in",
                    "src/surfaced/AudioOsd.qml",
                    "src/qml/HyprShelld/UI/VolumeIndicator.qml",
                    "src/qml/HyprShelld/UI/SpeakerIcon.qml",
                    "src/qml/HyprShelld/UI/MicrophoneIcon.qml",
                    "src/qml/HyprShelld/UI/BarToolTip.qml",
                    "src/qml/HyprShelld/UI/AudioButton.qml",
                    "src/qml/HyprShelld/UI/AudioPanel.qml",
                    "src/settings/AudioSettingsPage.qml",
                    "src/settings/AudioSettingsDevices.qml",
                    "src/qml/HyprShelld/UI/PlaybackMixer.qml",
                    "src/trayd/main.cpp",
                    "interfaces/dbus/org.hyprshelld.Tray1.xml",
                    "data/systemd/hyprshelld-trayd.service.in",
                    "tests/notification_dbus_test.cpp",
                    "src/bard/LauncherRequest.qml",
                    "src/bard/ConnectedFrame.qml",
                    "src/qml/HyprShelld/Client/protocols/hyprland-lock-notify-v1.xml",
                    "src/lock_login/notification_main.cpp",
                    "data/systemd/hyprshelld-lock-hint.service.in",
                    "src/lock_login/lock_hint.cpp",
                    "src/lock_login/lock_admission.h",
                    "tests/lock_hint_test.cpp",
                    "src/bard/BarPopoutFocus.qml",
                    "src/bard/BarPopoutSurface.qml",
                    "src/bard/FrameDockOutputs.qml",
                    "src/qml/HyprShelld/UI/BarSampleButton.qml",
                    "src/qml/HyprShelld/UI/BarWidgetPopout.qml",
                    "src/qml/HyprShelld/UI/WidgetPopoutSample.qml",
                    "src/qml/HyprShelld/UI/FrameOutline.qml",
                    "src/qml/HyprShelld/UI/FrameNotificationBanner.qml",
                    "src/qml/HyprShelld/Client/notification_banner_client.cpp",
                    "src/qml/HyprShelld/UI/FrameOutlinePath.js",
                    "src/settings/DesktopLayoutSettingsPage.qml",
                    "src/settings/FrameDimensionEditor.qml",
                    "src/settings/SystemTraySettings.qml",
                    "src/qml/HyprShelld/UI/FrameGeometry.qml",
                    "src/launcherd/shell.qml",
                    "src/dockd/shell.qml",
                    "data/systemd/hyprshelld-dockd.service.in",
                    "data/systemd/hyprshelld-launcherd.service.in",
                    "tests/quickshell_launcher_ipc_test.py",
                    "tests/quickshell/launcher-ipc/sender.qml",
                    "tests/quickshell/launcher-ipc/receiver.qml",
                    "CMakeLists.txt",
                    "third_party/jwt-cpp/CMakeLists.txt",
                    "third_party/jwt-cpp/include/jwt-cpp/jwt.h",
                    "third_party/jwt-cpp/include/jwt-cpp/base.h",
                    "third_party/jwt-cpp/include/jwt-cpp/traits/kazuho-picojson/defaults.h",
                    "third_party/jwt-cpp/include/jwt-cpp/traits/kazuho-picojson/traits.h",
                    "third_party/jwt-cpp/include/picojson/picojson.h",
                    "third_party/jwt-cpp/LICENSE",
                    "third_party/jwt-cpp/LICENSE.picojson",
                ):
                    with self.subTest(name=name):
                        member = f"hyprshelld-source/{name}"
                        self.assertIn(member, names)
                        with contents.extractfile(member) as archived_file:
                            self.assertEqual(archived_file.read(), (ROOT / name).read_bytes())
            # A mistaken retry must not overwrite already staged/package files.
            result = subprocess.run(command, capture_output=True, text=True)
            self.assertNotEqual(result.returncode, 0)
            self.assertEqual(hashlib.sha256(archive.read_bytes()).hexdigest(), digest)

    def test_dependencies_and_no_live_hooks(self):
        recipe = (ROOT / "packaging/arch/PKGBUILD.in").read_text()
        for dependency in ("gweather-locations", "hyprland=0.57.2", "hyprland-guiutils>=0.2.2", "hyprsunset=0.4.0", "quickshell=0.3.2",
                           "procps-ng", "hyprlock>=0.9.6", "hypridle>=0.1.8", "hyprshutdown>=0.1.2", "hyprpaper>=0.8.4", "hyprwire>=0.3.1", "hyprpicker>=0.4.7", "poppler>=26.08", "libcups>=2.4", "md4c>=0.5", "exiv2>=0.28", "taglib>=2.0",
                           "attr>=2.5", "glib2>=2.80", "qt6-wayland>=6.8", "wayland", "qt6-shadertools>=6.8", "python-jsonschema",
                           "syntax-highlighting", "pcre2>=10.47"):
            self.assertIn(f"'{dependency}'", recipe)
        self.assertIn("'pango'", recipe.split("depends=(", 1)[1].split(")", 1)[0])
        self.assertIn("optdepends=('geoclue:", recipe)
        optional = recipe.split("optdepends=(", 1)[1].split(")", 1)[0]
        for dependency in ("gvfs", "gvfs-smb", "ffmpeg", "xdg-terminal-exec", "hunspell", "hunspell-en_us", "gsettings-desktop-schemas", "dconf", "pipewire-pulse", "networkmanager", "iwd", "hyprhwmon", "upower", "power-profiles-daemon", "bluez", "firewalld", "iw", "dnsmasq", "dbus-python", "python-gobject", "nftables"):
            self.assertIn(f"'{dependency}:", optional)
            self.assertNotIn(f"'{dependency}'", recipe.split("depends=(", 1)[1].split(")", 1)[0])
        checks = recipe.split("checkdepends=(", 1)[1].split(")", 1)[0]
        runtime = recipe.split("depends=(", 1)[1].split(")", 1)[0]
        for dependency in ("xdg-desktop-portal", "xdg-desktop-portal-hyprland",
                           "xdg-desktop-portal-gtk", "pipewire", "pipewire-session-manager", "grim", "slurp"):
            self.assertIn(f"'{dependency}'", runtime)
            self.assertNotIn(f"'{dependency}:", optional)
        for dependency in ("hunspell", "pipewire-pulse", "wireplumber"):
            self.assertIn(f"'{dependency}'", checks)
        for dependency in ("tzdata", "polkit", "libpulse", "gmp", "mpfr>=4.2"):
            self.assertIn(f"'{dependency}'", recipe.split("depends=(", 1)[1].split(")", 1)[0])
        self.assertIn("'enchant>=2'", runtime)
        self.assertIn("'hyprpolkitagent>=0.2.0'", runtime)
        self.assertIn("'hyprtoolkit>=0.8.0'", runtime)
        self.assertIn("'otf-font-awesome:", optional)
        self.assertNotIn("'hyprpolkitagent:", recipe)
        # CMake converts an untyped relative -D value to a build-host absolute
        # path when it first encounters this CACHE PATH option.
        self.assertIn("-DHYPRSHELLD_SYSTEMD_USER_UNIT_DIR=/usr/lib/systemd/user", recipe)
        self.assertIn('DESTDIR="$pkgdir" cmake --install', recipe)
        self.assertIn("-DHYPRSHELLD_NATIVE_HYPRLOCK=", recipe)
        self.assertIn("/usr/lib/hyprshelld/hyprshelld-lock-control", recipe)
        self.assertNotIn("systemctl ", recipe)
        self.assertNotIn("hyprctl ", recipe)
        self.assertNotIn("install=", recipe)

    def test_private_native_build_requirements(self):
        recipe = (ROOT / "packaging/arch/PKGBUILD.in").read_text()
        runtime = recipe.split("depends=(", 1)[1].split(")", 1)[0]
        build = recipe.split("makedepends=(", 1)[1].split(")", 1)[0]
        login = recipe.split("package_hyprshelld-login() {", 1)[1]
        # The pkg-config module sdbus-c++ comes from Arch's sdbus-cpp package.
        for dependencies in (runtime, login):
            self.assertIn("'sdbus-cpp>=2.0.0'", dependencies)
            self.assertIn("'hyprgraphics>=0.9.0'", dependencies)
        self.assertIn("hyprgraphics>=0.9.0", (ROOT / "src/configd/CMakeLists.txt").read_text())
        for component in ("hyprlock", "hyprlogin"):
            patch = ROOT / f"packaging/native/{component}-controls-v1.patch"
            self.assertIn("+  hyprgraphics>=0.9.0)", patch.read_text().splitlines())
        self.assertIn("'hyprwayland-scanner>=0.4.4'", build)
        self.assertIn("'nlohmann-json>=3.11'", build)
        self.assertIn("'gtest'", build)
        self.assertIn("hyprlock-v0.9.6.tar.gz::", recipe)
        self.assertIn("47a865ea4c3980505bde4ac52e441ed534198ee56ce17b386c4c773b9b9b2cdc", recipe)
        for target in ("native-lock-build", "native-login-build"):
            self.assertIn(f'ctest --test-dir "$srcdir/{target}" --output-on-failure --no-tests=error', recipe)

    def test_linked_abis_are_resolved_for_each_split_package(self):
        recipe = (ROOT / "packaging/arch/PKGBUILD.in").read_text()
        base, login = recipe.split("package_hyprshelld-login() {", 1)
        common = {"libhyprgraphics.so", "libhyprlang.so", "libhyprutils.so", "libsdbus-c++.so",
                  "libre2.so", "libstdc++.so", "libgcc_s.so", "libpam.so", "libcairo.so",
                  "libEGL.so", "libGLESv2.so", "libxkbcommon.so", "libwayland-client.so", "libwayland-egl.so"}
        for package, expected in ((base, common | {"libhyprwire.so", "libsystemd.so", "libcrypto.so"}), (login, common)):
            # Bare .so entries ask makepkg to read the ELF SONAME at packaging time.
            depends = package.split("depends=(", 1)[1].split(")", 1)[0].split()
            declared = {entry.strip("'") for entry in depends if entry.endswith(".so'")}
            self.assertTrue(expected <= declared, expected - declared)
            self.assertIn("tests/package_abi.py", package)
        self.assertIn("-Wl,--as-needed", recipe)

    def test_libical_minor_abi_requires_both_package_bounds(self):
        recipe = (ROOT / "packaging/arch/PKGBUILD.in").read_text()
        runtime = recipe.split("depends=(", 1)[1].split(")", 1)[0].split()
        bounds = {"libical>=4.0", "libical<4.1"}
        self.assertTrue(bounds <= {dep.strip("'") for dep in runtime})
        for name in ("libical.so.4.0", "libical-glib.so.4.0"):
            for expanded in (False, True):
                package_abi.verify({(name, 64)}, bounds, set(), expanded=expanded)
                for deps in ({"libical"}, {"libical>=4.0"}, {"libical<4.1"}, {"libical>=4.0", "libical<5"}):
                    with self.assertRaises(ValueError):
                        package_abi.verify({(name, 64)}, deps, set(), expanded=expanded)

    def test_archive_requires_exact_abis_and_declared_exceptions(self):
        direct = {("libre2.so.11", 64), ("libQt6Core.so.6", 64)}
        good = {"libre2.so=11-64", "qt6-base>=6.8"}
        package_abi.verify(direct, good, set(), expanded=True)
        for deps in ({"re2", "qt6-base"}, {"libre2.so=10-64", "qt6-base"}, {"libre2.so=11-64"}):
            with self.assertRaises(ValueError):
                package_abi.verify(direct, deps, set(), expanded=True)
        for missing in ("libabsl_strings.so.2608.0.0", "libQt6Core.so.7", "libhyprshelld-ui.so"):
            with self.assertRaises(ValueError):
                package_abi.verify(direct | {(missing, 64)}, good, set(), expanded=True)

    def test_package_runs_shell_protocol_regressions(self):
        recipe = (ROOT / "packaging/arch/PKGBUILD.in").read_text()
        for check in ("geoclue-client", "time-zone-resolver", "system-time-zone", "clock-sync", "manual-clock",
                      "system-time-locale", "config-client", "configd-dbus", "time-clock",
                      "time-formatter", "appearance-schedule", "hyprsunset-controller",
                      "wallpaper-rotation", "lock-prepare", "audio-dbus", "audio-client",
                      "qml-notification-center-basic", "qml-audio-osd-basic", "qml-audio-widget-basic", "qml-audio-settings-basic", "qml-playback-mixer-basic", "qml-microphone-widget-basic", "network-client", "networkd-links", "nm-wifi", "iwd-wifi", "qml-network-ip-page-basic", "network-ip-client", "networkd-profile", "nm-ip-fields", "qml-network-widget-basic", "firewall-client", "qml-firewall-settings-basic", "tray-dbus", "tray-client", "qml-system-tray-basic"):
            self.assertIn(f"|{check}|", recipe)
        for check in ("files-view", "files-model", "files-opener",
                      "weather-forecast", "weather-service", "weather-places", "weather-map",
                      "weather-alerts", "weather-launch", "weather-outlook", "weather-explore",
                      "weather-resilience", "qml-weather-widget-basic", "qml-weather-app-basic",
                      "qml-weather-map-basic", "calculator-expression", "calculator-model", "calculator-view", "calculator-launch",
                      "calculator-qml-lint", "qml-calculator-app-basic", "qml-calculator-history-basic",
                      "calculator-units", "qml-calculator-converter-basic",
                      "calculator-programmer", "qml-calculator-programmer-basic",
                      "clock-store", "clock-service", "qml-clock-app-basic",
                      "notepadd-document", "notepadd-view", "notepadd-launch",
                      "notepadd-image", "notepadd-markup", "notepadd-preview",
                      "notepadd-image-import", "notepadd-image-export", "notepadd-local-images",
                      "notepadd-organization", "notepadd-trash", "notepadd-backup",
                      "notepadd-backup-archive", "notepadd-backup-file",
                      "notepadd-versions", "notepadd-history", "notepadd-diff", "notepadd-pattern", "notepadd-find",
                      "notepadd-statistics", "notepadd-editor-statistics", "notepadd-dictionary", "notepadd-spelling", "notepadd-spacing",
                      "notepadd-print-layout", "notepadd-print-queue", "notepadd-pdf-export", "notepadd-editor-print", "notepadd-markdown"):
            self.assertIn(f"|{check}|", recipe)
        for check in ("quickshell-version", "quickshell-qt-compatibility", "quickshell-launcher-ipc",
                      "hyprland-configuration", "compositor-service",
                      "hyprland-ipc-runtime", "keyboard-shortcut-reference"):
            self.assertIn(f"|{check}|", recipe)
        self.assertIn("|session-lock-state|", recipe)
        self.assertIn("|lock-hint|", recipe)
        for check in ("session-auth-agent", "authentication-readiness", "qml-authentication-basic", "hyprtoolkit-sync", "qml-hyprtoolkit-card-basic"):
            self.assertIn(f"|{check}|", recipe)
        self.assertIn("|screen-portal|", recipe)
        self.assertIn("|qml-screen-sharing-basic|", recipe)

    def test_permission_prompt_dependency_is_required_without_running_it(self):
        configuration = (ROOT / "CMakeLists.txt").read_text()
        self.assertIn(
            "find_program(HYPRLAND_DIALOG_EXECUTABLE NAMES hyprland-dialog REQUIRED)",
            configuration,
        )
        # Discovering the helper must not open a permission prompt while building.
        self.assertNotIn("COMMAND ${HYPRLAND_DIALOG_EXECUTABLE}", configuration)

    def test_accounts_dependencies_and_provider_checks_are_packaged(self):
        recipe = (ROOT / "packaging/arch/PKGBUILD.in").read_text()
        for dependency in ("libsecret>=0.21", "openssl>=3.0",
                           "evolution-data-server>=3.50", "libical>=4.0"):
            self.assertIn(f"'{dependency}'", recipe)
        self.assertIn("gnome-keyring: persistent Secret Service vault", recipe)
        self.assertIn("protonmail-bridge: optional official Proton Mail companion", recipe)
        self.assertIn("rclone=1.75.1: qualified experimental iCloud Drive service-validation", recipe)
        for suite in ("account-store", "accounts-provider", "accounts-service",
                      "accounts-client", "accounts-dbus", "accounts-eds-module", "credential-vault",
                      "google-crypto", "google-callback", "google-provider",
                      "microsoft-crypto", "microsoft-provider", "fastmail-provider", "dropbox-provider",
                      "fastmail-note-mime", "fastmail-notes-provider", "fastmail-notes-imap", "fastmail-notes-content",
                      "caldav-provider", "mail-probe", "webdav-provider",
                      "proton-bridge-companion", "proton-drive-companion", "icloud-drive-adapter",
                      "email-credential-lease", "email-consumer-bridge-activation",
                      "email-consumer-bridge-activation-failure", "emaild-component", "contact-store", "email-spelling",
                      "emaild-storage", "emaild-search-performance",
                      "emaild-sync-conditions", "emaild-background-sync", "emaild-notifications", "emaild-authorization", "email-client",
                      "email-mailto-link", "email-drafts", "emaild-disable-lifecycle",
                      "email-draft-message", "emaild-outbound-message", "emaild-delivery",
                      "email-attachment-export", "email-attachment-pdf", "email-attachment-calendar",
                      "qml-email-recipients-basic",
                      "qml-online-accounts-basic", "qml-email-basic", "qml-email-attachment-reminder-basic"):
            self.assertIn(f"|{suite}|", recipe.replace("'^(", "|"))
        for suite in ("accounts-handoff", "online-accounts-coverage"):
            self.assertIn(f"|{suite}|", recipe.replace("'^(", "|"))

    def test_login_is_an_inert_optional_component_with_guarded_removal(self):
        recipe = (ROOT / "packaging/arch/PKGBUILD.in").read_text()
        self.assertIn("pkgname=('hyprshelld' 'hyprshelld-login')", recipe)
        self.assertIn("package_hyprshelld-login()", recipe)
        self.assertIn("--component Login", recipe)
        self.assertIn("-DHYPRSHELLD_BUILD_LOGIN=ON", recipe)
        self.assertIn("-DHSD_STARTUP_STATUS_SOURCE_DIR=", recipe)
        cmake = (ROOT / "src/login/CMakeLists.txt").read_text()
        self.assertIn('option(HYPRSHELLD_BUILD_LOGIN "Build the optional system login companion" OFF)', cmake)
        self.assertIn("COMPONENT Login EXCLUDE_FROM_ALL", cmake)
        self.assertIn("--hsd-login-version", cmake)
        hook = (ROOT / "data/login/hyprshelld-login-remove.hook").read_text()
        for directive in ("Operation = Remove", "Target = hyprshelld-login", "When = PreTransaction",
                          "AbortOnFail", "Exec = /usr/lib/hyprshelld/hyprshelld-login-system-helper --prepare-removal"):
            self.assertIn(directive, hook)
        unit = (ROOT / "data/login/hyprshelld-login.service").read_text()
        self.assertIn("ExecStart=/usr/bin/greetd --config /usr/share/hyprshelld/login/greetd.toml", unit)
        self.assertIn("Alias=display-manager.service", unit)
        self.assertIn("StandardOutput=journal", unit)
        self.assertIn("StandardError=journal", unit)
        self.assertNotIn("WantedBy=", unit)
        self.assertNotIn("/etc/greetd/config.toml", unit)
        config = (ROOT / "data/login/greetd.toml").read_text()
        self.assertIn('vt = "none"', config)
        self.assertIn("source_profile = false", config)
        self.assertIn('user = "hyprshelld-greeter"', config)

    def test_login_image_privilege_drop_survives_service_hardening(self):
        unit = (ROOT / "data/login/hyprshelld-login-system.service.in").read_text()
        # With an explicit User= and seccomp, systemd can drop CAP_SETUID
        # unless it is explicitly retained. The root helper needs it only to
        # drop its fixed image worker to nobody before any image decoding.
        for directive in ("User=root", "AmbientCapabilities=CAP_SETUID",
                          "NoNewPrivileges=yes", "ProtectSystem=strict",
                          "ProtectHome=yes", "PrivateDevices=yes",
                          "RestrictAddressFamilies=AF_UNIX", "MemoryMax=512M"):
            self.assertIn(f"\n{directive}\n", unit)

    def test_greeter_loader_failure_returns_tty_to_console_login(self):
        unit = (ROOT / "data/login/hyprshelld-login.service").read_text()
        preflight = [line.split("=", 1)[1] for line in unit.splitlines() if line.startswith("ExecStartPre=")]
        # Probe the real executable before touching the VT or handing control to
        # greetd. A failed probe must fail the service, even if greetd retries.
        self.assertEqual(preflight, [
            "/usr/bin/setpriv --reuid=hyprshelld-greeter --regid=hyprshelld-greeter "
            "--clear-groups --no-new-privs /usr/bin/timeout --kill-after=1s 3s "
            "/usr/lib/hyprshelld/hyprshelld-hyprlogin --hsd-login-version",
            "/usr/lib/hyprshelld/login-prepare-vt",
        ])
        for setting in ("StartLimitIntervalSec=120s", "StartLimitBurst=3", "Restart=always",
                        "RestartSec=1s", "RestartMode=direct", "OnFailure=hyprshelld-login-console.service"):
            self.assertIn(setting, unit.splitlines())

    def test_console_login_never_displaces_an_existing_tty_owner(self):
        login = (ROOT / "data/login/hyprshelld-login.service").read_text().splitlines()
        self.assertNotIn("OnFailure=getty@tty1.service", login)
        fallback = (ROOT / "data/login/hyprshelld-login-console.service").read_text().splitlines()
        for line in ("StandardInput=tty-fail", "TTYPath=/dev/tty1", "Type=oneshot",
                     "ExecStart=/usr/lib/hyprshelld/login-recover-vt"):
            self.assertIn(line, fallback)
        self.assertFalse(any(line.startswith(("Conflicts=", "TTYVHangup=", "TTYVTDisallocate=", "TTYReset="))
                             for line in fallback))
        self.assertTrue(any(line.startswith("Before=") and "getty@tty1.service" in line
                            and "display-manager.service" in line for line in fallback))

    def test_console_hands_off_to_system_getty_only_without_a_manager(self):
        # No second reader should outlive a new manager. The system getty
        # supplies normal VT reset, signal disposition and manager conflicts.
        source = (ROOT / "data/login/login-recover-vt").read_text()
        with tempfile.TemporaryDirectory() as directory:
            fixture = Path(directory) / "systemctl"
            fixture.write_text("""#!/usr/bin/bash
case "$1" in
    show)
        if [[ $* == *ConflictedBy* && $* == *getty@tty1.service* ]]; then
            echo other.service
        elif [[ $* == *ActiveState* && $* == *other.service* && $* == *display-manager.service* ]]; then
            [[ $STATE != unknown ]] || exit 1
            echo inactive
            if [[ $STATE == masked ]]; then
                echo inactive
            elif [[ $STATE == queued ]]; then
                echo inactive
                if [[ -e $FIXTURE.started && $* == *Job* ]]; then echo 73; fi
            else
                echo "$STATE"
            fi
        else exit 2;fi ;;
    reset-failed|--no-block)
        if [[ $* == *"start getty"* ]]; then
            if [[ $STATE == masked ]]; then
                echo "Unit getty@tty1.service is masked." >&2
                exit 1
            fi
            : > "$FIXTURE.started"
        fi
        echo "$*" ;;
    *) exit 3 ;;
esac
""")
            fixture.chmod(0o700)
            script = source.replace("/usr/bin/systemctl", '"$FIXTURE"')
            for state in ("active", "activating", "reloading", "unknown", "queued", "failed", "inactive", "masked"):
                with self.subTest(state=state):
                    fixture.with_suffix(".started").unlink(missing_ok=True)
                    result = subprocess.run(["/usr/bin/bash", "-c", script], capture_output=True,
                                            text=True, env={"STATE": state, "FIXTURE": str(fixture),
                                                            "PATH": directory}, timeout=5)
                    if state == "masked":
                        self.assertNotEqual(result.returncode, 0)
                        self.assertIn("Unit getty@tty1.service is masked.", result.stderr)
                        self.assertIn("Ctrl+Alt+F2", result.stderr)
                        self.assertIn("text login", result.stderr)
                        self.assertEqual(result.stdout, "")
                    elif state in ("failed", "inactive", "queued"):
                        self.assertEqual(result.returncode, 0, result.stderr)
                        self.assertIn("reset-failed hyprshelld-login.service", result.stdout)
                        self.assertIn("--no-block --job-mode=fail start getty@tty1.service", result.stdout)
                        self.assertEqual("--no-block stop getty@tty1.service" in result.stdout, state == "queued")
                    else:
                        self.assertEqual(result.stdout, "")

    def test_greeter_propagates_compositor_failure_to_greetd(self):
        script = (ROOT / "data/login/login-greeter-session").read_text()
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            for name, status in (("Hyprland", 42), ("start-hyprland", 0)):
                fixture = root / name
                fixture.write_text(f"#!/usr/bin/bash\nexit {status}\n")
                fixture.chmod(0o700)
                script = script.replace("/usr/bin/" + name, f'"$1/{name}"')
            result = subprocess.run(["/usr/bin/bash", "-c", script, "--", str(root)], env={}, timeout=5)
            self.assertEqual(result.returncode, 42)
        self.assertIn("disable_watchdog_warning = true", (ROOT / "data/login/greeter.lua").read_text())

    def test_login_waits_for_previous_tty_owner_cleanup(self):
        unit = (ROOT / "data/login/hyprshelld-login.service").read_text()
        values = {}
        for line in unit.splitlines():
            if line and not line.startswith(("#", "[")) and "=" in line:
                key, value = line.split("=", 1)
                values.setdefault(key, []).extend(value.split())
        # Conflicts alone stops getty concurrently with login's start. Getty's
        # terminal hangup/cleanup must finish before ExecStartPre acquires tty1.
        self.assertIn("getty@tty1.service", values.get("Conflicts", []))
        self.assertIn("getty@tty1.service", values.get("After", []))
        self.assertEqual(values["StandardInput"], ["tty-fail"])
        self.assertEqual(values["TTYPath"], ["/dev/tty1"])
        self.assertEqual(values["SendSIGHUP"], ["yes"])


if __name__ == "__main__":
    unittest.main()
