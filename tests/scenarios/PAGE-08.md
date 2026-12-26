# PAGE-08 The footer of a table fits at every width

**Steps.** Open a table with 200 rows and one with 60,000, with and without the keys of Vim. Make the window wider step by step, from 720 to 1440. In the smallest one, press Ctrl K and choose Load all rows.

**Expected.** Nothing runs into anything and no word is cut off. What does not fit is left out, first Import, then Columns, then Load all. The menu of the table and the search have them as well. How many rows there are shows as soon as it fits.

**Why it exists.** In a small window the arrows lay on top of the numbers and the buttons read Imp and Colu. The number of rows was missing, although there was room for it.

**Checked by.** `tools/measure.py`
