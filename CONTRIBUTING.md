# Work on BloodQL

Great, come in. BloodQL is written in [Blood](https://blood-lang.org), with the parts that talk to databases in C. You don't have to know either to help.

## Found something broken

[Open an issue](https://github.com/UrosNikolic/bloodql/issues/new/choose). Say what you did, what you expected and what happened. The version is in Settings, on the page Updates. A picture says more than a paragraph.

Leave out passwords, addresses of servers and rows that are nobody's business. Security problems have [a private way](SECURITY.md).

## Want a feature

Open an issue and tell us what you are trying to get done. That beats a finished drawing of a button.

## Change the code

```sh
git clone https://github.com/UrosNikolic/bloodql && cd bloodql
bin/setup   # once
bin/run     # builds and opens the app
```

[Setup](docs/SETUP.md) has what a Mac and each Linux need. [AGENTS.md](AGENTS.md) explains how the project is laid out and how to test, for people as much as for agents.

For anything bigger than a fix, open an issue first. It would be a shame to build the same thing twice.

## What gets merged

- **It comes with its test.** Every behaviour has a scenario in `tests/scenarios`, a few lines with the steps and what is expected. A fixed bug brings the scenario that would have caught it.
- **It works on a Mac and on Linux.** GitHub builds both for every pull request.
- **It stays fast.** The app opens in under 100 ms and scrolls at 120 pictures a second. A change that costs either needs a very good reason.
- **Agents can do it too.** Whatever you can click or set, an agent can do over MCP.
- **It says things plainly.** Short words, no colons in the app, and an error always says what to do next.

The complete check runs with `bin/regression`. It needs Docker for the test databases and takes about half an hour. The results for every version are in [docs/reports](docs/reports).

By sending a change you agree that it goes out under the [MIT licence](LICENSE), like everything else here. Be nice while you're at it. [Here's what that means](CODE_OF_CONDUCT.md).
