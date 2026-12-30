# Move a meeting or edit a series

[User guide](../index.md) · [Calendard](../calendard.md)

## Move or resize an event

In a timeline, dragging an editable event or its resize handle opens a proposed
change in the editor. Review the dates and times, then choose **Save**. Nothing
changes merely because you drag it. You can also open the event and change its
start and end using the keyboard-accessible fields.

The editor keeps an existing event on its original calendar. **Delete** asks for confirmation. If you have an editor open when another app requests a date, finish or cancel your changes first. Calendard then opens the latest requested day.

## Change time zone

Views use the computer's current time zone and the desktop's time format.
The editor's **Event time zone** controls the zone in which the event's times
are entered. Search the zone list by city or region, or choose UTC. This does not
change the computer's time zone. All-day events stay on their dates across time zones.
A time skipped or repeated during a daylight-saving change cannot be entered
unambiguously here. This also applies when you drag an event. Choose another
time or keep the original times and edit just the title or notes.

## Repeating events

Use **Repeat** to choose daily, weekly, monthly or yearly repetition and its
interval. Weekly events let you select the repeat days. Choose whether repetition
ends after a number of events, on a date, or never. If the calendar cannot
store the chosen end date in the event's time zone, choose an earlier date.
For an all-day series, Calendar uses the date written in the repeat rule
even if another calendar attached a time to it.

Changing the time or time zone keeps the same repeat dates. Moving the start
of a weekly event that repeats only on its start weekday moves that weekday too,
unless you picked the repeat days yourself. For other weekly patterns, choose a
start date that matches one of the selected days.

Moving the start of a single-weekday event this way, or of a monthly or yearly
event, also moves the repeat end date by the same number of days. Review both
dates before saving. An end date or count you choose yourself takes priority.

For an existing series that ends in 9999, an automatic shift stops at
31 December 9999. A timed series cannot run past the last second of
that day in UTC, which may exclude a late event west of UTC.

When opening a repeating event, choose whether to edit **Only this occurrence**
or **The entire series**. Switching scope with an unsaved draft asks before
discarding that draft. Deleting a repeating event also asks which scope to remove.
Deleting the series includes its exceptions.

If the series already has skipped or individually changed occurrences, you can
edit its title, location and notes for the whole series. To change a date or time,
edit an individual occurrence. Calendard keeps the series schedule, time zone,
event type and repeat rule fixed so its exceptions remain attached correctly.

Complex repeat rules that cannot be represented safely are not silently replaced
with a simpler rule. Read-only explanations and calendar warnings identify
unsupported data. A series that shifts all future occurrences using an advanced
calendar rule may be omitted with a warning until another calendar application
edits it. Its saved data remains unchanged. Existing invitations stay read-only. Calendard does not send invitation messages or RSVP responses. You can
[reply to eligible invitations in Emaild](email-calendar.md#review-a-calendar-invitation).

## Check a change from Emaild

Compare the existing meeting with the proposed details. The overlap check uses available calendars and cached events. If it is incomplete or you adjust the times yourself, check your schedule before saving. Choose **View Original Email** to review the request again.

Below an address, choose **Copy**, **View map** or **Directions**. Review the destination before sending it to the shared [Maps provider](../settings.md#maps).

## Set defaults

Open **Preferences** in the sidebar. Set the opening view, first day of the week and default event length. **Restore defaults** selects Month, Follow region and 60 minutes. Choose **Save**. Regional formatting and 12/24-hour time follow [Time settings](../time.md).
