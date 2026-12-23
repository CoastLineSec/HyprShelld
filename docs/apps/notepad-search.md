# Find and replace text

[User guide](../index.md) · [Notepadd](../notepadd.md)

Press **Ctrl+F** to search the current tab or **Ctrl+H** to show both fields.
The counter shows the current match and total. **Enter** in Find or **F3**
goes to the next match. **Shift+F3** goes back. Both wrap around. Press
**Esc** to return to the editor. In a short window, closing Find also
brings back the file toolbar.

- **Aa** matches case by default. Turn it off to find both `Trail` and `trail`.
- **Word** matches whole words. Searching for `trail` skips `trailhead`.
- **Selection** limits the search to text selected before opening Find.
  A short, single-line selection fills in the literal search term. Choose
  **Selection** to restrict the range too. A selection spanning multiple
  lines or longer than 256 UTF-16 units starts with **Selection** on.
  Moving between matches keeps the original range. If a replacement outside
  this mode overwrites the range, select text again before reopening Find.
- **`.*`** turns on regular expressions. With it off, both fields use literal text.

**Replace** changes the current match and moves to the next. If no match
is selected, it first selects one. **Replace All** changes every match in
the search range. Leave the replacement empty to delete matching text.
Press **Ctrl+Z** once to undo the entire batch. Files still need **Save**.
Saved notes and Scratch Pad keep their normal autosave behavior. You can
search a read-only note.

For example, enable **`.*`** and find `walk\((\d+)\)`. Replace with
`hike($1)` to turn `walk(12)` into `hike(12)`. Patterns use PCRE2 with
Unicode and multiline anchors. In the replacement, `$0` inserts the whole
match, `$1` through `$99` insert captured groups, `$$` inserts a dollar
sign, `\\` inserts a backslash, `\n` starts a line and `\t` inserts a tab.

Notepadd highlights the first 5,000 matches. The count, navigation and
Replace All include later matches too. Matches with no visible characters
have no background to highlight. Invalid patterns, unknown capture numbers,
overly expensive searches and replacements exceeding the 2 MiB limit
leave the text unchanged. Simplify the pattern or narrow the selection.
