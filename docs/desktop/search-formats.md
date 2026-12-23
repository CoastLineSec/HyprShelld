# Searchable file types and limits

[User guide](../index.md) · [Launcher](../launcher.md)

## File types for content search

Extensions are matched case-insensitively. Unlisted formats receive no text or
media extraction. Searchd does not infer a listed type from an unlisted file's
contents. Names still work, as do independently enabled textual user attributes.

| Source | Exact extensions |
| --- | --- |
| Text and markup contents | `.txt`, `.text`, `.md`, `.markdown`, `.csv`, `.tsv`, `.json`, `.xml`, `.html`, `.htm`, `.xhtml` |
| Document contents and independently selectable properties | `.pdf`, `.odt`, `.ods`, `.odp`, `.docx`, `.xlsx`, `.pptx` |

**Source-code contents** supports `.c`, `.h`, `.cc`, `.cpp`, `.cxx`, `.hh`,
`.hpp`, `.hxx`, `.m`, `.mm`, `.cs`, `.java`, `.kt`, `.kts`, `.swift`, `.go`,
`.rs`, `.zig`, `.py`, `.pyw`, `.rb`, `.php`, `.pl`, `.pm`, `.lua`, `.js`,
`.jsx`, `.mjs`, `.cjs`, `.ts`, `.tsx`, `.qml`, `.sh`, `.bash`, `.zsh`, `.fish`,
`.ps1`, `.css`, `.scss`, `.sass`, `.less`, `.sql`, `.cmake`, `.dart`, `.ex`,
`.exs`, `.erl`, `.hrl`, `.clj`, `.cljs`, `.scala`, `.r`, `.jl`, `.vim`, `.asm`,
`.s`, `.v`, `.sv`, `.vhd`, and `.vhdl`. YAML and TOML contents are not indexed.

Document properties contain only **title, author, subject, and keywords**.
Scanned-image PDFs are not OCRed. Encrypted documents are skipped. A supported
extension does not guarantee every damaged or unusually large document can be
read.

### Media types and fields

| Family | Exact extensions |
| --- | --- |
| Photos | `.jpg`, `.jpeg`, `.tif`, `.tiff`, `.png`, `.webp` |
| Music | `.mp3`, `.flac`, `.ogg`, `.oga`, `.opus`, `.m4a`, `.wav` |
| Video | `.mp4`, `.m4v`, `.mov`, `.mkv`, `.webm` |

Descriptive fields are **title, subtitle, description, comment, creator,
album-artist, album, composer, genre, date, copyright, keywords, camera-make,
camera-model, and lens**. Not every format supplies every field.

The separate location option permits **location-name, city, state, country,
gps-latitude, gps-longitude, and gps-altitude**, only for the six photo types.
It can expose places even when filenames do not. It is not needed for ordinary
descriptive metadata search.

### Size and extraction limits

**Maximum extracted input size** offers **1, 5, 10, or 25 MiB per file**.
**5 MiB** is the default. This bounds document and media readers. Textual user
attributes have their own limits below, independent of source-file size.
Other safety limits are fixed. A code unit below is
a UTF-16 text unit. Some characters use two, so these are not byte limits.
Files or fields that exceed bounds are truncated or skipped and reported in
the indexing diagnostics.

The name index is also bounded to two million entries and 128 directory levels.
If indexing reports a resource or depth limit, select narrower folders rather
than expecting the whole filesystem to fit in one index.

| Area | Limit |
| --- | --- |
| Basename | 4,096 UTF-8 bytes |
| Extracted document text | 1,048,576 code units |
| Each document-property value | 4,096 code units |
| PDF pages | 2,048 |
| Document archive | 8 MiB per entry, 32 MiB expanded, 4,096 total and 512 relevant entries |
| Media metadata | 4,096 code units per value, 32,768 per descriptive or location aggregate |
| Textual user attributes | 64 names, 16 KiB name list, 255 bytes per name, 4 KiB per value, 64 KiB values per file, 65,536 flattened code units |
| All extraction for one file | Two seconds including helper startup, 512 MiB address space and 8 MiB output |
| Matched excerpt | Up to 240 code units shown temporarily |

A parser timeout or failure skips that extraction without stopping Applications.
These limits contain parser faults and resource use. They are not a guarantee
that opening an indexed document in another application is safe.
