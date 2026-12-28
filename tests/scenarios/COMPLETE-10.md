# COMPLETE-10 A call of a Convex function is completed down to the last argument

**Steps.** Behind `call`, choose a function, and go on inside its arguments, also within objects and lists, in a quote that is still open, and in the second statement.

**Expected.** The call is written with a place to fill in for everything the function needs. Inside, only the arguments that are not there yet are offered, needed ones first, and behind the colon the values that fit.

**Checked by.** `app/complete_convex.blood`
