# EDIT-21 A text that looks like something else has quotes in the review

**Steps.** Type the word `null` into a text cell and set another one to null. Add a space to the end of a short and of a long text. Turn a line break into a space. Open the review.

**Expected.** The typed word is `'null'`, and nothing is `null`. Texts with spaces at an end stand in quotes, and a line break that is the only difference is written as `\n`. Now and After saving never look alike.

**Why it exists.** A typed null and no value looked the same, so nobody saw which one would be saved.

**Checked by.** `app/rows_tests.blood`
