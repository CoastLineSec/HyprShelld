# Browse apps and pin favorites

[User guide](../index.md) · [Launcher](../launcher.md)

## Configure Searchd in Settings

Open **Settings → Desktop & panels → Search & launcher**. You can also open
that page from a terminal.

```bash
hyprshelld-settings --route settings.searchd
```

Choose a tab for the settings you want.

- In **Experience**, select **Full launcher** or **Search bar** under **Default
  interface**. This choice saves immediately.
- In **Applications**, turn **Application results** on or off and edit Favorites.
  The switch saves immediately. Favorites use their own Save button.
- In **Files & folders**, use **Save folders** for folder/traversal changes and
  **Save content indexing** for extracted sources, input size, and excerpts.
- In **Web**, turn **Web search result** on or off and select **Search engine**.
  Both changes save immediately.

If a save fails, read the warning before continuing. A selected control is not
proof that it was saved. Conflicting Favorites or file-search changes offer
**Load newer** or **Keep draft**. Review before keeping a draft against the
newer saved values. Changes are not merged automatically. General
[Settings guidance](../settings.md) explains read-only controls and recovery.

## Browse and filter

Select **Applications** in the Full launcher.

1. Choose **Favorites**, **All**, or Development, Internet, Office, Graphics,
   Audio & Video, Games, System, Utilities, or Other.
2. Start typing to filter the selected application category. Search matches
   names and application-provided descriptive text, including partial names.
3. When new search text returns results, the best match is highlighted.
   A resting pointer leaves it selected. Move the pointer, scroll through the
   grid or use the arrow keys to choose another app. Press **Enter** to open
   the highlighted app. If you press **Enter** while results are still loading, press it again once they appear.

Clearing the search or changing categories keeps your selection if the app
is still listed.

For an app with additional actions, select its **More actions** button or
focus its tile and press **Menu** or **Shift+F10**. The drawer lists the actions
provided by that application, such as opening a new window. It does not invent
actions for apps that do not provide them. Arrow keys move within the drawer,
Enter or Space activates an action, and Escape closes the drawer first.

**Ctrl+F** returns focus to the query field. In the top-level source picker,
arrow keys change categories and **Tab** moves to the query field. **Down**
from the query enters the results. Result lists support **Home/End** and scroll
to the selected item.

A successful launch closes Searchd. A rejected request keeps it open with an
explanation, so you can retry or choose something else. Application visibility
and available actions follow the installed desktop entries. Searchd is not a
shell-command runner and does not search clipboard history.

## Favorites

1. Open **Settings → Desktop & panels → Search & launcher → Applications**.
2. Find an installed app in **Add applications** and select it.
3. Use the up/down buttons to change its position or **×** to remove it.
4. Select **Save favorites** to save the whole list in that order.

You can keep up to **64 unique applications**. **Restore defaults** immediately
resets Favorites to an empty list. It does not uninstall applications.

Missing applications stay listed in Settings as **Missing application ·
desktop ID preserved**. Select **Repair** and choose an installed replacement,
or remove the missing favorite and save. Searchd omits missing apps from the
grid without deleting their saved positions. Reinstalling the matching
application makes its favorite available again. Turning **Application results**
off also preserves the list.
