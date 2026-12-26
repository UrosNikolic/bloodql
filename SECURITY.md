# Security

BloodQL holds the keys to people's databases, so we want to hear about every hole in it.

## Report it privately

Use [the private form on GitHub](https://github.com/UrosNikolic/bloodql/security/advisories/new). Only the maintainer reads it. Please don't open a public issue before there is a version that fixes it.

Tell us what somebody could do with it, how to see it happen, and which version you use. Never send real passwords or real rows.

You get an answer there, with what happens next and when. If you like, your name goes into the notes of the version that fixes it.

## What counts most

- A password, a key or a token that ends up in a file, a log or a message
- An agent that reads or changes something its connection doesn't allow
- A read only connection that writes after all
- A file, a link or a database that makes the app run something
- An update that isn't ours

[How BloodQL protects your data](docs/PROTECTION.md) explains what each protection promises.

## Which versions

The newest one gets the fixes. The app updates itself, so nobody has to stay behind.
