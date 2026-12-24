# SSH-05 A locked key, a code and a new server are asked about

**Steps.** Connect with a key that has a passphrase, first where no window is, then with a wrong phrase and the right one, from two sessions at once. Connect again. Connect twice to a server that wants a code, and to one that nobody knows, with no and then yes. Close a connection while it asks.

**Expected.** Without a window it says where to do it. The phrase is asked for once and remembered until the program ends, a code every time, and a yes for good. A closed connection takes its question along.

**Why it exists.** ssh used to be told never to ask, so only keys without a passphrase worked.

**Checked by.** `app/secret_tests.blood`
