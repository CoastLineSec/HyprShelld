# Preview Markdown

[User guide](../index.md) · [Notepadd](../notepadd.md)

## Read a local note

Select a saved local note, then choose the book icon or **More actions →
Read note**. The editor shows the formatted note and its pictures. Click the
star to pin the note, or check a task in a simple Markdown checklist.
**Ctrl+Z** undoes a change.

Choose **Markdown** in the status bar or press **Esc** to edit the source.
Heading, bold, italic, checklist and link buttons insert Markdown and return
to editing. The image button adds a [picture](notepad-pictures.md).

## Preview while editing

Choose **Markdown** (**MD** in a small window) or press **F8**. Each tab
has its own preview. Type on the left and read the formatted result on the
right. Narrow windows put the preview below the editor. Scrolling either
pane moves the other by the same fraction of the document. Press **F8**
again or use **×** in the preview to close it. Saving keeps your source
text, including Markdown punctuation.

Use headings, emphasis, links, lists, quotes, tables and fenced code. For
example, type this in a blank tab.

````markdown
# Weekend on the coast

- [x] Pack binoculars
- [ ] Charge the camera

| Stop | Time |
| --- | ---: |
| Inlet | 08:15 |
| Lighthouse | 10:30 |

```python
def minutes(km, pace=4):
    return round(km / pace * 60)
```
````

Edit `[ ]` and `[x]` in the source to change a task. A language name on
the opening fence enables syntax colors for recognized languages. Code
Mode works independently with **F9**.

The preview shows raw HTML as text and image descriptions in brackets.
It loads neither local pictures nor remote images. Web links ask before
opening your browser. Other destinations are inactive. Exported PDFs can
contain web links, which your PDF reader handles.

Preview supports up to 256 KiB of Markdown. Very long paragraphs, deeply
nested structures or large lists and tables may exceed layout limits.
The source stays editable. You can print a smaller selection or turn off
**Render Markdown** to print the source.
