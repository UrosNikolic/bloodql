# FORMAT-13 A time with parts of a millisecond keeps all of them both ways

**Steps.** Show 1798399367556.2075 as a time in milliseconds, edit it and save it unchanged. Then type the same time into a column of whole numbers.

**Expected.** It reads 2026-12-27 19:22:47.5562075, and saving it gives exactly the stored number back. The column of whole numbers says how many digits it keeps.

**Why it exists.** Convex writes the time of every document with parts of a millisecond, and a rounded one would no longer find the document.

**Checked by.** `app/formats.blood`
