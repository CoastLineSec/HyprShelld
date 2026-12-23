# Browse the calendar on the bar

[User guide](../index.md) · [Time](../time.md)

## Browse the month from the bar

Click a clock set to **Calendar** to open the current month on that display.
Today has an outline, the selected date has a filled background, and a dot
under a date marks an event from a selected calendar. Use the arrow keys to move between dates.
Use the month arrows or Page Up and Page Down to browse across months and years.
Choose **Today** or press **T** to return to the current date.

Click a day or press Enter on it to read its agenda in the popout. All-day
events appear first, followed by timed events in your desktop time format.
Choose **Back** to return to the month you were browsing with the same day
selected. Press Escape or click the clock again to close the popout.

To manage the selected day, use the action at the bottom of its agenda.

- **More details** opens the selected day in Calendard. If an event draft is
  open, Calendard brings it forward. Finish or cancel the edit to see the
  requested day.
- **Open in default calendar** launches your chosen calendar application.
  It opens in its usual view.
- **Choose calendar app** appears when the preferred application is unavailable.
  Selecting a listed application sets the desktop default for calendar files
  and returns you to the agenda. Choose **Open in default calendar** to launch it.

On a fresh HyprShelld desktop, the agenda uses Calendard when it is enabled.
An existing desktop calendar preference takes precedence.

When Calendard is the enabled default and local events are visible, choose
**Add event** to enter a title for the selected day. Leave **All day** checked
or enter a local start and end time. **Save event** adds it to the HyprShelld
local calendar and returns you to that day. On first use, saving the first
event creates the local calendar. Use **More details** for events that span
several days or need other calendar options.

If you change your default app or the calendar becomes read-only while you
are typing, the draft stays in the open form. You can save when Calendard is
the default again and the local calendar is writable.

Select an editable event in the agenda to see its details. Choose **Delete
event** and confirm to remove it. For a repeating event, choose **Only this
occurrence** or **Entire series** before confirming. You can go back from the
confirmation and keep the event. When another calendar is the default, use
**Open in default calendar** to manage its events.

### Choose calendars for a clock

In **Widget order**, choose **Configure** beside the clock and set **Click opens**
to **Calendar**. Each clock starts with local events visible and no shared
calendars selected. You can turn off **Show local calendar events** independently.
The agenda works with Calendard closed or disabled and with another default app.

To include a CalDAV calendar, first [enable calendar sharing in Online
Accounts](../accounts/calendars.md#enable-sharing). Then select it
under **Shared calendars** for the clocks where you want to see it. Splitting
a clock copies its selection to both widgets. Combining them keeps the
selection of the widget you combine them into.

Shared entries show the calendar name and color. They are read-only in the
widget. **Add event** always saves to the local calendar. **Cached** marks
previously downloaded events that may be out of date. Pausing sharing hides
that account’s events from the clock. If a selected calendar is unavailable,
you can leave it selected for when it returns or remove it in **Configure**.
Changing a clock’s selection leaves account sharing and downloaded data intact.

With **No calendars selected**, you can still browse the month. **No local
calendar yet** means the local calendar has not been created. **Calendar
unavailable** means the read failed. If only some calendars respond, the
agenda shows available events with a warning. Reopen a day to refresh it.

**Time settings** opens the shared clock preferences. The first weekday follows
Calendard’s **First day of the week** preference, which defaults to your region. [Calendard guide](../calendard.md)

To turn off every Date & Time entry together, use **Settings → Apps & accounts → Components →
Bar Widgets → Date & Time**. Their preferences, positions and individual
visibility choices stay saved. Shared time formatting continues to apply to
lock and login clocks.
