# Calendard

Calendard is HyprShelld's optional calendar application. It opens in its own
window and follows your desktop's colors, font and time format. Your local
calendar works without an online account or an internet connection.

## Open your calendar

Open **Calendard** from Searchd, your application menu, or a terminal:

```sh
hyprshelld-calendard
```

To open a particular day, pass its local calendar date in ISO format.

```sh
hyprshelld-calendard --open-date 2028-02-29
```

A date request opens Day view in the existing Calendard window or starts the
application. If you have an event or preferences editor open, finish or cancel
your edit first. Closing the editor takes you to the most recently requested
day and clears any previous search.

The application starts independently; opening it does not start HyprShelld's bar,
wallpaper management or automatic locking. The user session needs a working
systemd user manager and the installed HyprShelld configuration/component services.

Choose **Month**, **Week**, **Day** or **Agenda** using the tabs above the calendar.
In a smaller window, choose the view from the dropdown and use the menu button to
open the sidebar. Use the arrows to browse dates and **Today** to return to today.

In **Month**, a count such as **+3** beside a date means three more events are
scheduled. Select the day to see the list below the grid. With the grid focused,
use the arrow keys to move between days.

**Week** and **Day** show all-day events above the timeline. Overlapping
appointments appear side by side. If too many overlap to fit, choose
**Busy calendar · view all events in Agenda** to read the full list.
In the timeline, move between time slots with the arrow keys and press Enter
to start an event at the selected time.

Search matches event titles, locations and calendar names in the displayed date
range. The result list identifies that range; browse another range to look
elsewhere. This is a local search of loaded calendar events, not a search of
your files, email or every historical event. Choose a date heading in the results
to clear the search and open that day. Press Esc in the search field to clear
it and return to the selected view. Account errors and retained-data warnings
still apply to results.

The sidebar groups calendars by account, with a separate **On this computer**
group. Calendar colors and names also identify events in the agenda. Each source
has its own availability and access status; one unavailable account does not
turn your local calendar into a read-only calendar.

## Connect online calendars

