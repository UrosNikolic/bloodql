# FORMAT-14 Times that Convex keeps as numbers show as dates

**Steps.**

1. Open a table of Convex with fields such as `createdAt`, `paid_at`, `startTime` and `responseTime`, all `v.number()`, some with milliseconds of today, some with seconds, small numbers, null or nothing.
2. Edit one with F2, choose a day in the calendar, review, save.
3. Edit `responseTime` and type a number.
4. Filter by a value of it from its menu, copy the row, export the table.
5. Run `select _creationTime, createdAt from` the table and `return await ctx.db.query("…").collect()`.
6. Choose Show as and As stored, then Date and time again.

**Expected.** Milliseconds of 1980 to 2100 under such a name show as a date and time in UTC, everything else stays the number it is and stands on the right. The calendar opens for a date and an empty field, and not for a small number. Milliseconds are saved. Copies of the stored row, exports keep the number. Answers of SQL and JavaScript show the same dates, in columns wide enough for them. As stored is remembered.

**Why it exists.** Convex has no type for a time, so nearly every project showed 1700375210047 in its rows.

**Checked by.** `app/formats.blood` and by hand
