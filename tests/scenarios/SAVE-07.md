# SAVE-07 An agent is told when a file cannot be read, and leaves it alone

**Steps.** Put a query and a board with letters that are not UTF-8 in the folder, and a merge conflict into `settings.toml`. As an agent, save a query and a board under the same names, and change a setting.

**Expected.** None of the files changes. The agent is told to choose another name, and that the settings have a mistake in them that the person has to mend.

**Why it exists.** The files counted as missing, so an agent replaced them and was told that it worked.

**Checked by.** `app/agents_guard_tests.blood`
