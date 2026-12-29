# TRINO-09 A plan is one tree, whatever number of parts it has

**Steps.** On Trino, press Explain and then Measure on a join of two tables with a filter, a group and a limit.

**Expected.** The steps form one tree, though Trino sends a part for each group of computers. Both tables are named in full. The measured plan has the rows and the time of every step, the time of planning and the whole time, and says which step did the most.

**Checked by.** `app/trino_tests.blood`, against the server `tr484` of the lab.
