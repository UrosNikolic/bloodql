# CARE-02 A materialized view is filled and refreshed

**Steps.** On PostgreSQL, open a materialized view that was made with no data. Choose Fill it. Right click one with a unique index and choose Refresh, then one without. Look at both under Size and maintenance. Ask an agent to refresh one. Do it on a read only connection.

**Expected.** The empty one says why it cannot be read and offers Fill it, and its rows show right after. With a unique index it is refreshed concurrently, without a question. Without one it asks first and says that nobody can read it meanwhile. Agents find it under `maintain`. Read only refuses.

**Why it exists.** The app said that a view was not populated and left people to write the statement themselves.

**Checked by.** `app/care.blood`, `app/ops_tests.blood`. The window by hand on 28 December 2026.
