# Reuse text and check spelling

[User guide](../index.md) · [Emaild](../emaild.md)

## Reuse a message with templates

Choose an account and open **Local drafts → Templates**. Each account
has its own library on this device.

1. Choose **New template**. Give it a unique name and add a subject,
   a message or both. Choose **Save template** or press **Ctrl+S**.
2. Select a template by name to preview the subject and plain text.
   Choose **Edit** to rename it or change its contents.
3. Choose **Use template** to start a fresh draft. **To**, **Cc** and
   **Bcc** start empty and there are no attached files. The current
   [From address and signature settings](email-senders.md#set-a-signature-for-each-address)
   apply just as they do in a new message.
4. Fill in the recipients and review the draft as usual. Editing the draft
   leaves the template unchanged.

To reuse text from an open draft, choose **More → Save as template**.
Emaild waits for the latest draft edits to save. It leaves out recipient
fields, attachments, the managed signature and any reply history it can
still identify from the draft's quote marker. Check the preview for pasted
addresses, quoted text and personal details before saving. Changes in this
editor apply only to the new template.

**Delete…** asks for confirmation and leaves existing drafts alone.
If another window changed the template, choose **Save as new** with a
different name to keep your edits, or cancel the edit to reload the library.

Each account can hold 64 templates. Names can use up to 80 characters,
subjects 998 and messages 32,768. Some characters, including many emoji,
count as two.

## Check spelling

Open a draft and choose **Spelling** beside the subject. Choose an installed
dictionary or **Off**. Emaild starts with a dictionary matching your system
language when available. Your choice applies immediately to drafts across
accounts on this device and is remembered when you reopen Emaild.

- Press **F7** to review the next underlined word in the subject or message.
  You can also right-click the word or place the cursor in it and press
  **Shift+F10**. Choose a suggestion with the arrow keys and **Enter**.
  Press **Escape** to dismiss the menu. **Ctrl+Z** undoes a correction.
- **Ignore in this draft** skips the same spelling until you change language
  or close the draft. **Add to personal dictionary** saves the word in your
  local Enchant dictionary for that language. Other applications using that
  dictionary can recognize it too.
- If you have no dictionaries, install a local Enchant provider and a language
  pack. For example, on Arch Linux install `hunspell` and `hunspell-en_us`
  for US English, then close and reopen Emaild.

Spelling checks run locally. They skip recipient fields, email addresses,
web links and quoted lines beginning with `>`. The **Spelling** dialog tells
you when checking stops early. Each field has a limit of 65,536 UTF-16 units
and 128 flagged words. You can always save or send without making corrections.
