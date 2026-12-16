import QtQuick

Palette {
    id: root

    window: ShellTheme.canvas
    base: ShellTheme.card
    alternateBase: ShellTheme.floating
    button: ShellTheme.floating
    light: ShellTheme.floating
    midlight: ShellTheme.track
    mid: ShellTheme.outline
    dark: ShellTheme.outlineStrong
    shadow: ShellTheme.shadow
    toolTipBase: ShellTheme.floating

    // A write to an unqualified role updates all three groups, including
    // disabled controls whose own color may not have changed.
    active.windowText: ShellTheme.onBackground
    active.text: ShellTheme.onSurface
    active.brightText: ShellTheme.onSurface
    active.buttonText: ShellTheme.onSurface
    active.highlight: ShellTheme.primary
    active.accent: ShellTheme.primary
    active.highlightedText: ShellTheme.primaryForeground
    active.placeholderText: ShellTheme.onSurfaceMuted
    active.link: ShellTheme.accentText
    active.linkVisited: ShellTheme.accentText
    active.toolTipText: ShellTheme.onSurface

    inactive.windowText: root.active.windowText
    inactive.text: root.active.text
    inactive.brightText: root.active.brightText
    inactive.buttonText: root.active.buttonText
    inactive.highlight: root.active.highlight
    inactive.accent: root.active.accent
    inactive.highlightedText: root.active.highlightedText
    inactive.placeholderText: root.active.placeholderText
    inactive.link: root.active.link
    inactive.linkVisited: root.active.linkVisited
    inactive.toolTipText: root.active.toolTipText

    disabled.windowText: ShellTheme.onSurfaceDisabled
    disabled.text: ShellTheme.onSurfaceDisabled
    disabled.brightText: ShellTheme.onSurfaceDisabled
    disabled.buttonText: ShellTheme.onSurfaceDisabled
    disabled.highlight: ShellTheme.track
    disabled.accent: ShellTheme.track
    disabled.highlightedText: ShellTheme.onSurfaceDisabled
    disabled.placeholderText: ShellTheme.onSurfaceDisabled
    disabled.link: ShellTheme.onSurfaceDisabled
    disabled.linkVisited: ShellTheme.onSurfaceDisabled
    disabled.toolTipText: ShellTheme.onSurfaceDisabled
}
