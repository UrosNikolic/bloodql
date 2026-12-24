# AGENT-11 Settings that are a link

**Steps.** Add the entry where the file of the agent is a link into another folder. Change the file between looking and adding. Choose other folders with CLAUDE_CONFIG_DIR, CODEX_HOME and XDG_CONFIG_HOME.

**Expected.** The file behind the link is written, and the link stays. A file that changed meanwhile is left alone. A chosen folder is the one that is written.

**Checked by.** `app/setup.blood`
