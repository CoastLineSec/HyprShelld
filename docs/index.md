# HyprShelld User Guide

Make the bar, search, colors, wallpapers, and Hyprland settings work together.
This manual explains how to use HyprShelld, from the first launch to everyday
customization.

New here? Start with [Getting Started](getting-started.md). If the shell is
already installed, open [Settings basics](settings.md) or choose a topic below.

## Getting Started

- [Before your first launch](getting-started.md) — requirements, existing-shell
  coexistence, and a first configuration.
- [Installation](installation.md) — inspect and build a local Arch package,
  understand its compatibility requirements, and install deliberately.
- [Manage HyprShelld](managing.md) — start, stop, enable at login, update, or
  remove your installation.

## Configuring

### Your desktop

- [Settings basics](settings.md) — find a page, understand previews, save
  changes, and handle a conflicting draft.
- [Bar](bar.md) — size, spacing, widget order, [active window](bar.md#show-the-active-window), [CPU and memory](bar.md#monitor-cpu-and-memory), [media playback](bar.md#control-media-playback) and workspace switching.
- [Graphical authentication](settings.md#check-graphical-authentication) — check Polkit and the desktop agent.
- [Hyprland dialogs](appearance.md#hyprland-dialogs) — automatic theme updates and personal settings.
- [Screen sharing and capture](settings.md#check-screen-sharing-and-capture) — check desktop portals and test the native picker.
- [Audio](settings.md#customize-audio-devices) — outputs, microphones, device names, volume limits and server compatibility.
- [Time](time.md) — set the clock and time zone, choose personal and system
  formats, and share the 12-hour or 24-hour choice with compatible apps.
- [Online Accounts](online-accounts.md) — connect provider accounts and manage
  separate access for Calendar, Email, WebDAV Files and Notes.
- [Lock & Login](lock-login.md) — a coordinated layout, background treatment,
  shared typography, manual/automatic locking and optional public login appearance.
- [Searchd](launcher.md) — Full launcher and Search bar, applications,
  Favorites, files and folders, privacy controls, and Web search.
- [Colors and color picker](colors.md) — presets, wallpaper-derived palettes,
  custom colors, and exact overrides.
- [Appearance schedules and Night Light](appearance-automation.md) — light and
  dark mode, fixed times, sunrise/sunset, and screen warmth.
- [Wallpaper](wallpaper.md) — Quiet Peaks, your image folders, per-display
  choices, light/dark pairs, rotation, and transitions.

### Hyprland

Read [Before managing Hyprland](getting-started.md#before-managing-hyprland)
before changing compositor settings.

- [Configure Hyprland](hyprland.md) — choose a category, find an option,
  understand value formats, and distinguish live changes from next-sign-in changes.
- [Displays](displays.md) — arrangement, scale, orientation, and timed tests.
- [Window appearance and animations](appearance.md) — borders, blur, shadows,
  opacity, glow, existing curves, and animation rules.
- [Windows & Layout](windows-layout.md) — tiling layouts, groups, focus,
  resizing, snapping, and application behavior.
- [Input](input.md) — keyboard, pointer, touchpad, device profiles, and gestures.
- [Workspaces](workspaces.md) — switching, swipe behavior, and workspace rules.
- [Shortcuts & Submaps](keyboard-shortcuts.md) — bindings and modal shortcuts.
- [Window and Layer Rules](rules.md) — matching and styling selected windows or
  shell surfaces.
- [Rendering and compatibility](advanced.md) — display warnings, capture,
  session-lock behavior, and XWayland.
- [Environment](environment.md) — add and order literal startup variables.
- [Permissions](permissions.md) — enforcement, matching, and allow/deny/ask rules.
- [Custom Lua](custom-lua.md) — retain personal configuration outside the editors
  without editing managed files.

## Components

[Manage components](components.md): enable built-in features, inspect local
packages, add a compatible widget to the bar, and update or remove it.

### Applications

- [Clock](clock.md) — set alarms and timers, record laps, compare world clocks and run focus sessions.
- [Calculator](calculator.md) — calculate, recall results, convert units and work with bits.
- [Weather](weather.md) — view forecasts and add weather to the bar.
- [Notepadd](notepadd.md) — edit text and code, recover drafts, keep local notes or connect Nextcloud and Fastmail Notes.
- [Files](files.md) — browse folders, copy paths, rename groups of files, move items and resolve transfer conflicts.
- [Calendard](calendard.md) — local and connected calendars, event editing and
  preferences, with optional enablement and shared desktop appearance.
- [Contactsd](contactsd.md) — organize local and online address books, share
  selected contacts with Emaild and [schedule sync](contactsd.md#schedule-sync-and-control-uploads).
- [Emaild](emaild.md) — enable mail accounts, combine inboxes, include alias
  folders, [schedule inbox checks](emaild.md#schedule-inbox-checks),
  [customize new mail alerts](emaild.md#new-mail-notifications),
  [snooze messages and manage their return](emaild.md#snooze-a-message),
  [read conversations](emaild.md#read-conversations),
  [search synced mail](emaild.md#search-synced-mail) across accounts,
  [save a Smart Mailbox](emaild.md#save-a-smart-mailbox),
  [customize folders and offline storage](emaild.md#customize-a-mailbox),
  read formatted or plain-text mail online or offline,
  [mark messages and manage stars](emaild.md#mark-messages-and-manage-stars),
  [archive, move and restore messages](emaild.md#organize-messages),
  [manage junk mail](emaild.md#manage-junk-mail),
  [download attachments](emaild.md#download-received-attachments),
  [review calendar invitations](emaild.md#review-a-calendar-invitation),
  choose a From address, save replies and forwards as drafts,
  [format selected text](emaild.md#format-message-text),
  [reuse a message with templates](emaild.md#reuse-a-message-with-templates),
  [set signatures for verified addresses](emaild.md#set-a-signature-for-each-address),
  [open email links for review](emaild.md#open-an-email-link),
  [manage recent recipients](emaild.md#use-recent-recipients),
  [check spelling locally](emaild.md#check-spelling),
  [check for missing attachments](emaild.md#missing-attachment-reminders),
  [review messages in the local Outbox](emaild.md#review-and-queue-a-message),
  [schedule, change or cancel delivery](emaild.md#send-later),
  [undo a send during the countdown](emaild.md#undo-send)
  and send with [Gmail, Microsoft or Fastmail JMAP](emaild.md#send-a-message)
  or [encrypted SMTP, including Proton Mail Bridge](emaild.md#send-with-smtp).

## Hypr Ecosystem

HyprShelld uses upstream tools for distinct jobs:

- [hyprpaper: wallpaper rendering](wallpaper.md#service-ownership-and-turning-management-off).
- [hyprsunset: Night Light](appearance-automation.md#configure-night-light).
- [hyprpicker: screen color sampling](colors.md#shared-color-picker).
- [hyprlock: manual session locking](lock-login.md#lock-your-session).
- [xdg-desktop-portal-hyprland for screen sharing and capture](settings.md#check-screen-sharing-and-capture).

Palette generation belongs to HyprShelld's Colors feature. Light/dark schedules
and wallpaper selection have their own controls; changing one does not give it
ownership of the others.

## Useful Utilities

- [Open Settings from a terminal](settings.md#open-settings).
- [Open either Searchd mode](launcher.md).
- [Read or generate palette data](colors.md#palette-data).
- [Check shell services](managing.md#check-status).

## Troubleshooting and FAQ

[Find help](troubleshooting.md) for unavailable controls, failed services,
configuration recovery, missing shortcuts, and installation problems.

[Project overview](../README.md)
