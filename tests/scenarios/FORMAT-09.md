# FORMAT-09 A filter takes what is seen and asks for what is stored

**Steps.** Filter a UUID in bytes, an amount in cents and a time in milliseconds, by typing the UUID, `12.50` and `2026-12-31` in the row of conditions, and with Only rows with this value. Open the conditions again. Then ask for `0194`, `12,5` and `2026-06-31`.

**Expected.** The statement has the stored bytes and numbers, and a day is all of its 24 hours. The conditions still say what was typed. What cannot be stored is said and never asked.

**Checked by.** `app/formats_tests.blood` and `formatting` in `tools/measure.py`
