# TALK-32 Find the OpenAI endpoint on the first question

**Steps.** Connect to OpenAI and choose a model. Ask a question. Have the server reject the Responses endpoint for that model and answer through Chat Completions. Start a new conversation, reopen the app, change the thinking effort and try again. Repeat with a missing model, a rate limit and a broken stream.

**Expected.** Connecting only lists models. The first question goes to Responses. Only an explicit endpoint rejection before streaming allows one retry through Chat Completions. Both attempts appear in Sent, with one question in the conversation. After a successful retry, the same model and effort go straight to Chat Completions, even after reopening. Changing the effort or reconnecting to OpenAI gives Responses another try. Other errors never cause a second request.

**Checked by.** `app/asking_tests.blood` and `app/talking_tests.blood`
