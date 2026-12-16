# Emaild

[User guide](index.md) · [Components](components.md) · [Online Accounts](online-accounts.md)

Emaild is HyprShelld's optional email application. It opens in its own window,
follows the desktop's colors and typography, and keeps account access separate
from the application itself. Connecting Email in Online Accounts does not give
Emaild access until you explicitly enable that account for Emaild.

## Open Emaild

Enable **Emaild** under **Settings → Components → Shell Applications**, then
open it from Searchd, your application menu, or a terminal:

```sh
hyprshelld-email
```

On first launch, choose **Open Online Accounts** to set up an account. If
Emaild cannot read your local account information, it shows an error and
offers **Reload status**. Reloading checks the local service.

After setup, select an account to see its access and storage status. In a
narrow window, use **Back** to return to the account list. Choose **Manage
Online Accounts** there to change access or pause an account.

## Give an account access

Email connection and Emaild access are two separate decisions:

1. Open **Settings → Online Accounts** and connect Email for a supported
   provider. The connection check authenticates only the bounded provider or
   mail endpoints described in [Connect Email](online-accounts.md#connect-email).
2. Open that account's **Email** card and choose **Enable in Emaild**.
3. Use **Allow Emaild to run in the background** to choose whether that
   account may operate while the Emaild window is closed. This records a
   separate permission; Emaild currently does not start mailbox synchronization.

The saved activation is bound to that exact account connection and credential
generation. Emaild receives a non-secret profile description. Passwords and
provider tokens stay under Online Accounts' control; they are not exposed to
the Emaild window or saved in Emaild's database.

**This version shows account status only.** Emaild creates a private local
profile for the enabled account. Downloading folders and messages and sending
mail are unavailable. An enabled account can appear with no downloaded mail.

## Change the window layout

Emaild follows the [desktop control style](appearance.md#choose-a-control-style)
for account selections, panels, dialogs and buttons. Change it in
**Settings → Appearance**. The choice applies while Emaild is open.

Choose **Preferences** to save the layout to use when messages are available.

- **Message list density** — Comfortable includes previews. Compact hides them.
- **Reading pane** — show messages beside the list or open them separately.
  A narrow window always uses one page at a time.

Choose **Save** to keep your choices. If saving fails, the dialog stays open
with your edits. If the configuration service disconnects, wait for it to
reconnect and review your choices before saving. Closing the dialog with
unsaved changes asks before discarding them.

Remote images remain disabled in the stored Emaild policy. No message renderer
or remote-image request is started, and Emaild does not add mail content to
Searchd.

## Pause or remove one account

Use the account's Email card in **Settings → Online Accounts**:

- **Pause Emaild** blocks new credential leases, asks the engine to checkpoint
  the exact active generation, and retains the profile plus any local drafts,
  queued work and other retained state.
- **Retry pause** appears when that safety acknowledgement could not be
  confirmed. Access remains fail-closed while you retry.
- **Remove from Emaild** safely pauses first, then removes the Emaild binding.
  An empty local profile is removed. A profile containing protected local work
  is retained without account access so drafts or uncertain queued work are not
  silently destroyed. The underlying Online Account Email authorization
  remains connected.
- **Disconnect** removes the Online Account Email authorization and its
  dedicated credentials. Remove the account from Emaild first.

Pausing or removing access never deletes provider messages. A successful pause
also does not claim that previously submitted remote work was reversed.

## Turn Emaild off

Disable **Emaild** under **Settings → Components → Shell Applications**. The
engine first checkpoints its profile stores and reports a generation-bound
safety acknowledgement. Emaild then disappears from HyprShelld search results
and launch requests are blocked.

Disabling the application retains its preferences, profiles, drafts, outbox and
other local state. Re-enable it to use those stores again. Component disablement
does not disconnect an Online Account or revoke provider-side authorization.

## Storage, privacy and troubleshooting

Emaild uses a private catalog plus a separate private database for each enabled
profile. The directories are owner-only, and unsafe links, ownership or file
types are rejected instead of followed. This protects the store from accidental
sharing; it is not a claim that the local mail database is encrypted at rest.

If Emaild says it is unavailable, check that both `hyprshelld-emaild.service`
and the HyprShelld configuration service are running. Closing and reopening the
window does not repair a locked keyring or a provider connection; review that
account in Online Accounts instead. Do not delete Emaild's data directory to
clear an activation or pause error, because it may contain retained drafts or
queued work.

An account shown as **Enabled for Emaild** has a saved activation receipt.
Open Emaild to inspect the engine's current local status. **Emaild pause not
confirmed** means new credential leases are blocked but the exact engine pause
acknowledgement is still missing; choose **Retry pause** before disconnecting
Email or removing the Online Account.
