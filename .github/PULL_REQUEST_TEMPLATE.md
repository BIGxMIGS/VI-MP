## What and why

<!-- What this changes and the reason, in a few lines. Link the issue if there is one: Fixes #123 -->

## How it was tested

<!-- What you ran or played, and what you could not test. "Not tested in the game" is a valid answer; say it. -->

- [ ] `git submodule update --init` and `cargo test --release` pass
- [ ] Tried in the game
- [ ] Not applicable (docs only)

## Switch

<!-- If this is new, large or risky: which convar or launcher setting turns it on, and its default. Otherwise: none. -->

## Checklist

- [ ] The branch comes from `develop` and this pull request goes into `develop`
- [ ] No `version` changed in any `Cargo.toml`
- [ ] English everywhere, Conventional Commits, no personal email as commit author
- [ ] Docs updated with the code (`docs/PROTOCOL.md` for a wire change, `packaging/server.cfg.example` for a convar, `docs/README.md` for a new document)
- [ ] A new client option can be set in the launcher's Settings, not only in `vimp.ini`
- [ ] Ported code is credited in `THIRD_PARTY.md`; no game files, no secrets
- [ ] Old clients and servers still connect (new wire messages are behind a `HELLO_<feature>`)

See [CONTRIBUTING.md](https://github.com/VI-MP/VI-MP/blob/develop/CONTRIBUTING.md).
