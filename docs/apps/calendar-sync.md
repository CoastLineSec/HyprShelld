# Share a calendar and check offline changes

[User guide](../index.md) · [Calendard](../calendard.md)

## Make an online calendar appear

1. In Calendard open **Online Accounts**. Choose a supported account and [enable calendar sharing](../accounts/calendars.md#enable-sharing).
2. Check for the calendar under the account name in the sidebar. To see it on the bar, [choose calendars for each clock](../desktop/month.md#choose-calendars-for-a-clock).
3. Select a writable source before saving an event. Check for warnings if sharing is paused or the keyring is locked.

Calendard reads calendars through Evolution Data Server (EDS). Stock EDS supports the local calendar. Online sharing requires the supported managed-calendar backend. Separate Google and Microsoft Calendar API connections do not currently publish EDS calendars.

## If an event did not upload

- A successful save means the local calendar service accepted your change. **Online** indicates the service’s network status. Check the event at the provider to confirm upload.
- When offline, a previously writable calendar may accept cached edits. Sharing can upload those changes when it resumes. A newly connected calendar must establish write access first.
- After an error or timeout, keep your draft open. Refresh and check the existing event before retrying. If another client changed it, reload before saving.
- If the account service becomes unavailable, editing connected calendars stops. Loaded events remain visible and the local calendar works independently.

## Stop sharing

Use **Pause calendar sharing** in Online Accounts. **Pause not confirmed** means the backend has yet to acknowledge the request. Retry in account settings. A pause cannot recall an upload already in progress.

Disabling **Calendard** under **Settings → Apps & accounts → Components → Shell Applications** blocks launch requests and keeps data. Finish edits first. Other EDS clients and the clock can still read shared events. Calendard has no background reminders.

## Recover a missing calendar

Check that `evolution-data-server` and its calendar services are available and choose **Retry**. Never delete EDS folders as a repair step. They may also hold calendars used by other apps.

EDS keeps events and caches separately from saved credentials. Other compatible clients running as your user can access them. Removing an account retains downloaded events and offline changes.

A date range loads up to 10,000 occurrences. If you see a warning, narrow the range. Use **Agenda** when the timeline is crowded.
