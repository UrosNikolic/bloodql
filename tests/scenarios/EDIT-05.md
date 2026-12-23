# EDIT-05 Colouring survives unfinished SQL

**Steps.** Colour text that ends inside a quote, comment or escape.

**Expected.** Every byte is covered once and nothing crashes. Looking for a comment sign once cut a Japanese character in half.

**Checked by.** `app/editor.blood`
