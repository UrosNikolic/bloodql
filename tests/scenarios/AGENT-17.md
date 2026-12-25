# AGENT-17 An agent settles a guessed link

**Steps.** Let an agent read the diagram and find a path over a guessed link, then keep it with settle_link, remove another and name a column that is not there.

**Expected.** The path says which links are guessed. After keeping it no longer does. The open window shows the change, and no table moves. The database is not touched.

**Checked by.** `app/agents.blood`, `tools/linking.py`, `tools/measure.py`
