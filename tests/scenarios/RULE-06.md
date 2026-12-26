# RULE-06 A key inside a rule stays with the person

**Steps.** Write a rule with its key as a text in the SQL instead of a value of its own. Let an agent read how the connection is set up, and save the connection as a file for somebody else.

**Expected.** The agent hears of the rule with dots where every text was. The file leaves such a rule out and says so. A rule that only names an encoding goes along.

**Why it exists.** A key that somebody typed right into a rule was told to every agent that may read the connection.

**Checked by.** `app/rules.blood`, `app/agents.blood`, `app/sharing.blood`
