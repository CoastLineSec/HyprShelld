# HyprShelld component contracts, version 1

This directory is the data contract for local HyprShelld component packages.
The schemas document the wire format; the shared component core performs the
authoritative validation and normalization.

A package is a ZIP-compatible `*.hyprshelld-component` archive containing one
component. `manifest.json` and `integrity.json` are required. A manifest may
declare the exact root file `settings.schema.json`. Packages cannot contain
install, update, migration, or removal scripts.

Component IDs are lowercase reverse-DNS identifiers. The complete prefix
`io.github.coastlinesec.hyprshelld.` is reserved for manifests loaded from the
protected system catalog. Origin, removability, review status, and trust are
derived from that catalog location and are never accepted as manifest claims.

Version 1 reserves these component and runtime names:

- `bar-widget`, `desktop-widget`, `shell-application`, `shell-service`;
- `builtin-v1`, `declarative-v1`, `declarative-area-v1`, `declarative-converter-v1`, `qml-full-trust-v1`, `process-v1`.

Visual component types may use only visual runtime kinds. Applications and
services may use only `process-v1`. `builtin-v1` is available only to protected
system components. The bar hosts built-in widgets such as the workspace
switcher, Launcher, Date & Time and Scratch Pad. Third-party bar widgets use
data-only declarative runtimes.

The optional `io.github.coastlinesec.hyprshelld.privacy-indicator` widget uses
the `privacy-indicator` factory. Its appearance settings are `showIdle` (default
`true`), `idleColor` (`gray`) and `captureColor` (`amber`). The color values
accept lowercase `#rrggbb` or `gray`, `amber`, `primary`, `secondary`,
`tertiary`, `companion`, `monochrome`, `success`, `warning` and `error`.
All three icons share those settings within each instance.

The per-instance boolean `checkUsbCameras` defaults to `false`, including
on upgrade. It adds activity signals from supported USB cameras alongside
PipeWire while the local session is active and unlocked. USB activity alone
cannot identify a receiving app. Activity and app lists stay in the bar
process and are never saved in widget settings.

The optional `io.github.coastlinesec.hyprshelld.scratch-pad` widget uses the
`scratch-pad` factory. Its only instance setting is the boolean
`showIndicator`, which defaults to `true`. All placements share one local
note with Notepadd. The note is stored separately from component settings
and stays out of the bar layout and Settings previews.

Protected first-party shell applications use `process-v1`:

| Component ID | Fixed entrypoint | Arguments |
| --- | --- | --- |
| `io.github.coastlinesec.hyprshelld.calendard` | `hyprshelld-calendard` | `--run-service` |
| `io.github.coastlinesec.hyprshelld.emaild` | `hyprshelld-email` | `--run-service` |
| `io.github.coastlinesec.hyprshelld.contactsd` | `hyprshelld-contacts` | `--run-service` |
| `io.github.coastlinesec.hyprshelld.files` | `hyprshelld-files` | `--run-service` |
| `io.github.coastlinesec.hyprshelld.notepadd` | `hyprshelld-notepadd` | `--run-service` |

Enabling an application makes it available to launch on demand. Each has
a dedicated lifecycle and can open independently of the full shell target.
Other process runtimes, full-trust QML, and desktop-widget runtimes remain inert.

All declarative runtimes use a JSON entrypoint governed by
`declarative.schema.json`, limited to 16 KiB and nesting depth 8. Version one
has exactly one trusted primitive, `text-pill`. Its text is either a bounded
literal or a reference to a component-scoped string or enumeration setting in
the same package. Literal, resolved string, and enumeration values are limited
to 128 characters; a referenced string definition must declare a maximum no
larger than that bound and a minimum of at least one. Resolved text remains
subject to the same NFC, padding, and control/format-character checks as a
literal. A pill may add a literal tooltip of at most 256 characters and a
maximum width from 48 through 512 logical pixels. Unknown fields are rejected.
Documents cannot contain QML, JavaScript, actions, assets, URLs, commands, styles, or
resource paths. The isolated inspector validates and normalizes the entrypoint;
only canonical JSON bytes—not the package path—cross the manager/runtime
boundary. Plain and converter widgets request zero capabilities. Declarative runtimes require an empty dependency list. A bound setting's default and
every possible enumeration value must satisfy the same final renderer-text
boundary, so a package cannot advertise compatibility with an unusable default.
Active declarative instances are hosted only from the `main` bar layout; an
off-main, disabled, unknown, or digest-mismatched placement remains inert and
preserved rather than being treated as active.

A temperature converter uses `declarative-converter-v1`, the same text-pill
entrypoint, and empty capability and dependency lists. The shell owns the
input field, Celsius/Fahrenheit selector and fixed offline calculation.
The manifest identifies the presentation and supplies no worker path or code.
See the [unit converter package](../../../examples/components/unit-converter).

An interactive bar widget opts into the single brokered area operation in
its manifest. Its entrypoint uses the same text-pill document as a static
widget. The bar supplies the action, prompt, attribution and result view.

```json
"runtime": { "kind": "declarative-area-v1", "entrypoint": "payload/widget.json" },
"requestedCapabilities": [
  { "id": "location.approximate", "reason": "Show the selected area in the widget." }
]
```

The exact runtime and matching capability make the widget eligible to ask.
Saving a component, placing it on the bar or declaring the capability gives
it no access. The coordinator checks user consent for the active instance.
Permission decisions belong to the exact installed package digest and live
outside the editable component configuration.

The host supplies a manual city editor as well. Its saved plain-text label is
private to the component ID and installed digest and survives closing the panel.
Automatic lookup returns a transient city-area label to the open panel. The
host owns the provider session, coordinates and offline city lookup. The
document gains no provider handle, location stream or executable callback.

All JSON is UTF-8, has an object root, is limited to nesting depth 32, and must
not contain duplicate object keys. Manifests are limited to 128 KiB,
settings schemas to 256 KiB, and integrity metadata to 512 KiB. A package is
limited to 32 MiB of archive bytes, 128 MiB expanded, 32 MiB per regular file,
and 512 total ZIP entries. Unknown fields are rejected. Presentation strings
are NFC-normalized; outer whitespace, control characters, and Unicode format
controls such as bidi overrides and zero-width joiners are rejected. Settings
must render them as plain text.
Numeric lexemes must also survive parsing and canonical JSON serialization
without changing their decimal value; lossy halfway, overflow, and underflow
representations are rejected.

Integer settings, including their bounds, steps, defaults, and stored values,
are limited to the exact JSON-safe range -9007199254740991 through
9007199254740991. Values outside that range are rejected rather than rounded.

`integrity.json` uses SHA-256 and covers every regular archive file except
itself and the reserved future `signature.json`. The inspector additionally
requires its normalized key set to exactly match the archive. Author-provided
digests establish content consistency, not review or safety.

Settings schemas contain data only. They cannot reference QML, JavaScript,
commands, regular expressions, secrets, remote resources, or custom controls.
The trusted Settings application renders the supported controls.
