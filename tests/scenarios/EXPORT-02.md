# EXPORT-02 CSV and TSV read back as they were

**Steps.** Read the files with another program. The texts have commas, quotes, line breaks, tabs and emoji, and some are empty or null.

**Expected.** Every value is as in the database. From PostgreSQL an empty text has quotes and a null has none, which is what its own COPY reads.

**Checked by.** `tools/files.py`
