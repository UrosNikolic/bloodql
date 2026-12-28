# CONVEX-36 Pasting only an address or only a key asks for the other one

**Steps.** Choose Add a database. Paste the Cloud URL of a deployment with `https://`, then without it, then only a deploy key, then the address of the dashboard, and press Return each time. Do the same with a link to D1 that has no token.

**Expected.** The form opens for Convex with what was pasted filled in, and the keyboard stands in the field that is missing. The key shows as dots. The address of the dashboard is refused with words that say where the Cloud URL is. Every engine shows its whole name at the top of the form, at every width.

**Checked by.** `app/convex_tests.blood`, by hand for the form
