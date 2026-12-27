# FORMAT-10 A format in a file works at once, and a mistake in it is explained

**Steps.** Put a file into the folder `formats` that has words for the values of `orders.status`, and one that shows `*_minor` as money. Do it while the table is open. Then save one with a mistake.

**Expected.** The open table changes at once. The file with the mistake changes nothing, and a message says what is wrong with it. The words of a file come as a list when a value is edited.

**Checked by.** `app/formats_own.blood` and `formatting` in `tools/measure.py`
