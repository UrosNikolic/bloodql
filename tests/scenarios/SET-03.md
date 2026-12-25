# SET-03 A mistake in the settings changes nothing in their file

**Steps.** Leave a merge conflict in `settings.toml` and start a new version. Change a setting, open queries. Then mend the file.

**Expected.** The file stays as it is. The first message says which file has a mistake and goes away by itself, opening queries does not repeat it, and changing a setting says why it is not kept. Agents stay out until the file can be read. The mended file counts at once.

**Why it exists.** The next start replaced the whole file with the usual settings.

**Checked by.** `app/owing_tests.blood`, `tools/measure.py`
