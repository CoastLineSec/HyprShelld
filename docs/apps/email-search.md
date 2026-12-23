# Search across accounts

[User guide](../index.md) · [Emaild](../emaild.md)

Press **Ctrl+F** in a mailbox, type a word or phrase and press **Enter**.
Search starts across all enabled accounts, including messages on other pages
and in other folders. The newest results appear first. The account and folder
appear under each subject, with matching text highlighted.

Choose **Filters…** to narrow the search. You can leave the main field blank
and use one or more filters on their own. For example, to find an unread
invoice, choose the account, enter the vendor under **From**, enter
`invoice` under **Subject** and check **Unread**.

- Select an account to choose one of its folders. **All folders** includes
  synced mail outside the Inbox, including Sent and Trash.
- **From**, **To or Cc** and **Subject** match parts of a name, address or
  subject. Text matches ignore case. Punctuation is literal. Each additional
  filter narrows the results.
- **Doesn’t contain** skips messages with that phrase. For example, use
  `invoice` under **Contains** and `paid in full` under **Doesn’t contain**.
  You can also use the exclusion alone or save it in a Smart Mailbox.
  It only checks headers and any included cached text. Unopened messages
  can still appear until Emaild has their text.
- **Received from** and **Through** include both dates in your local time
  zone. Use `YYYY-MM-DD`. You can leave either date blank.
- **Unread**, **Starred** and **Has attachments** use the information saved
  on this device. A message whose attachments have never been checked can
  be missing from attachment results.
- **Include cached message text** also checks the readable text saved when
  you opened a message. Turn it off to limit matches to headers. Emaild
  keeps up to 128 offline copies per account by default. Search skips attachment
  contents and locally composed drafts. [Find drafts separately](email-drafts.md#find-and-organize-drafts).

Search stays on this device. It never requests missing messages from the
provider. If mail is missing, leave search, sync the folder or use
**Load older**, then search again. Selecting a result opens the original
message and may download it. When a message no longer matches after a
change, it leaves the results.

Press **Down** to reach the list. Use **Up** and **Down** to move,
**Enter** to open and **Newer** or **Older** to page through results.
**Escape** in the field or list, **Stop** while searching, or **Done**
returns to the mailbox.

## Save a Smart Mailbox

1. Open **Filters…** and choose criteria. For example, select an account,
   enter a sender and check **Unread**.
2. Check **Save as a Smart Mailbox**, give it a unique name and choose **Save**.
3. Select the name under **Smart Mailboxes** to see current matches.
   Syncing mail or changing a matching message can change this list.
4. Use the pencil beside the name to change its name or filters. To remove
   it, choose **Delete…** and confirm. Deleting a Smart Mailbox leaves
   the original messages and folders alone.

You can save up to 64 searches on this device. The name and filters survive
restart even when search history is off. **All accounts** includes accounts
you add later. An account-specific search disappears while its account is
paused and is deleted when the local profile is removed. If its folder is
gone, edit the search and choose another folder.

## Control search history

Open **Filters… → History**. **Remember searches for this session** starts
off. When enabled, it keeps up to ten recent searches and their filters in
memory. Choose an entry to edit or run it again. **Remove** deletes one
entry and **Clear history** deletes all entries. Turning the option off,
closing the application or losing account access clears the list.
