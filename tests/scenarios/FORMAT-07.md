# FORMAT-07 Shapes of MySQL and PostGIS are read as text

**Steps.** Read points, lines, areas and groups of them, in both byte orders, with height and measure, with and without a system. Then cut one after every byte, nest one 200 times, and read what is no shape.

**Expected.** Each is well-known text with its SRID. A cut value shows its start, and nothing crashes.

**Checked by.** `app/geo.blood`
