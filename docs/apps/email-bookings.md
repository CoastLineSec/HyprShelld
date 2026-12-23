# Turn a confirmation into an event

[User guide](../index.md) · [Emaild](../emaild.md)

## Add a confirmation to Calendar

Open a received message to look for an **Event detected** card above the
body. Choose **Add to Calendar**, check the dates, location and time zone,
then save in Calendard. **Dismiss** hides a suggestion for this session.
A physical address uses your desktop [Maps preference](../settings.md#maps).
An invitation file takes priority over a suggestion from the text.

Emaild checks the readable text locally. It recognizes common English
booking, appointment, meeting, ticket, delivery and travel confirmations
with clear dates and times. For example, a dinner confirmation might say
“Date: January 15, 2027” and “Time: 7:00 PM” on separate lines. With no
specified zone, check the suggested local time, especially when travelling.
A missing end time can produce a suggested one-hour duration. Ambiguous
dates, unsupported zones, quoted replies and multiple schedules may yield
no suggestion. Junk, Trash, Sent and drafts are excluded.

## Choose which emails become calendar events

Open **Emaild → Preferences → Calendar** and select **Save** after making
changes. The first three switches are on by default.

- **Detect events in emails** checks confirmations when you open mail.
  Turning it off leaves manual invitation previews and replies available.
- **Show event suggestions** displays cards above the message. You can hide
  these and still see the outcome of an automatic addition.
- **Detect reservation changes and cancellations** offers a review when
  a message or an invitation file identifies an existing booking. Keep
  suggestions on to see these notices in ordinary email text.
- **Default destination calendar** starts at **On this computer**. Choose
  an active shared calendar to preselect it in Calendard. Saving to it can
  share event details with its provider. If the selected calendar is
  unavailable or read-only, choose another destination in the editor.
- **Automatically add confirmed events** is off by default. Enable it only
  if you want opening a qualifying email to create a local event. This
  setting requires **On this computer** and turns off if you change to a
  connected destination or disable detection.

Automatic additions require Calendard as the enabled default and an existing,
selected local calendar. Emaild checks for a clear English confirmation,
a booking reference and a complete future schedule. Timed events require
an explicit time zone and an end time within 24 hours. Explicit all-day
events can span up to 31 days. Automatic additions check the local calendar
for conflicts. Connected calendars are excluded from that check. For
uncertain dates or overlaps, review the event manually.

Opening a message never sends a reply, imports an invitation attachment
automatically, reschedules an event or removes one. Automatic additions
do not scan unopened messages. The sender and booking reference are
claims in the message. Check unexpected bookings before relying on them.

[Review later changes or cancellations](email-calendar.md#review-a-reschedule-or-cancellation)
