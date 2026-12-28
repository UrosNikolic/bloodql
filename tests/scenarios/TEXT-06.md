# TEXT-06 Hebrew, Arabic and what stands between them read right

**Steps.** Open a table with names in Hebrew and Arabic, some with a Latin name, a code, a number or a price in them, starting in either, and one longer than its column. Look at them in the rows, in the whole row, in the window of a value and in the export as SQL. Edit one, and type such words in a query. Put a hidden sign that turns the direction around into a value.

**Expected.** Numbers and Latin words are never backwards. What is cut off is the end of the text as it is read, with the three dots there. Statements run from left to right wherever they are shown, with brackets and commas in their places. The caret stands where the next letter goes. A hidden sign turns nothing around.

**Why it exists.** Behind a Hebrew or an Arabic word, 1204 was drawn as 4021 and a mail address backwards.

**Checked by.** `tools/ways.c`, `app/grid.blood`. The window by hand on 28 December 2026.
