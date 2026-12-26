# COMPLETE-08 a filter that is complete is left alone, and the next condition starts anew

**Steps.** Stand after a whole condition, after `and` and `or`, inside a bracket, and in a value with an open quote. Take a value that has a quote in it.

**Expected.** After a whole condition Enter is free to show the rows. After `and` the columns come again. A value is closed with one quote, and a quote inside is doubled.

**Why it exists.** A list that takes Enter away from a finished filter would be worse than none, and a wrong quote turns a filter into an error.

**Checked by.** `app/complete.blood`
