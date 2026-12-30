# Check the Outbox or cancel a message

[User guide](../index.md) · [Emaild](../emaild.md)

Select the account and open **Outbox** below **Local drafts**. The list
shows up to 50 messages per page and keeps blind recipients and message text
private. Choose **Return to drafts** to cancel a local entry and edit it again.
This restores the saved message, including its From address, Bcc recipients,
reply information and attached files.

| Status | What to do |
| --- | --- |
| **Sending…** | Wait for the provider’s reply. Actions return when the job ends. |
| **Checking…** | Emaild is looking up the existing submission without sending again. |
| **Scheduled** | Check the delivery time and zone. Choose **Reschedule…** to change it or **Cancel schedule…** to return to drafts. |
| **Needs review** | Delivery is paused. Review and reschedule, or cancel the schedule to check the sender and edit the draft. |
| **Pending** | Use **Review & send…** when the message is ready. **Recheck**, where shown, validates a local entry without sending it. |
| **Retry available** | If needed, sync the Inbox to refresh From addresses. **Retry** checks the entry again. Sending still requires a new confirmation. |
| **Needs attention** | Follow the message beside the entry. If the sender has been removed, return to drafts and choose a new From address. If account access changed, review the draft again before queueing. |
| **Accepted** | The provider accepted the message. Choose **Check status** to sync its Sent copy without sending again. |
| **Delivery issue** | Fastmail reported a cancellation or a delivery failure. Some recipients may have received the message. Check Fastmail before composing another copy. |
| **Status unknown** | Choose **Check status** when available. Emaild checks for a submission and can finish filing a confirmed message in Sent. An interruption before submission allows a fresh review. If the outcome stays uncertain, retry and cancellation remain blocked to avoid duplicates. |

During an SMTP upload, Emaild allows up to 45 seconds without progress
while sending the message content. If the connection stops before Emaild
sends the end of the message, **Retry available** lets you review it and confirm a new attempt.
Once Emaild sends that ending, a missing reply means **Status unknown**.
Check status before composing another copy. Emaild never retries by itself.

Pausing or turning off an account interrupts an upload. Emaild waits briefly
for its result. If the account pauses safely, resume it and return any
unfinished message to drafts to review it. If the pause is unconfirmed,
check the Outbox and Sent before trying again. A late result can clear
the interruption, but an uncertain delivery still prevents a safe pause.

If the window loses confirmation of a move, choose **View Outbox**. The
editor protects the last saved version from further changes. If the message
is absent, check **Local drafts** under the same account. After an unexpected
exit, check both folders before creating another message.

[Check provider-specific delivery steps](email-providers.md) · [Review scheduled sends](email-send.md#send-later)
