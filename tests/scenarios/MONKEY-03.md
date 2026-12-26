# MONKEY-03 Agents at work beside somebody in a hurry

**Steps.** The same as MONKEY-01 and MONKEY-02 with an even seed. Two agents are connected all the while and call every tool there is, with sensible and with silly values, and leave in the middle of a question. `python3 tools/monkey.py SECONDS SEED` does the same things again.

**Expected.** Neither the app nor what the agents talk to ever ends by itself, whatever both sides do at the same time.

**Checked by.** `tools/monkey.py`
