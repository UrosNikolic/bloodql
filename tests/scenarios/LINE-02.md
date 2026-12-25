# LINE-02 A slow line that loses packets

**Steps.** Give the server a delay of two seconds and let it lose one packet in twenty. Run a query and go on typing.

**Expected.** Every key shows at once and none is lost. The answer comes in the end.

**Checked by.** `a_bad_line` in `tools/measure.py`
