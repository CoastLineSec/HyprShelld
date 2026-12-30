# Link a Proton companion

[User guide](../index.md) · [Online Accounts](../online-accounts.md)

Sign in to each companion yourself. Mail and Drive appear as separate
connections. HyprShelld doesn't install, update or sign out either companion.

## Connect Proton Mail Bridge

Use the [official Linux Bridge](https://proton.me/support/bridge-for-linux)
on an eligible plan. The version check permits final releases from
**3.26.0** up to, but excluding, **4.0.0** at
`/usr/lib/protonmail/bridge/bridge`. On Arch, the `protonmail-bridge`
GUI provides the sign-in and certificate export controls.

The version check alone does not establish compatibility. Both encrypted
mail connections must pass verification. Older HyprShelld builds can reject
the entire account file after a newer Bridge version is saved. Keep a
backup before downgrading HyprShelld.

1. Sign in to Bridge and leave it running. Select the mailbox and note
   its Bridge username, generated password, IMAP and SMTP ports and
   connection modes. Keep your Proton password and two-factor codes in
   Proton's sign-in flow.
2. In Bridge's advanced settings choose **Export TLS certificates**.
   Use the certificate, never the private key. To display the certificate
   fingerprint, replace the example path and run

   ```sh
   openssl x509 -in /absolute/path/to/cert.pem -noout -fingerprint -sha256
   ```

3. In **Online Accounts → Add account → Proton → Email**, enter the
   Bridge-generated details and matching TLS mode. Paste just the fingerprint
   after the equals sign. Select **Check and connect**.
4. [Enable Emaild](email.md#start-reading). Leave Bridge running to check,
   read or send mail.

Both encrypted endpoints use `127.0.0.1`. The keyring stores the local Bridge
password. If ports, mode, password or certificate change, reconnect Email
and update all fields.

## Link Proton Drive CLI

This link checks the signed-in session and metadata for `/my-files`.
**Browsing, transfers and sync are unavailable.**

1. Check that `proton-drive version` reports **0.8.0**.
   Use the [official CLI](https://proton.me/support/drive-cli) on the
   account service's `PATH`. It must be a real executable in a trusted
   directory. Both the file and parent directories must be owned by you
   or root and protected from writes by other users.
2. Run `proton-drive auth login` using the default Linux secret store.
   Complete sign-in in the browser.
3. Choose **Online Accounts → Add account → Proton → Files → Check and link**.

The CLI has a single session for your Linux user. If it changes, relink
the same root or remove the old local reference before adding a different
account. If Settings can't find a new CLI, save work and sign in to the
desktop again.

Removing either connection leaves its companion signed in. To end access
there, use the companion and Proton's own account controls.
