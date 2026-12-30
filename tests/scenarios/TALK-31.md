# TALK-31 Use tools with GPT-6.3 Astra

**Steps.** Choose OpenAI and gpt-6.3-astra. Ask which indexes are never used, first with the usual thinking effort and then with high. Let the answer stream, return the results of two tool calls and continue the conversation. Cut another answer short during a call.

**Expected.** BloodQL uses the Responses API. Text appears once as it arrives. The next request carries the encrypted reasoning, messages and calls in order, followed by each result with its call id. A cut or failed answer runs no tools. Other servers still get Chat Completions even with the same model name.

**Checked by.** `app/asking_tests.blood`
