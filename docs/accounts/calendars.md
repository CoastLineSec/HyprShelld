# Share calendars with applications

[User guide](../index.md) · [Online Accounts](../online-accounts.md) · [Calendard](../calendard.md)

A connection discovers calendar names. **Sharing** downloads events to
Evolution Data Server (EDS), where Calendard and compatible apps running
as your user can see them. Sharing starts off.

## Connect a calendar

Open **Settings → Apps & accounts → Online Accounts**. For Nextcloud select
the [saved account](browser.md#add-a-nextcloud-account) and **Connect calendars**.
For other providers choose **Add account**, select the provider and review
access. Use a dedicated app password for CalDAV.

| Provider | Connection |
| --- | --- |
| Apple / iCloud | Apple Account identifier and [app-specific password](https://support.apple.com/en-us/102654). Drive, mail and contacts stay separate. |
| Yahoo | Yahoo login and [app password](https://help.yahoo.com/kb/technical-support/generate-password-access-yahoo-mail-sln15241.html). |
| Fastmail | Select **Calendar connection**. Use the full username and an [app password](https://www.fastmail.help/hc/en-us/articles/360058752854-App-passwords) with calendar access on a plan supporting CalDAV. A saved browser account also needs that separate password. |
| Custom CalDAV | HTTPS discovery URL and dedicated credentials. Use Basic authentication over verified TLS and a single calendar home with directly listed event calendars. |

Choose **Connect**, unlock the keyring if prompted and review the discovered
names. A home can be empty. Discovery skips typed collections such as
address books and trash. A plain subfolder stops discovery because it
could hide calendars. Google and Microsoft API authorizations don't
provide event sync or the sharing switch.

Checking or reconnecting keeps your sharing choices. To include newly
discovered calendars when sharing is already active, pause sharing,
review the list and enable sharing again.

## Enable sharing

1. On the verified calendar connection, choose **Enable calendar sharing**.
2. Review access and select **Enable sharing**. Wait for the result. Check
   Calendard for events. **Sharing enabled** means the backend accepted
   the policy. Sync may still be in progress.
3. To show events in a [bar clock](../desktop/month.md#choose-calendars-for-a-clock),
   select calendars for that clock separately.

If the backend requirement appears, the running EDS backend needs support
for HyprShelld's managed transport and pause requests. A standard EDS
installation can still serve local calendars. HyprShelld doesn't replace it.
[Backend requirements](../../packaging/eds/README.md)

After fixing the issue, choose **Retry calendar sharing**. For a revoked
Nextcloud password, reconnect the account first, then its calendars.

## Pause and retain downloaded calendars

Choose **Pause calendar sharing → Pause sharing**. For **Pause not confirmed**,
choose **Retry pause**. Requests already sent can finish. Closing Calendard
doesn't stop syncing.

Pausing hides those events from the bar. Downloaded events and offline
changes remain in EDS, even after local account removal. The keyring doesn't
encrypt this cache. Compatible apps may still read it and edit writable
calendars. Resuming can upload those changes.
