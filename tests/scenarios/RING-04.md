# RING-04 A new version reads the passwords of the old one without asking

**Steps.** On a Mac, save passwords with one build of the app and read them with another. Try plain ones, signs, letters from other alphabets, one that is all digits, a long one and an empty one. Then read one that a version before 0.9.0 kept.

**Expected.** Every password comes back the same and macOS asks for nothing. The one from before moves over the first time it is read, and is gone from its old place.

**Why it exists.** The Keychain knows a program by its signature, and ours is another one in every build. macOS asked for the password of the Mac after each update, once for every session.

**Checked by.** `tools/keychain_mac.py`, in the Mac job on GitHub
