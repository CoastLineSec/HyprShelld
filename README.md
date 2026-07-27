# HyprGlassShell

HyprGlassShell is a Hyprland-first desktop shell built with AGS, Astal, Gnim,
and GTK 4. The current build provides the shell runtime foundation, including
one output-aware layer surface per detected monitor and a local lifecycle
command interface. When explicitly enabled, it integrates with a compatible
HyprFluidGlass v2 plugin and keeps a neutral GTK material unless the compositor
confirms that the current surface was drawn.

HyprGlassShell is in early development. The foundation surface is not a
user-configurable bar, and the repository is not ready for normal system
installation.

Prepare the development environment and run the complete repository check:

```sh
npm ci
npm run bootstrap
npm run check
```

See the [HyprGlassShell Wiki](docs/wiki/index.md) for the verified development,
configuration, command-line, and troubleshooting guidance.

## License

No project license has been selected yet. Until a license is added, the
repository does not grant general reuse or redistribution rights.
