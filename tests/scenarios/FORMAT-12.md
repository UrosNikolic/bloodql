# FORMAT-12 An agent chooses and saves formats

**Steps.** Ask an agent to show the amounts of a table as euros, to save a format with words for a status, and to take one away. Try a format there is none of, a column there is none of, and a name with a slash.

**Expected.** `arrange_columns` sets the format of a column, `save_format` waits for the person, and the open table follows. Every mistake is explained.

**Checked by.** `tools/measure.py` in the window, and `app/agents.blood` in the test of all tools
