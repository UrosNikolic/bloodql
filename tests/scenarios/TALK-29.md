# TALK-29 Answers from Gemini

**Steps.** Choose Gemini, list its models, receive a streamed answer with thinking, text and a tool call, and let the conversation go on.

**Expected.** Only models that can answer questions are listed, with their names. Every piece that arrived, including its thinking and signature, goes back unchanged with the next request. A signed piece is never joined with another one, although the answer reads as one text. Thinking effort matches the model, and `gemini-3-pro` gets high for medium, which it does not know. Every reason for which an answer can stop is said in words. A wrong key shows what Google says about it.

**Checked by.** `app/asking_tests.blood`
