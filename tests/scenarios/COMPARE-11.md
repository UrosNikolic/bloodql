# COMPARE-11 Compare two deployments of Convex

**Steps.** Open a Convex project, choose Compare under Schema and pick another deployment, such as development against production. Do it with the same code on both sides, with other fields, indexes, functions and crons, with a table that has a schema on one side only, and with a deploy key that may not see the functions. Ask an agent for `compare_schemas` too.

**Expected.** The same code gives Nothing differs, however the documents differ. Otherwise every table, function and cron that differs is listed with a line for each difference, in the words of `convex/schema.ts`. Another layout of the same validator is no difference. A table without a schema is only listed when one side has it. What a key may not see is left out, and a line says so. Nothing offers to run anything, since the code of the project makes all of it.

**Why it exists.** Every table was listed as different, without a word about how.

**Checked by.** COMPARE-11, `tools/convex.py` (boards), by hand
