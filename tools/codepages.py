"""Writes app/engines/codepages.h, the letters of the old alphabets that SQL Server keeps text in.

    tools/codepages.py CONTAINER PASSWORD    asks a SQL Server in Docker, which knows them best

Every byte, and every pair of bytes for the four Asian ones, is turned into Unicode by the server itself.
"""

import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SINGLE = {437: "SQL_Latin1_General_CP437_BIN", 850: "SQL_Latin1_General_CP850_BIN", 874: "Thai_BIN", 1250: "Polish_BIN", 1251: "Cyrillic_General_BIN",
          1252: "Latin1_General_BIN", 1253: "Greek_BIN", 1254: "Turkish_BIN", 1255: "Hebrew_BIN", 1256: "Arabic_BIN", 1257: "Lithuanian_BIN", 1258: "Vietnamese_BIN"}
# The bytes a pair can begin and end with.
PAIRS = {932: ("Japanese_BIN", 0x81, 0xFC), 936: ("Chinese_PRC_BIN", 0x81, 0xFE), 949: ("Korean_Wansung_BIN", 0x81, 0xFE), 950: ("Chinese_Taiwan_Stroke_BIN", 0x81, 0xFE)}


def ask(sql):
    """Gives one list of code units for every line of the answer."""
    done = subprocess.run(["docker", "exec", "-i", sys.argv[1], "/opt/mssql-tools18/bin/sqlcmd", "-C", "-S", "localhost", "-U", "sa", "-P", sys.argv[2],
                           "-y", "0", "-i", "/dev/stdin"], input="set nocount on;\n" + sql, capture_output=True, text=True, check=True)
    return [line.strip() for line in done.stdout.splitlines() if line.strip()]


def letters(collation, codes):
    """What the server makes of each of these byte strings, as one number each. 0xFFFD stands for none or for more than one letter."""
    out = []
    for at in range(0, len(codes), 900):
        rows = ",".join(f"({at + i},0x{code})" for i, code in enumerate(codes[at:at + 900]))
        # Only bytes that are put into a column of that alphabet stay what they are.
        got = ask(f"declare @t table (i int, c varchar(4) collate {collation}); insert @t values {rows}; "
                  "select string_agg(cast(convert(varchar(20), convert(varbinary(4), convert(nvarchar(4), c)), 2) as varchar(max)), ',') within group (order by i) from @t;")
        for text in "".join(got).split(","):
            out.append(int(text[2:4] + text[0:2], 16) if len(text) == 4 else 0xFFFD)
    assert len(out) == len(codes)
    return out


def written(numbers):
    """C text of these letters in UTF-8, a hundred on a line."""
    lines = []
    for at in range(0, len(numbers), 100):
        line = ""
        for n in numbers[at:at + 100]:
            n = 0xFFFD if 0xD800 <= n <= 0xDFFF or n == 0 else n
            char = chr(n)
            line += char if n >= 0xA1 and n != 0xAD and char.isprintable() and not 0xE000 <= n <= 0xF8FF and not 0x590 <= n <= 0x8FF and n != 0xFEFF else "".join(f"\\{b:03o}" for b in char.encode())
        lines.append(f'    "{line}"')
    return "\n".join(lines)


def main():
    out = ["// Made by tools/codepages.py from the answers of a SQL Server. Each text has one letter for every byte from 0x80 on, or for",
           "// every pair of bytes, whose second byte goes from 0x40 to 0xfe.", "#pragma once", ""]
    for page, collation in SINGLE.items():
        out += [f"static const char CP{page}[] =", written(letters(collation, [f"{b:02X}" for b in range(0x80, 0x100)])) + ";", ""]
    for page, (collation, first, last) in PAIRS.items():
        alone = letters(collation, [f"{b:02X}" for b in range(0x80, 0x100)])
        pairs = letters(collation, [f"{a:02X}{b:02X}" for a in range(first, last + 1) for b in range(0x40, 0xFF)])
        out += [f"static const char CP{page}[] =", written(alone) + ";", f"static const char CP{page}_PAIRS[] =", written(pairs) + ";", ""]
        print(page, sum(1 for n in alone if n != 0xFFFD), "alone and", sum(1 for n in pairs if n != 0xFFFD), "pairs")
    with open(os.path.join(ROOT, "app", "engines", "codepages.h"), "w", encoding="utf-8") as f:
        f.write("\n".join(out))


if __name__ == "__main__":
    main()
