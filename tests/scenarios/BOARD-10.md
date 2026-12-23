# BOARD-10 Every chart becomes a picture without a window

**Steps.** Draw every chart of the gallery into one PNG, in dark and light. Ask for one that is far too large.

**Expected.** Both pictures exist, are smaller than two megabytes, and take less than a second and a half. The large one is refused with a reason.

**Why it exists.** Agents, reports and exports need pictures on machines without a screen.

**Checked by.** `app/board_tests.blood`
