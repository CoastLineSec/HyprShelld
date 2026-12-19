<p align="center">
  <img src="data/branding/hyprshelld-logo.png" alt="HyprShelld's turquoise-to-blue shell-d on a graphite tile" width="200" height="200">
</p>

<h1 align="center">HyprShelld</h1>

<p align="center"><strong>Your Hyprland desktop, brought together.</strong></p>

<p align="center">
  <a href="#get-started">Get started</a> ·
  <a href="docs/index.md">User guide</a> ·
  <a href="docs/launcher.md">Meet Searchd</a>
</p>

HyprShelld brings a desktop shell, application launcher, local search, and visual
configuration together around Hyprland. Its bar, launcher, and independent
Settings application share colors, spacing and [control styles](docs/appearance.md#choose-a-control-style)
with Calendar and Email.

[![Searchd's full launcher and floating workspace bar over the Quiet Peaks night wallpaper](docs/assets/showcase/hero.png)](docs/assets/showcase/hero.png)

*Product previews use the actual interface with sample data. Select any image
for a closer look.*

## Search your way

One Searchd service, two ways to find what you need:

- **Full launcher:** browse favorite apps and application categories, or select
  Applications, Files, Folders, Settings, or Web to search that category.
- **Search bar:** a compact, keyboard-friendly view that brings enabled sources
  together in order: applications, files, folders, then web search.

[![Searchd's category-driven Full launcher alongside its compact Search bar with applications, files, folders and web results](docs/assets/showcase/searchd.png)](docs/assets/showcase/searchd.png)

*Files and folders are shown with local indexing enabled.*

File indexing is local and opt-in. You choose the folders; content, metadata,
location, and other sensitive search options start off. Web search opens your
default browser only when you select a result—never while you type. Choose from
ten engines, with DuckDuckGo as the default.

[Explore Searchd](docs/launcher.md)

## Make Hyprland yours

Configure displays, window layouts, input, gestures, shortcuts, animations, and
rules through organized Settings pages. Visual demonstrations explain layouts
and appearance, while structured editors handle the details of Hyprland's Lua
configuration. Display changes use a timed Keep/Revert test, and settings that
need a new session can be saved for your next sign-in.

Settings can show desktop status even after the shell stops. While the shell
is running, you can start, stop, or restart individual component services.
The bar, launcher, and desktop overlays each run in a separate process. You can
restart a frozen launcher while the bar and workspace switcher stay available.

[Explore Settings](docs/settings.md) · [Configure displays](docs/displays.md)

## A consistent look, down to the edges

A floating bar on each display keeps workspaces and their applications close
at hand. Adjust its size, spacing, and shared border, and synchronize border
geometry with managed Hyprland windows. Borders wrap the content: increasing
their thickness preserves the space around your widgets.

You can add third-party plain-text widgets to the bar without giving a
downloaded package permission to run code. Settings shows the package identity,
content digest, and requested capabilities before installation. If the contents
change, you choose whether to adopt and enable the update.

[Customize the bar](docs/bar.md) · [Manage components](docs/components.md) · [Shape your windows](docs/appearance.md)

## Colors with a personal touch

Colord creates coordinated light and dark shell palettes from a preset, your
own primary colors, or a wallpaper. Refine individual color roles with the
shared picker, including primary and companion accents. The bar, launcher,
and Settings use the same palette; exporting color data is available for your
own integrations, without automatically rewriting other applications' themes.

[![Colors settings with coordinated light and dark palette previews and the shared color picker](docs/assets/showcase/colors.png)](docs/assets/showcase/colors.png)

[Choose your colors](docs/colors.md)

## From daylight to after dark

Choose a wallpaper for each display, browse your own image folders, or use the
built-in Quiet Peaks day/night pair. Follow light and dark appearance, rotate
a folder on a schedule, and choose transitions such as crossfade, slide, wipe,
zoom fade, or circle reveal. Hyprpaper handles the wallpaper rendering.

Switch the shell's light and dark appearance at fixed times or sunrise and
sunset. Hyprsunset-backed Night Light adds separately controlled screen warmth.
Link automatic appearance to Night Light's schedule, or give them separate
schedules.

[![Quiet Peaks in daylight and at night, with the actual built-in wallpaper pair controls in Settings](docs/assets/showcase/wallpaper.png)](docs/assets/showcase/wallpaper.png)

[Choose wallpapers](docs/wallpaper.md) ·
[Set up appearance schedules and Night Light](docs/appearance-automation.md)

## Connect only what you use

Online Accounts keeps Calendar, Email, and Files authorization independent.
Share qualified CalDAV calendars with Calendard and compatible EDS applications,
validate encrypted IMAP/SMTP access without downloading or sending mail, or
check a WebDAV collection without mounting, indexing, or transferring files. Services
can generally be checked, reconnected, or disconnected independently, while
reusable credentials remain in your system keyring. Experimental iCloud Drive
must be disconnected before reconnecting the primary iCloud Calendar or
removing or changing the primary Email identity; a password-only reconnect for
the same primary Email identity remains available.

Provider-aware setup covers Nextcloud, iCloud, Yahoo, Fastmail, mailbox.org,
Synology, custom standards-based servers, Google Calendar/Gmail/Drive,
Microsoft Calendar/Mail/Files, Dropbox Files, and separately managed Proton Mail
Bridge and Proton Drive CLI companions. Registered and companion-backed provider
access remains service-specific, with bounded connection checks and no automatic
event, message or file consumer. A connected Email account stays off until you
separately enable its non-secret profile for Emaild. Emaild creates a private
profile without requesting folders or messages. On request, it reads folders
and message headers from IMAP, Proton Mail Bridge, Gmail, Microsoft Graph and
Fastmail JMAP. All Inboxes, All Sent, All Trash and All Junk combine
enabled accounts.
Custom delivery folders can join All Inboxes. Each account can
[group related messages](docs/emaild.md#read-conversations), including
synced replies from Sent. Optionally
[schedule inbox checks](docs/emaild.md#schedule-inbox-checks) per account
with network and battery controls. Choose [grouped new mail alerts](docs/emaild.md#new-mail-notifications)
and their preview level separately for each account.
[Snooze an Inbox message](docs/emaild.md#snooze-a-message) on this device,
change its return time or bring it back early from **Snoozed**.
Press **Ctrl+F** to
[search synced mail](docs/emaild.md#search-synced-mail) across accounts,
including message text already saved on this device. You can exclude a phrase
or [save a Smart Mailbox](docs/emaild.md#save-a-smart-mailbox). Opening a message loads its body
on demand and leaves its read status unchanged. You can
[mark messages as read or unread and manage stars](docs/emaild.md#mark-messages-and-manage-stars)
one at a time or in batches. [Organize messages](docs/emaild.md#organize-messages)
to archive them, move them between folders or restore them from Trash.
You can undo the last move in the same session. Separately, you can
[mark junk or restore it to Inbox](docs/emaild.md#manage-junk-mail)
after reviewing what each provider will do.
Emaild shows filtered HTML or plain text and
saves a bounded offline copy. You can download selected attachments, preview
images, PDFs and [calendar invitations](docs/emaild.md#review-a-calendar-invitation),
and save one file or a batch. [Review links](docs/emaild.md#read-a-message)
shows the host before you decide whether to open your browser.
[Mailbox options](docs/emaild.md#customize-a-mailbox) include colors, local
folder names, quiet hours, muted folders and offline retention.

**Ctrl+N** opens a new message. [Format selected text](docs/emaild.md#format-message-text)
with bold, italic and underline. Reply, Reply All and Forward create recoverable local drafts under the
account you choose. [Save a template](docs/emaild.md#reuse-a-message-with-templates)
to start a new draft with just the subject and message. You can also
[review email links](docs/emaild.md#open-an-email-link)
from other apps before creating a draft. Emaild [suggests recent recipients](docs/emaild.md#use-recent-recipients)
from that account’s sent To and Cc fields. [Set a signature for each address](docs/emaild.md#set-a-signature-for-each-address)
and [check spelling offline](docs/emaild.md#check-spelling)
with an installed dictionary or turn checking off. Gmail and Fastmail JMAP let you
choose a default From address for each account. Microsoft uses the verified
primary address for Outlook.com and Microsoft 365. Replies can match a verified
alias in To or Cc. Forwarded attachments are opt-in. During review, Emaild
can [remind you about a missing attachment](docs/emaild.md#missing-attachment-reminders).
Check the saved message and its files, move it to the account’s [local Outbox](docs/emaild.md#review-and-queue-a-message)
or return it to drafts. For verified senders, Emaild prepares the message
and attachments locally. [Send a reviewed message](docs/emaild.md#send-a-message)
through Gmail, Microsoft Graph, Fastmail JMAP or encrypted SMTP and sync its
Sent copy. [Send later](docs/emaild.md#send-later) schedules delivery on this
computer in a time zone you choose. For immediate sends,
[Undo Send](docs/emaild.md#undo-send) gives you 10 seconds by
default to return a message to drafts before it goes to the provider.
[SMTP and Proton Mail Bridge](docs/emaild.md#send-with-smtp) use
the authenticated outgoing email address. Bcc stays out of message summaries
and draft exports. Scripts and remote content stay blocked.

An explicitly labeled experimental iCloud Drive connection uses a qualified,
isolated rclone adapter for bounded service/session validation only. It stays
independent from iCloud Calendar and Email and does not expose browsing,
transfer, mounting, synchronization, writing, or indexing as completed
capabilities.

[Connect Online Accounts](docs/online-accounts.md) · [Use Calendard](docs/calendard.md) ·
[Open Emaild](docs/emaild.md)

## Get started

HyprShelld targets Arch Linux and Hyprland's Lua configuration. The source and
local Arch recipe use Hyprland **0.56.2**, Quickshell **0.3.1**, and hyprsunset
**0.4.0** as their compatibility baseline.

Start with [Getting Started](docs/getting-started.md) and
[Installation](docs/installation.md). These are source-based workflows, not a
supported desktop release. The [user guide](docs/index.md) covers configuration
and everyday use; [build instructions](tools/BUILDING.md) cover source checks.

Running the shell and letting Settings manage Hyprland are separate choices.
Before taking control, read the [managed configuration guidance](docs/displays.md):
takeover replaces your Hyprland entrypoint rather than importing it, and retains
the prior file for recovery. Wallpaper management and file indexing also require
your explicit opt-in.

[Image credits](docs/assets/showcase/README.md)
