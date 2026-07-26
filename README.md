# HyprGlassShell

HyprGlassShell is a Hyprland-first desktop shell built with AGS, Astal, Gnim,
and GTK 4.

The repository currently contains the shell runtime foundation: a canonical
GTK application, output-aware layer-shell surface management, a small local
command interface, and the build and test setup. The user-facing shell is not
complete.

## Development

The current development environment requires:

- AGS 3.1 with the Astal GTK 4 and Gnim libraries
- Node.js 20 or newer
- npm

Install the JavaScript development dependencies and generate the local
GObject-introspection declarations:

```sh
npm ci
npm run types
```

Run the checks and create `build/hgs`:

```sh
npm run check
```

Start the development build from a Hyprland session:

```sh
./build/hgs
```

The running process accepts a small local lifecycle interface:

```sh
./build/hgs ping
./build/hgs status
./build/hgs quit
```
