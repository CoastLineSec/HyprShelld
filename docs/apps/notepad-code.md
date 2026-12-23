# Edit code

[User guide](../index.md) · [Notepadd](../notepadd.md)

Press **F9** or choose **Code Mode** beside the tabs. Use the same control
to return to plain text. Each tab, including Scratch Pad, switches independently.
The text, selection, cursor and undo history stay in place. Documents open in
plain text. Code Mode starts with wrapping off unless you have saved a
[wrapping preference](notepad-writing.md#adjust-the-editor) for code.

Use **Ctrl+G** or click the line and column in the status bar to jump to a
line. Wrapped lines keep one number. The current line is shaded. Place the
cursor beside a parenthesis, bracket or brace to see its matching partner.

## Choose a language and indentation

Click the language in the status bar. **Automatic** uses the filename to
choose syntax highlighting. For snippets and Scratch Pad, select a language
such as Python or C++. **Plain Text** leaves the code controls available
without syntax coloring. Notepadd does not run the code.

Set **Tab width** from 1 to 8, choose spaces or tabs and turn **Auto-indent
new lines** on or off. These settings apply to all code tabs and persist
across restarts. You can also reach them through **Preferences → Code Mode…**.
Choose **Defaults** and **Apply** to restore four spaces and automatic
indentation. Changing preferences leaves existing whitespace intact.

With automatic indentation on, **Enter** continues the current indentation
and adds a level after an opening bracket or a Python colon. Select several
lines and use **Tab** or **Shift+Tab** to shift them together. **Ctrl+Z**
undoes the whole operation.

For responsiveness, highlighting skips individual lines longer than 16,384
UTF-16 units. Bracket matching stops at an oversized line, 512 lines or
32,768 UTF-16 units. These limits leave the text available for editing.
