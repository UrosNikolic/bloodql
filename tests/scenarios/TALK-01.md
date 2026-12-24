# TALK-01 An answer from Anthropic goes back exactly as it came

**Steps.** Ask a question whose answer has thinking, text and a tool call, and let the conversation go on.

**Expected.** Every piece that arrived is sent back unchanged with the next request. Thinking that was changed would be refused.

**Checked by.** `app/asking_tests.blood`
