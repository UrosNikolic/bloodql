# TALK-34 The assistant on OpenCode Go

**Steps.** In Settings, under Assistant, choose Another and give the OpenCode Go address `https://opencode.ai/inference/go/openai/v1` with a model it offers. Ask a question, ask a second one in the same talk, then start a new talk and ask again.

**Expected.** Every question is answered. Each request carries the talk as its `x-opencode-session` header, the same within one talk and a new one for the new talk, and no other server is sent that header.

**Why it exists.** OpenCode Go refused every question because the session header was missing, so the assistant could not be used through it at all.

**Checked by.** `app/asking_tests.blood`
