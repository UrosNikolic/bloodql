# CONVEX-38 Ready-made boards and grouping by day on Convex

**Steps.** Open Boards on a Convex project and choose Database health, then Sales. Run `select date(moment(_creationTime)) as day, count(*) from orders group by 1`. Do the same with a project whose times are fields such as `createdAt`, and one without any amounts.

**Expected.** Health shows the number of tables, documents and indexes of the project, its largest tables, and those without a schema. Sales finds the table by its names, `totalAmount` as well as `total_amount`, and takes `_creationTime` when the table has no better time. Every tile has its numbers. The query gives one line per day. Without amounts a message says so.

**Why it exists.** The health board showed zeros and a mistake, Sales found nothing because times are plain numbers in Convex, and date functions could not read what `moment` gave.

**Checked by.** `tools/convex.py` (boards), BOARD-32
