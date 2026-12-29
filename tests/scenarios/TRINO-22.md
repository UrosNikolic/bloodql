# TRINO-22 A row inside of a value shows its names, and no field is lost when it is saved

**Steps.** Open an Iceberg table with a column `array(row(sku varchar, "Unit price" decimal(12,2), "Zed" row("Ok" boolean, at date)))`. Change the value, with its fields in another order. Then write a field that the type does not have. Copy the row as SQL and run it, and copy the table to another catalog.

**Expected.** Every field shows its name, as in `{"sku":"a","Unit price":"1.50"}`. The saved value has every field. The unknown one is refused. The copies are the same as the original.

**Why it exists.** Trino reads a field with a capital letter, and one it does not know, as empty and says nothing. It also makes no day out of JSON inside of a list, so such lists could not be saved at all.

**Checked by.** `app/trino_tests.blood`, against the server `tr484` of the lab, and `tools/trino_copies.py`.
