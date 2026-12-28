# BOARD-57 Names over a chart that have no room are counted

**Steps.** Open a chart of many series, such as Function calls under Health on Convex, in a narrow window.

**Expected.** The names that fit stand there with their colours, and "2 more" says how many there are besides. With room for all of them, all are there and nothing is counted.

**Why it exists.** The last names were left out without a word, so a chart with six lines looked as if it had four.

**Checked by.** `app/board_tests.blood`
