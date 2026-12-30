# TALK-33 The assistant on OpenAI, in the window

**Steps.** In a network that ends at this computer, let `api.openai.com` lead to a server that speaks the Responses API and is as strict as the real one. Choose gpt-6.3-astra with high effort. Say hi, have a plan explained, ask for a board, and let an answer break off. Then choose a model that only takes Chat Completions, ask, close the app and ask again.

**Expected.** Every request goes to `/v1/responses` over an encrypted line, with thinking and tools together. What the model said comes back to it word for word and in order. A broken answer says so. The older model is refused once, answered the old way, and asked that way at once after a restart. Only its name is noted down.

**Why it exists.** Every question to the newest models of OpenAI ended with an error, even hi.

**Checked by.** `tools/openai_window.py`, which nobody outside of this computer hears
