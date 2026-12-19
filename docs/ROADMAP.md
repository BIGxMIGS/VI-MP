# Roadmap

What the VI:MP team plans to work on, in three columns: **Now** (being worked on), **Next** (after that) and
**Later** (wanted, not scheduled). It is a plan, not a promise: items move, and some are dropped.

The `#roadmap` channel of the [Discord](https://discord.gg/PAAVfqVw6M) shows this file: the bot reads it from
`develop` and updates its message within about 10 minutes of a change being merged. How far the sync has got,
situation by situation, is in [SYNC-STATUS.md](SYNC-STATUS.md) ([vimp.app/status](https://vimp.app/status)), and
the bot shows that too.

## How to edit it

- One item per line, starting with `- `, under `## Now`, `## Next`, `## Later` or `## Done`. Other text is not
  shown on Discord.
- Keep an item short (about 100 characters), in plain English, saying what players or server owners get. A pull
  request or issue can follow in brackets: `(#123)`.
- When an item ships, move it to **Done** in the same pull request. Done keeps the last few; delete older ones.

## Now

## Next

- Enhance the design of the launcher and simplify some views
- Enhance in-game warning windows (e.g. connection refused) with more info and a description
- Add MySQL/MariaDB real connection support
- Avoid players installing their own mods and scripts
- Enhance resources security for clients who join
- Add an option to auto-update the server
- Detect the different game ports on the system better, with tests on GitHub that check it works on all of them

## Later

## Done
