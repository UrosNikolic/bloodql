# LOOK-03 rings have smooth edges

**Steps.** Open a board with a pie that has one very thin slice.

**Expected.** The round edges and the straight ends of every slice fade into the background, without steps.

**Checked by.** `smooth_ring` in `tools/measure.py`, which looks for half covered pixels along an end that used to be cut hard
