# Lock composition and input capture

[User guide](../index.md) · [Advanced](../advanced.md)

The controls below are under **Settings → System → Advanced**. For lock
timing, notification privacy or login appearance, go to [Lock & Login](../lock-login.md).

## Lock screen privacy

Keep **X-ray lock composition** off to avoid showing workspaces through
translucent parts of the lock screen. With X-ray on, Hyprland continues
drawing ordinary windows behind the lock surface. **Blur behind lock
surfaces** becomes available and only shows through transparent areas.
Blur can leave content recognizable. Turning X-ray off preserves the blur
choice for later.

**Incomplete lock screen grace period (ms)** controls how long ordinary
workspaces may continue rendering while the lock screen is incomplete.
The default is 1000 ms. With X-ray enabled, ordinary workspaces remain
part of the composition regardless of this cutoff.

## If a lock screen fails

**Allow another session-lock client** permits another eligible lock client
after the first reaches a locked or denied state, or goes missing.
Hyprland does not automatically start the replacement. Leave this off
unless you understand how your lock client recovers. Only test lock
changes when you have a safe way to regain access.

## Input capture

These controls affect clients that already have capture access.
[Permission rules](../permissions.md) decide who can request that access.

- **Send modifiers to input capture** forwards future modifier changes
  such as Shift to the active capture client. While forwarded, ordinary
  apps and input methods stop receiving those changes.
- **Reject invalid capture barriers** checks that each new barrier matches
  a complete edge of exactly one display. The default rejects invalid
  requests. Turning this off allows invalid barriers after a warning.

Changing either setting leaves existing barriers and held modifier states
untouched. Neither option starts or releases an active capture.
