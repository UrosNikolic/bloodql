# OTHERS-15 DBX, from its export

**Steps.** Read a file that DBX exported, and one with only a list in it.

**Expected.** Engine, place, user, encryption, folder, tunnel or proxy and read only come along. An engine that is missing here, an HTTP tunnel and two tunnels in a row are named. A locked export asks for its passphrase, see OTHERS-18.

**Why it exists.** Somebody who wanted to try BloodQL at work asked for it the day after the launch.

**Checked by.** `app/others_tests.blood`
