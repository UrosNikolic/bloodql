# How we measured

Everything on 24 December 2026, on one Linux computer (AMD Ryzen AI 9 HX 370, 24 threads), on a private off-screen display of 1440x900 at 120 Hz. `bin/measure` runs our half on your own computer.

## The race

| | BloodQL | Beekeeper Studio | DbGate | DBeaver |
| --- | --- | --- | --- | --- |
| Slowest | **73 ms** | 2,201 ms | 4,012 ms | 5,571 ms |
| Middle | **62 ms** | 2,016 ms | 3,792 ms | 4,529 ms |
| Fastest | **48 ms** | 1,909 ms | 3,735 ms | 4,364 ms |
| Memory with a table open | **104 MB** | 1,047 MB | 615 MB | 706 MB |

- **What ran** was BloodQL 0.9.0, the file from the download page, with DBeaver Community 26.2.5 on OpenJDK 27.0.1.1 as packaged by Arch Linux, and the AppImages of Beekeeper Studio 6.3.6 and DbGate 7.4.0 from their GitHub releases, unpacked, so neither had to unpack itself first
- **Setup** was the same for all. Each had been opened before, with its first questions answered, and had a PostgreSQL connection saved. DBeaver kept its default panels, with the sample database, the daily tips and the statistics off. Beekeeper Studio kept its demo connection
- **Order** was shuffled in every round, eleven rounds, so all saw the same load. A warm-up round before that does not count
- **The clock** starts right before the start command. Pictures of the whole screen are taken about every 10 ms, and it stops at the first one where the window stands still, with at least 99.5% of the points as they stay, 2 seconds in for BloodQL and 9 seconds in for the others. A splash screen does not count as a window
- **The network** was off for all four, apart from the practice database, so nobody waits for the internet. Beekeeper Studio only opened on our off-screen display that way
- **The display** was the same off-screen sway for all, started with `-D noatomic`. Without it, sway holds a new window back for up to 200 ms
- **Memory** is the `orders` table of a demo shop open in each, 222,528 rows in the database. It counts every process of the app, with shared memory split fairly, plus graphics memory. It is the middle of three readings, five seconds apart. For DBeaver that includes its Chat panel, which is open by default

| Run | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 | 11 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| BloodQL, ms | 58 | 72 | 57 | 53 | 70 | 62 | 48 | 62 | 73 | 50 | 66 |
| Beekeeper Studio, ms | 1983 | 2201 | 2015 | 1948 | 2051 | 2065 | 1995 | 2032 | 2016 | 2123 | 1909 |
| DbGate, ms | 4012 | 3886 | 3735 | 3781 | 3834 | 3830 | 3807 | 3759 | 3753 | 3792 | 3790 |
| DBeaver, ms | 5571 | 4560 | 4559 | 4598 | 4506 | 4529 | 4525 | 4442 | 4364 | 4604 | 4440 |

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
