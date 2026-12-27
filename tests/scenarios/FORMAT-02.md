# FORMAT-02 Money keeps every cent both ways

**Steps.** Show amounts that are stored in cents, from 0 to 30 digits, below zero, and with a currency. Type them back, with and without commas and the currency. Then type `12,50`, `1.250,00` and `12.345`.

**Expected.** What is typed is exactly what was stored. An amount that could be read in two ways is refused.

**Why it exists.** A comma for the cents would make an amount a hundred times larger.

**Checked by.** `app/formats.blood`
