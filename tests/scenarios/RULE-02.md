# RULE-02 an expression with named values

**Steps.** Write an expression with `{value}`, a value used twice, and braces inside quotes.

**Expected.** Every name is asked for once. Braces inside quotes stay SQL. A rule without columns or without `{value}` is refused with a reason.

**Checked by.** `app/rules.blood`
