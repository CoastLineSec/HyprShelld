# Check, reconnect or remove an account

[User guide](../index.md) · [Online Accounts](../online-accounts.md)

## Check or reconnect

Open **Settings → Apps & accounts → Online Accounts**. Opening the page
reads local details. **Check connection** verifies the primary sign-in.
For a missing mailbox or drive, use **Check email** or **Check files**
on the service itself. A check doesn't start a download or activate an app.

| Message | What to do |
| --- | --- |
| Saved · not checked this session | Choose **Check connection** for a fresh result. |
| Verified this session | Check the timestamp, then check the service and its app permission separately. |
| Server unavailable · account retained | Check connectivity and retry later. The saved account remains. |
| Keyring locked | Unlock the keyring and try again. If you changed keyrings, the previous collection may still need unlocking. |
| Reconnect required | Choose **Reconnect** or the affected service's **Reauthorize**. Use the original account and organization. |
| No drive available | Try **Check files** when a OneDrive is available. |
| Removal pending | Unlock the keyring and check for a pending calendar pause. Retry the incomplete step. |

Fastmail can require a new sign-in after an interrupted renewal. Retrying with a different identity won't replace the saved one.
For Nextcloud, reconnect the account before reconnecting its calendars.
Check app permissions after replacing a connection.

## Remove a local connection

1. Finish pending transfers and edits. Review [Emaild drafts and queued mail](../apps/email-access.md).
   Save pending [contact edits](contacts.md#pause-or-disconnect) and disconnect
   linked Contacts. [Pause calendar sharing](calendars.md#pause-and-retain-downloaded-calendars)
   and wait for confirmation.
2. To remove an individual service, choose **Disconnect** on its card where
   offered. Removing the last service can remove a standalone entry.
3. To forget the entire connection and its saved credentials, choose
   **Remove from this computer** and confirm. Leaving the page won't cancel
   removal. Wait for completion.

Local removal keeps remote files, mail and calendars. It can leave downloaded
data on this computer, including EDS events and offline changes. Requests
already sent may still finish.

## Revoke access at the provider

Check the provider's connected apps even if you cancelled local setup after
browser approval. Remove the app grant or revoke the app password in the
provider's account settings. Nextcloud lists app credentials under
**Security → Devices & sessions**. A Microsoft organization may control
its own grants. [Proton companions](proton.md) stay signed in separately.

## Privacy and troubleshooting

Try **Reload accounts** if the service is unavailable. The account service
runs separately from the bar. [Read its log](../setup/services.md).

Account metadata normally lives in
`~/.local/share/hyprshelld/accounts/accounts.json` under `XDG_DATA_HOME`.
The keyring stores credentials separately. Deleting the file won't remove
them. Preserve a damaged file and restore a known-good private copy before
restarting the service. Never post account files, credentials or authorization
links in a report.
