# Notifications and history

[User guide](../index.md) · [Bar](../bar.md)

## Read active notifications

Click the bell on a display with a bar to open the center there. A dot on the bell
means at least one notification is active. New arrivals appear first. When an
application updates a notification, its text changes in place. Use the × on
an item to dismiss it, or press Escape to close the center and keep the item.
Expired notifications and notifications closed by the sending application leave
the list automatically.

On a standalone bar, the center opens from the bell and detaches. If a dock
on that display appears beside the open center, the panel makes room for the
dock. Dismissing the center closes the gap before the panel shrinks back to
the same bell. In a connected
frame, the bell’s region determines where the panel joins and retracts. In
**Center**, it joins the bar edge. In **Start** or **End**, it also joins the
adjacent frame edge. On a side bar, Start is at the top and End is at the
bottom. A new banner at the same corner sits against the open panel.
Moving the frame to another monitor withdraws its visible banner.

Without the connected frame, a new notification slides into the top corner
of the focused display on the bell’s side. A centered or missing bell uses
the right corner. The card also works when the bar is hidden or assigned to
another display. If a bar panel opens in that corner, the card moves clear
of it and stays in place when the panel closes. The card accounts for
changes to the bar and dock when it appears or a panel opens. Only its
buttons accept clicks unless the card has to cover a panel. In that case
it also blocks clicks through to the panel. Typing stays in the active
window. A fullscreen window or an open notification center on that display
suppresses the card.

Both presentations hide after 15 seconds without a text change, or after
one minute of updates. This leaves the item in the center until it expires
or is closed. Updates do not bring a hidden card back. Critical banners stay
until closed or replaced by a newer critical banner. Press **×** to dismiss
the notification itself. Locking hides the banner without replaying it later.

Emaild alerts can offer **Open**, **Mark read** and **Archive** in the center
and on banners. Group labels indicate when an action applies
to all messages in that alert. Press the arrow keys in the center to choose an
item, then Tab to its actions and Enter to activate one. Press Delete or click
× to dismiss the alert without changing the messages. On very narrow banners,
use the center for actions. Actions are unavailable on the lock screen and
in history. Emaild alerts never enter session history.

## Which service receives messages?

Open **Settings → Notifications** to see who receives app notifications.
The shell starts its private service even when the bell is absent. It also
accepts ordinary app notifications if another provider is neither running
nor registered for D-Bus activation. If your preferred provider has no
D-Bus activation file, start it before the shell.

After a provider exits, HyprShelld waits five seconds to allow it to restart.
If you remove a stopped provider’s activation file, HyprShelld checks again
within about 45 seconds. If an installed provider cannot start, repair that
provider or remove its activation registration.

App messages use plain text. Buttons disappear when the sending app exits.
For a dedicated broker, set `HYPRSHELLD_NOTIFICATION_BUS_ADDRESS`
for the shell and use the same address with the notification service’s
`--bus-address` option. The center shows **Notifications unavailable** until the
provider connects. A connected provider with an empty list shows
**No active notifications**.

Locking closes the desktop center and withdraws the bar and frame notification
indicators. The lock screen hides notification details by default. Open the
bell and select **Privacy**, or choose **Lock screen privacy…** in
**Settings → Desktop & panels → Notifications**. Both links open the same
switch in **Lock & Login**. Open the bell after unlocking to read active
notifications. [Hyprlock notification privacy](locking.md#notification-privacy-with-hyprlock)

## Keep expired notifications for this session

Open **Settings → Desktop & panels → Notifications** and enable
**Session history**. This option starts off. Click the bell, then **History**,
to read the latest 50 eligible
notifications in order of expiry, newest first. Choose **Active** to return to
items that are still open.

A notification must arrive or be updated while history is enabled, then
expire naturally. The service skips items marked transient by their sender
and items dismissed by you or closed by their application. A replacement
uses the latest text and transient flag.

**Clear** empties history and preserves active notifications. Turning off
**Session history** also empties it. The preference is saved. Notification
text is held in memory and disappears when the notification service stops.
