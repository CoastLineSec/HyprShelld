# Experimental iCloud Drive

[User guide](../index.md) · [Online Accounts](../online-accounts.md)

**This checks a Drive session only.** A green status gives Files no access
to folders or documents. Skip this step if you only want iCloud
[calendars](calendars.md), [mail](email.md) or [contacts](contacts.md).

## Before you connect

This uses the community [rclone backend](https://rclone.org/iclouddrive/)
and Apple's private web interfaces. It requires exactly **rclone 1.75.1**
at `/usr/bin/rclone`. Refresh Online Accounts after installing it. A private,
memory-backed user runtime directory is required. The adapter keeps temporary
configuration separate from your usual rclone settings and browser cookies.

This flow requires the **primary Apple Account password**. Only use it
in a trusted local session. The account service and your user session bus
handle the sign-in. Software running as your user shares that trust boundary.

## Connect experimental iCloud Drive

1. Select an existing iCloud Calendar or Email account in
   **Settings → Apps & accounts → Online Accounts**.
2. Choose **Files → Connect iCloud Drive**. Confirm that the Apple Account
   matches and use the main password for this step. Calendar and Email
   continue to use separate app-specific passwords.
3. Leave **Keep my Apple Account password for reconnect** off unless you
   intend to save it. The keyring retains a reusable session either way.
4. Approve on a trusted device and enter the verification code in Settings.
   The code applies only to this attempt. SMS fallback needs a single trusted
   phone number. Hardware security key flows aren't supported here.
5. Wait for verification and saving. If the account uses Advanced Data
   Protection, the backend requires **Access iCloud Data on the Web** and
   may need additional approval. You can leave Drive disconnected.

## Check or remove the session

**Check Drive session** uses the saved session. If trust expires, reconnect
with the same account. Clear password retention during reconnect to remove
a previously saved password. Stop and wait if Apple rate-limits attempts.

Disconnect Drive first if you need to replace the primary Calendar identity,
remove a primary Email service or change its incoming identifier.
**Disconnect Drive** removes the local session and any retained reconnect
password. Use Apple's account controls separately to revoke remote access.
