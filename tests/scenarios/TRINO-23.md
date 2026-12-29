# TRINO-23 One sign-in in the browser opens every session

**Steps.** Connect to a Trino server where a company has its own sign-in, with Browser under Sign in with. Open four tabs at once and sign in on the page. Open a fifth. Quit and connect again. Sign out in the connection settings and connect once more. Do the same where no window is open, as an agent does.

**Expected.** One page opens for all four tabs, and each of them goes on once that page is done. The fifth and the next start ask nothing, because the keyring has the sign-in together with the server and the user it belongs to. After signing out the page comes again, and somebody else can sign in. Without a window the answer says to sign in there.

**Why it exists.** Most companies put Trino behind their own sign-in, and a page for every tab would be unbearable.

**Checked by.** `app/browser_tests.blood` through `tools/private.py browser`, with the server `tr484` of the lab and its pretend company.
