# Install a local plugin

[User guide](../index.md) · [Components](../components.md)

## Add a plugin folder

1. Open **Settings → Apps & accounts → Components → Plugin folders** and select **Refresh**.
   The first refresh creates your inbox and displays its path. By default it
   is `~/.local/share/hyprshelld/plugins/`. If you set `XDG_DATA_HOME`,
   the inbox is `hyprshelld/plugins/` under that directory.
2. Place the plugin's folder directly inside the inbox. Its `manifest.json`
   belongs at the root of that folder. Select **Refresh** again. Discovery
   checks the files and lists the candidate with its status. It runs no code
   from the folder.
3. Select **Review…** on the folder. Check its identity, requested capabilities
   and content digest, then select **Install component**. Installation copies
   the inspected files into managed storage. Edits in the inbox take effect
   only after you review and install an update.
4. For a supported text widget, select **Add to Bar** on its installed card.
   The widget appears in the main bar. Use **Desktop & panels → Widgets** to move it.

An ordinary folder and a local archive use the same package checks. A folder
may omit `integrity.json`. HyprShelld then computes the file digests in its
private snapshot and leaves the source folder untouched. If the folder includes
`integrity.json`, the file digests must match it. Linked files and directories
are refused. Folders declaring the same component ID must be resolved before
review. A change to an installed package's contents needs a new version.

### Try a text widget

Create a folder named `local-label` in the inbox. Save this as its
`manifest.json`.

```json
{
  "manifestVersion": 1,
  "id": "org.example.local-label",
  "version": "1.0.0",
  "type": "bar-widget",
  "name": "Local label",
  "description": "Shows a short label on the bar.",
  "authors": [{ "name": "Example" }],
  "license": "MIT",
  "componentApiVersion": "1.0",
  "runtime": { "kind": "declarative-v1", "entrypoint": "payload/widget.json" },
  "requestedCapabilities": []
}
```

Create a `payload` directory inside `local-label` and save
`payload/widget.json` with this content.

```json
{
  "documentVersion": 1,
  "type": "text-pill",
  "text": { "literal": "Local" }
}
```

Refresh the inbox, review and install **Local label**, then choose **Add to
Bar**. The bar shows **Local**.

## Inspect and install a local archive

1. Choose **Install from file…** and select a local
   `*.hyprshelld-component` archive.
2. Review its identity, author, runtime, requested capabilities, dependencies,
   and content digest.
3. Install only a package whose contents and origin you trust.

Choose **Install component** to confirm, or **Cancel** to leave it unchanged.
For a package already installed, the confirmation instead says **Install
update**, **Reinstall**, or **Install older version** as appropriate.

Inspection checks structure and integrity. It is not a security audit or
project endorsement. HyprShelld has no online component store or background
package updater. A newly installed package is disabled and is not placed,
granted capabilities, or executed merely by installation.

HyprShelld can render plain-text, area and unit-converter widgets on the main
bar. The area widget can ask for permission to use approximate location.
An unsupported runtime, capability, or dependency keeps the package inactive.

[Use a widget](plugin-widgets.md) · [Update or remove a package](plugin-updates.md)
