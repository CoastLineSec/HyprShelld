# Manage an invitation in Calendard

[User guide](../index.md) · [Emaild](../emaild.md)

## Review a calendar invitation

An invitation with a physical location offers **Copy**, **View map** and
**Directions**. Check the actual destination and remove any private details
before opening [Maps](../settings.md#maps). Meeting links are not map destinations.

Select **Download** and **Preview** next to an invitation. An unnamed calendar
part can appear as **invitation.ics**. Where the provider supplies the file,
Emaild can show a single event's start, organizer and location. Updates,
cancellations and recurring events have labels. Treat the organizer as a
claim in the file and check the sender before acting on it.

For a new, single, non-repeating invitation in a received message, choose
**Add to Calendar**. Check the time zone and end time, choose a calendar
and select **Save** in Calendard. If no end was supplied for a timed event,
the editor suggests one hour. This creates a personal copy without sending
a response. Opening the same invitation again checks available calendar
caches for the invitation or its saved copy. If found, Calendard shows
the existing event. Unavailable calendars and changes still in transit
cannot be checked.

With another default calendar, **Open in Default Calendar** hands it a
temporary personal .ics file with the title, location and dates. This omits
the participants, attachments and alarms. The other app controls import
and duplicate handling. Save the original separately if needed.

**View day in Calendard** opens that day using the local time zone. Only
the date goes to Calendard. The preview leaves your calendar untouched and
sends no reply. An all-day event or a floating time keeps its original
date. Emaild recognizes exact Windows time zone names when it can map
them to an installed time zone. If the invitation defines that Windows
zone, its offsets must agree at both ends of the event. An ambiguous
start time or an unknown time zone disables the date button. Check with
the organizer before adding or answering an invitation with an uncertain
time.

For a meeting request, **Accept…**, **Tentative…** and **Decline…** appear
when the organizer matches the message sender and an invited address matches
a verified sending identity on the receiving account. This comparison
cannot prove who sent the message. Check the organizer and select your
invited address, then choose **Create draft**. Review and send the draft
through the usual Outbox. Sending a response and saving a personal calendar
copy are separate actions.

Keep the generated `hyprshelld-rsvp.ics` file and the organizer as the
only recipient. The file becomes the calendar response when sent. Removing
it leaves an ordinary email. The exact filename is reserved for replies.
Recurring meetings and invitations that require delegation are unsupported.

The card supports single-event iCalendar files up to 128 KiB. Multi-event
calendars and unsupported formats may show only text. If the event cannot be opened, choose **Save as…** and review
the saved file in your preferred app. Meeting requests that the provider
does not expose as files may have no attachment to preview.

## Review a reschedule or cancellation

A clear change with the same sender and booking reference, or an invitation
update from the same organizer with the same event ID, can offer **Review
Changes** or **Review Cancellation**. Check the sender before acting. These
identifiers help match the event and do not prove who sent the message.

Calendard checks for a saved personal copy. Compare the proposed schedule
and location with the saved details, check for overlaps, then choose **Save**.
For a cancellation choose **Keep event** or **Remove event…** and confirm.
Older changes are checked against the last recorded sequence or message date.
Edits made in another app may take time to appear.

After you save a personal copy, **View Event** checks for it again. In
Calendard, **View Original Email** returns to the source message when the
same account still has access to it in the original folder. The local link
index keeps up to 4,096 references using opaque account, folder, message and
event identifiers and dates. It does not copy message text into the event.

[Add an event from ordinary email text](email-bookings.md)
