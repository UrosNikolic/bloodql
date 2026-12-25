# BOARD-53 A number is never cut off

**Steps.** Show large amounts, amounts of money, shares and nothing at all in number tiles from very narrow to wide.

**Expected.** The number gets smaller when it does not fit, and then shorter, such as €123B. It never ends in dots. An empty result is a dash.

**Why it exists.** A tile showed 899,500… for 899,500,000, which reads as another number.

**Checked by.** `app/board_tests.blood`
