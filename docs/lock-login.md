# Lock & Login

[User guide](index.md) · [Desktop](desktop.md)

Open **Settings → Privacy & security → Lock & Login**. The Settings previews show layout changes. Only the native lock or login screen accepts authentication.

## Lock your session

Choose **Lock now**, pick **Lock** from Power or run `hyprshelld-lock`. [Arrange the lock screen](desktop/locking.md) and save your draft before locking to see the new design. Hyprlock handles authentication. **Check that the lock screen actually appears before walking away.** Settings can report a running process without knowing whether the session is locked.

## Choose automatic locking

Automatic locking starts **off**. Turn on **Enable automatic locking**, choose an inactivity delay (five minutes by default) and select **Save locking**. Leave **Lock before sleep** on to include suspend and hibernation. Both need automatic locking enabled and the shell running.

<a id="use-the-lock-screen-controls"></a>

[Review sleep behavior and lock-screen controls](desktop/automatic-locking.md). [Keep Awake](desktop/power.md#keep-the-desktop-awake) can also pause idle locking.

## Notification privacy with Hyprlock

Leave **Hide notifications on the lock screen** enabled to hide the count, sender and message. Turning it off can expose the latest app, title and body to anyone at the screen. [Check notification behavior](desktop/locking.md#notification-privacy-with-hyprlock).

## Add the optional login screen

The separate `hyprshelld-login` package provides a Hyprlogin screen through greetd. Installing it keeps your current login manager selected. You can use locking independently.

<a id="remove-the-companion"></a>
<a id="select-login-for-the-next-boot"></a>
<a id="share-a-saved-appearance"></a>

1. [Preview or share the appearance](desktop/login-design.md). A published copy is public on this computer.
2. Keep administrator recovery access available. [Select login for the next boot](desktop/login-startup.md) when ready.
3. To [remove the companion](desktop/login-startup.md#remove-the-companion), restore the previous login selection first and boot into it. Keep the package installed while its service is active.
