# MAP-18 The shortest way between tables, as a query

**Steps.** Select two tables in the diagram that are not linked directly, then "Join them". Press "Run as a query". Do it with three tables, with two that nothing connects, in a wide and in a narrow window, and as an agent with `find_path`.

**Expected.** The tables on the way come in, and the links between them light up. The join is written in a card with no word cut off, and nothing of the diagram is behind it. The query opens and gives rows. Escape closes the card. Two tables without a way say so.

**Checked by.** `app/asking_tests.blood`, `app/map.blood`, `tools/measure.py`
