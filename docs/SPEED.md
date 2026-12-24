# How we measured

Everything on 24 December 2026, on one Linux computer (AMD Ryzen AI 9 HX 370, 24 threads), on a private off-screen display of 1440x900 at 120 Hz. `bin/measure` runs our half on your own computer.

## The race with DBeaver

| | BloodQL | DBeaver |
| --- | --- | --- |
| Slowest | **70 ms** | 4,658 ms |
| Middle | **57 ms** | 4,572 ms |
| Fastest | **41 ms** | 4,458 ms |
| Memory with a table open | **99 MB** | 686 MB |

- **What ran** was BloodQL at 7440e1d and DBeaver Community 26.2.5 on OpenJDK 27.0.1.1, as packaged by Arch Linux
- **Setup** was the same for both. Each had been opened before, with its first questions answered, and had a PostgreSQL connection saved. DBeaver kept its default panels, with the sample database, the daily tips and the statistics off
- **Order** was in turns, BloodQL and then DBeaver, eleven times each, so both saw the same load. A warm-up pair before that does not count
- **The clock** starts right before the start command. Pictures of the whole screen are taken about every 10 ms, and it stops at the first one where the window stands still, with at least 99.5% of the points as they stay. A splash screen does not count as a window
- **The display** was the same off-screen sway for both, started with `-D noatomic`. Without it, sway holds a new window back for up to 200 ms
- **Memory** is the `orders` table of a demo shop open in both, 222,528 rows in the database. It counts every process of the app, with shared memory split fairly, plus graphics memory. For DBeaver that includes its Chat panel, which is open by default. BloodQL was read twice, 99 and 91 MB, and we use the higher one

| Run | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 | 11 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| BloodQL, ms | 57 | 42 | 61 | 41 | 67 | 57 | 57 | 44 | 59 | 70 | 53 |
| DBeaver, ms | 4581 | 4658 | 4628 | 4550 | 4514 | 4613 | 4569 | 4586 | 4458 | 4572 | 4495 |

## From our own test suite

These run before every merge, and a slower app does not get in.

| Scenario | What | Result |
| --- | --- | --- |
| START-01 | 30 starts, to the first picture with a table in it | 29 ms in the middle, 47 ms slowest |
| START-02 | 10 starts with none of the app's files in memory | 70 ms in the middle, 114 ms slowest |
| START-03 | 60 starts with every processor core busy | 48 ms in the middle, 76 ms for the 57th of 60 |
| SCROLL-01 | Scrolling a million rows by itself | 1,079 frames, 0 dropped, 8.05 ms in the middle |
| SCROLL-02 | Scrolling a million rows with the wheel | 606 frames, 0 dropped, 8.04 ms in the middle |
| MEM-02 | Memory with a million rows loaded | 100 MB, graphics included |

The million rows here are made by the app itself. A million real orders out of PostgreSQL, eight columns each, take 214 MB with every row loaded.
