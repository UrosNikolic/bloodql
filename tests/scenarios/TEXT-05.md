# TEXT-05 Emoji are drawn in colour

**Steps.** Open a table with a face, a family joined from three people, a flag, a thumb with a skin tone, a heart without and with the sign that asks for the picture, and a fire after letters. In the editor, type such a text, move through it with the arrow keys and select a part.

**Expected.** Each is one picture in its own colours, as wide as any other. The plain heart stays a letter in the colour of the text. The caret stands exactly before and after each picture and never inside one. A window without emoji sets no memory aside for them.

**Why it exists.** They showed as empty boxes on Linux, and a family as four of them. Names, messages and reviews are full of emoji.

**Checked by.** `tools/measure.py`. The editor by hand on 28 December 2026.
