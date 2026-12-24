# AGENT-13 Adding BloodQL to an agent from the window

**Steps.** On the page about agents click Add it for me, then Add them, then Undo. Do the same with a settings file that has a mistake in it.

**Expected.** The new lines are shown before anything is written. Everything else in the file stays. Undo brings back the same file, letter for letter. A broken file is left alone and the page says why.

**Checked by.** `tools/measure.py`, `setting_up_agents`