Choose **Online Accounts** in the sidebar to open the account settings. Connect
a supported calendar account, then explicitly enable its calendar sharing after
reviewing the privacy explanation. See [calendar sharing](online-accounts.md#share-calendars-with-applications)
for backend requirements, account support and retained-data behavior.

Connecting an account alone does not download events. Shared calendars use
Evolution Data Server (EDS); the qualified managed-calendar backend is required
for online sharing. A normal installation with stock EDS can still use local
Calendard without that sharing capability. Google and Microsoft first sign in
for identity only. Their separately authorized provider-API Calendar connections
are retained, but are not currently published as EDS sources and do not appear
in Calendard.

To see events in the bar, [choose shared calendars for each clock](time.md#choose-calendars-for-a-clock).
The clock can display shared events while Calendard is closed. Use Calendard
or your preferred calendar app to manage those events.

## Add and edit events

When you [add an invitation from Emaild](emaild.md#review-a-calendar-invitation),
Calendard checks the available calendars before opening an editor. Finish any
open edit first. Review the suggested calendar, times and location, then
choose **Save** to add your personal copy or **Cancel** to leave it out.

Choose a [default destination in Emaild](emaild.md#choose-which-emails-become-calendar-events)
to preselect a calendar for new events. Automatic additions are optional
and limited to the local calendar. If the local calendar is missing, save
a local event manually first.

When [reviewing a schedule change](emaild.md#review-a-reschedule-or-cancellation),
compare the original and proposed details. Overlap warnings cover the proposed
times in available calendar caches. Check your schedule again after changing
times manually. If a conflict check is incomplete, Calendard warns you.
Use **View Original Email** to return to the linked message.

Use **Copy**, **View map** or **Directions** below a physical event location.
Review the destination before opening it. This works even for read-only events
and uses the desktop [Maps preference](settings.md#maps).

1. Select a day and choose **New event**, or press Ctrl+N.
2. Choose a writable **Calendar** and enter a title, start and end, and optional
   location and notes. New events initially use the local calendar when it is
   writable. Editing an existing event keeps its original calendar.
3. Choose **All day** for an event that belongs to dates rather than a time.
   **Last day** includes that date: a one-day event has the same first and last day.
4. Choose **Save** or press Ctrl+Enter. The editor closes after the calendar service accepts the save.
   For an online calendar, that is not a separate confirmation of provider upload.

Select an agenda event to edit it or choose **Delete** and confirm removal.
Cancelling an edit leaves the saved event unchanged. Closing with an unsaved draft
asks before discarding it. If a save fails, keep the editor open: your draft remains
available while you review the error.

Views use the computer's current time zone and the desktop's time format.
The editor's **Event time zone** controls the zone in which the event's times
are entered. Search the zone list by city or region, or choose UTC. This does not
change the computer's time zone. All-day events belong to dates, not a time zone.
A time skipped or repeated during a daylight-saving change cannot be entered
unambiguously here. This also applies when you drag an event. Choose another
time or keep the original times and edit just the title or notes.

If another client has changed the event since you opened it, Calendard asks you to
reload before saving. This catches detected stale edits; it is not an exclusive
lock against another application writing at exactly the same time. After a timeout,
refresh and check the event before retrying, because the service may have saved it.

### Repeating events

Use **Repeat** to choose daily, weekly, monthly or yearly repetition and its
interval. Weekly events let you select the repeat days. Choose whether repetition
ends after a number of events, on a date, or never. If the calendar cannot
store the chosen end date in the event's time zone, choose an earlier date.

When opening a repeating event, choose whether to edit **Only this occurrence**
or **The entire series**. Switching scope with an unsaved draft asks before
discarding that draft. Deleting a repeating event also asks which scope to remove;
deleting the series includes its exceptions.

If the series already has skipped or individually changed occurrences, you can
edit its title, location and notes for the whole series. To change a date or time,
edit an individual occurrence; Calendard keeps the series schedule, time zone,
event type and repeat rule fixed so its exceptions remain attached correctly.

Complex repeat rules that cannot be represented safely are not silently replaced
with a simpler rule. Read-only explanations and calendar warnings identify
unsupported data. A series that shifts all future occurrences using an advanced
calendar rule may be omitted with a warning until another calendar application
edits it; its saved data remains unchanged. Existing invitations remain read-only:
Calendard does not send invitation messages or RSVP responses. You can
[reply to eligible invitations in Emaild](emaild.md#review-a-calendar-invitation).

### Move or resize an event

In a timeline, dragging an editable event or its resize handle opens a proposed
change in the editor. Review the dates and times, then choose **Save**. Nothing
changes merely because you drag it. You can also open the event and change its
start and end using the keyboard-accessible fields.

### Offline and paused calendars

Downloaded events remain visible when an account is offline, its keyring is
locked, or calendar sharing is paused. If EDS has previously established write
access and still permits cached editing, **Save** and **Delete** remain available
offline. Newly connected calendars do not assume write access before the backend
has established it. Saved offline changes can synchronize when sharing resumes.

Pausing is not an upload receipt or remote rollback. A request may reach the
provider even when its response fails. Calendard keeps failed or unconfirmed
editor drafts open; check the calendar and resolve the error before retrying.
Do not treat a failed save as proof that nothing changed remotely. If a source
disappears or becomes read-only during editing, your draft stays attached to that
source rather than silently moving to another calendar.

## Preferences and shared settings

Open **Preferences** in the sidebar to choose the default opening view, the first
day of the week and the default event duration. **Follow region** uses the region selected in the desktop's
Time settings. These preferences are saved when you select **Save**.
**Restore defaults** selects Month, Follow region and a 60-minute event duration;
choose **Save** to keep those choices.

The 12/24-hour format and regional formatting belong to
[Settings → Time](time.md), not a separate calendar-specific clock setting.
Calendard uses the desktop [control style](appearance.md#choose-a-control-style),
[colors](colors.md) and typography. Change the style in **Settings → Appearance**
to update the calendar, event list and dialogs together.

## Turn Calendard off

In **Settings → Components → Shell Applications**, disable Calendard. This removes
it from HyprShelld's search results and blocks launch requests. It may still appear
in another desktop's application menu, but cannot open while disabled.

Save or discard any open draft first. Disabling refuses while the application has
unsaved changes or an operation is running. Re-enabling makes Calendard available
again without opening it automatically.

Closing or disabling Calendard does not delete saved events, preferences or online
accounts. It does not stop another calendar client or change your default calendar
application. It also does not pause account sharing: use **Online Accounts → Pause
calendar sharing** for that. Calendard does not deliver background reminders.

## Storage and troubleshooting

Events and downloaded caches are stored by Evolution Data Server, not in the shell's settings
file. They persist when Calendard closes. This local event store is not encrypted
by Online Accounts' credential vault. Compatible same-user calendar clients can
access EDS calendars; disabling Calendard is not an access-control boundary for them.

If the local calendar cannot open, check that the `evolution-data-server` dependency
and its calendar services are available, then choose **Retry**. Do not delete EDS
data directories to repair a launch error; they can contain other applications'
calendars too. A warning about an unexpected local source means Calendard left it
unchanged rather than replacing it.

Use **Online Accounts** for keyring, reconnect, or sharing warnings. **Online**
reports the calendar backend's network state, not that every edit is uploaded.
If the Online Accounts service is unavailable, connected-calendar editing is
disabled while events already loaded in this window remain visible. Local
calendar editing remains independent. A loaded date range contains up to 10,000
event occurrences, with a warning when this limit is reached; it does not remove
stored events. Busy timelines limit the number of drawn event chips and offer
**Agenda** to browse and search the loaded occurrences.
**Pause not confirmed** means the backend has not acknowledged that synchronization
stopped. Retry pause in account settings; do not delete source or cache files to
force it. Account removal retains downloaded events and offline changes, and is
not an encrypted-cache erasure operation.

[User guide](index.md) · [Components](components.md) · [Online Accounts](online-accounts.md)
