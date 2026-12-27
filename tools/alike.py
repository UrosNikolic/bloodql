"""Writes app/engines/alike.h, the letters that SQL Server takes for a letter of ASCII, or for two of them, when it looks for a name.

    python3 tools/alike.py    needs the lab with ms22

A server compares names by its collation. With one that knows no accents `sálary` finds the column `salary`, and with nearly
every one a letter of double width does. Whoever hides a column has to know them all, so the server is asked for them.
"""
import os

import lab

COLLATIONS = ("Latin1_General_CI_AI", "Latin1_General_100_CI_AI", "SQL_Latin1_General_CP1_CI_AI", "Japanese_CI_AI", "Turkish_100_CI_AI")
ASKS = """set nocount on;
with n as (select top 65408 row_number() over (order by (select 1)) + 127 as c from sys.all_columns a cross join sys.all_columns b),
l as (select top 26 char(96 + row_number() over (order by (select 1))) as x from sys.all_columns),
t as (select x from l union all select a.x + b.x from l a cross join l b)
select c, x from (select n.c, t.x from n join t on nchar(n.c) collate {0} = t.x collate {0} where n.c not between 0xd800 and 0xdfff) y"""


def main():
    found = {}
    for one in COLLATIONS:
        for line in lab.sqlserver("ms22", "-Q", ASKS.format(one)).stdout.split("\n"):
            if line.strip():
                code, letters = line.split()
                # The first collation that knows a letter has its say, and the shorter answer is the better one.
                if int(code) not in found or len(letters) < len(found[int(code)]):
                    found[int(code)] = letters
    lines = ["// Letters that SQL Server takes for these of ASCII in a name. Written by tools/alike.py, which asks a server for them.", "#pragma once", "#include <stdint.h>", "",
             "static const struct { uint16_t code; char as[2]; } ALIKE[] = {"]
    all_of = [f"{{0x{c:x},\"{found[c]}\"}}," for c in sorted(found)]
    for i in range(0, len(all_of), 12):
        lines.append("    " + "".join(all_of[i:i + 12]))
    lines.append("};")
    with open(os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "app", "engines", "alike.h"), "w") as f:
        f.write("\n".join(lines) + "\n")
    print(len(found), "letters")


if __name__ == "__main__":
    main()
