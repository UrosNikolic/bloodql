# CONVEX-17 A search index finds words, also beside other conditions

**Steps.**

1. Open a table with a search index and type its field and a space into the filter.
2. Choose `match`, and search for a word, the beginning of one, several words, capitals, an accent, Chinese letters, an empty text and 40 letters without a space.
3. Join the search with `or` and another field, with `not`, and with a second search.
4. Open the filter builder and look at the condition.
5. Ask `match` of a field without a search index.

**Expected.** `match` is offered only where a search index is. Each search finds exactly what the index of Convex finds, with and without the index. The builder shows it as "has the words". Two searches joined with `and` both count. Without a search index the answer says so and names `like`.

**Why it exists.** Two searches in one statement ignored the second one, and a search beside `or` was refused.

**Checked by.** `tools/convex.py`, `app/where.blood` FILTER-16
