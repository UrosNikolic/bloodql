# MENU-04 Typing a name with spaces in a menu

**Steps.** Open a menu, type a name that has spaces, and then a letter that does not follow.

**Expected.** The entry with the whole name is chosen. The wrong letter chooses nothing else, so Enter cannot do something nobody meant. A word that no entry begins with chooses nothing, and Backspace starts it again. A name that is typed whole wins over a longer one that begins with it. A space without a word before it takes the chosen entry.

**Checked by.** `app/menu.blood`
