# Read a message

[User guide](../index.md) · [Emaild](../emaild.md)

Select a message in an account folder or combined mailbox. Emaild checks the
account's local copy first. When there is no copy, it asks the provider for
the selected message. Browsing the list or syncing a folder only loads
headers. Opening a message leaves its server read status unchanged.

When a message includes HTML, the **Formatted** view uses your desktop
colors and control style. It keeps headings, lists, tables, quotes and basic
emphasis. Sender colors and complex layouts may look different. Image
descriptions can appear in place of pictures.

- Choose **Plain text** to read without formatting. Choose **Show formatting**
  to switch back. This choice applies to the open message.
- Emaild uses the sender's plain-text alternative when available. For HTML-only
  messages it extracts readable text. If the renderer is unavailable or fails,
  the reader automatically shows text. A plain-text message displays markup
  literally.
- **Remote content blocked** means the reader keeps scripts, remote pictures,
  tracking pixels and other external resources disabled. The message itself
  cannot navigate to a website.
- Choose **Review links** to inspect the actual host, full destination and
  sender's label. Use the arrows to check each destination. Emaild shows up
  to 24 web links from newly fetched messages and local .eml previews.
  Older offline copies may have no list. Checking the list stays offline.
- **Open in browser** hands the displayed HTTPS address to your desktop.
  Opening it can tell the sender you read the email. HTTP, numeric or local
  hosts, internationalized names, nonstandard ports and apparent differences
  between the label and the site prompt a warning and disable opening.
  These checks cannot tell you whether a site is trustworthy.
- **Offline copy** means the message came from this device. You can reopen
  saved messages after restarting Emaild while the account stays active.
- **Headers only** means the body is unavailable or still loading. Choose
  **Read message** if offered. After a connection problem, choose **Try again**.
  If Emaild asks you to sync, refresh that folder and reopen the message.
  Older Gmail, Graph and Fastmail JMAP headers need this once to associate
  them with the provider's original message.

Emaild accepts up to 512 KiB of UTF-8 text per version of the body. If the
formatted version exceeds the limit, the reader can still show a usable
plain-text alternative. If neither version is readable, the header stays
available along with any attachments Emaild could identify. See [Send a message](email-send.md).

Emaild keeps downloaded messages in its private local database up to the
[limit for that account](email-notifications.md#customize-a-mailbox). Each copy includes plain text, any filtered formatting and a list
of attachments with names, types and sizes. Emaild does not encrypt this
database itself. Older copies can be fetched again after eviction. Removing a cached header also removes its body. This
can happen when refreshing an API folder drops older messages from the
current batch. Use **Load older** to find them again.

## Change the window layout

Emaild follows the [desktop control style](../appearance.md#choose-a-control-style)
for account selections, panels, dialogs and buttons. Change it in
**Settings → Appearance**. The choice applies while Emaild is open.

Choose **Preferences** to change [conversation grouping](email-snooze.md#read-conversations),
list spacing and the reading layout.

- **Message list density** — Compact reduces spacing in Local drafts. For
  messages, Comfortable includes previews and Compact hides them.
- **Reading pane** — show messages beside the list or open them separately.
  A narrow window always uses one page at a time.

Choose **Save** to keep your choices. If saving fails, the dialog stays open
with your edits. If the configuration service disconnects, wait for it to
reconnect and review your choices before saving. Closing the dialog with
unsaved changes asks before discarding them.

Emaild keeps remote images disabled in messages and local previews. Mail
content stays out of Searchd.

[Download an attachment](email-downloads.md) · [Reply or forward](email-senders.md#reply-or-forward-a-message)
