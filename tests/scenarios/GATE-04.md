# GATE-04 Broken requests over HTTP

**Steps.** Send bytes that are no request, a head without an end, impossible lengths, two lengths, broken JSON, a message in pieces and one of a megabyte.

**Expected.** What is broken is refused, and afterwards every answer still belongs to its question. What is only unusual works.

**Checked by.** `tools/gate.py`
