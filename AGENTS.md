# AGENTS.md

How work on VI:MP is done today. Read this before you change anything here, whether you are a person or an AI
agent (Claude, Codex, Cursor, Antigravity or any other).

VI:MP is a community multiplayer for GTA VI on PC: a dedicated server, a client plugin in each game (`vimp.asi`),
and a launcher (`vimp.exe`). Scripts are Lua resources in FiveM's model (`fxmanifest.lua`, `server.cfg`, events,
exports). It is a fan project: never add game files, dumped game code or Rockstar / Take-Two assets.

## 1. Where the code lives

| Repo | What it holds |
|---|---|
| `VI-MP/VI-MP` (this one) | The core. `cli/`: the launcher and `vimp` CLI, with the auto-updater. `launcher/`: the launcher's HTML screens. `server/`: `vimp-server`. `proto/`: the wire protocol. `bot/`: test bots. `client/`: `vimp.asi`, in C++ |
| `VI-MP/web` | vimp.app |
| `VI-MP/masterlist` | The public server list the launcher reads |
| `VI-MP/resources` | resources.vimp.app, the resource hub |

`web`, `masterlist` and `resources` are Cloudflare Workers. Each one deploys itself on a push to its `main`
branch, so a merge there is live for players within minutes.

Docs worth opening before you work in an area:

- `docs/HOSTING.md`: running a server (also published as vimp.app/host).
- `docs/CONSOLE.md`: the F8 console and its commands.
- `docs/PROTOCOL.md`: every message on the wire. Read it before touching `proto/`, `server/` or `client/` networking.
- `docs/NETBENCH.md`: the network benchmark in `tools/netbench/`.
- `docs/TRANSLATING.md`: adding or fixing a launcher language.
- `docs/UPDATES.md`: how releases and the updater work.
- `docs/SECURITY.md`: what the launcher and the client trust, and why.

## 2. How a change gets in

1. Branch from `develop`. Never from `main`, never straight to `main`.
2. Make the change with tests where the code has them (`cargo test --release` for the Rust crates).
3. Anything new, large or risky in the game goes behind a switch: a key in `vimp.ini` for the client, or a
   convar in `server.cfg` for the server. It stays off by default until it has been tested in game. Say in the
   PR which switch it is and how to turn it on.
4. Open a pull request into `develop`.

That is all an outside contributor has to do. Once a change is merged into `develop`, the VI-MP team builds it,
tests it in game and puts it in a release.

To build the core yourself on Windows (Rust, Visual Studio 2022 Build Tools, CMake): `tools\fetch-vicehook.ps1`,
`tools\fetch-opus.ps1`, then `tools\build.cmd <ViceHook folder>`. `tools\test-bots.cmd` starts a local server
with a few bots. The Rust crates also build and test on Linux; the client and the launcher need Windows.

## 3. How a release comes out

Releases are made by the VI-MP team, from `develop`. Contributors do not bump versions.

1. Set the same `version` in `cli/Cargo.toml`, `server/Cargo.toml`, `bot/Cargo.toml` and `proto/Cargo.toml`,
   and update `Cargo.lock` to match.
2. Add the notes as `docs/releases/v<version>.md`, in English.
3. Push. `.github/workflows/release.yml` runs when `version` in `cli/Cargo.toml` changes on `develop` or `main`.
   It makes the tag `v<version>`, builds, and publishes the zip, the installer
   (`VI-MP-Setup-v<version>-windows-x64.exe`) and `SHA256SUMS.txt` as a GitHub release.

A version with a `-` suffix (`0.3.1-beta.1`) is published as a pre-release, for the Beta channel. A version with
no suffix (`0.3.1`) is a normal release, marked latest, for the Stable channel. Betas come from `develop`; a
stable release is `develop` brought into `main` with the version bumped.

## 4. Rules that must not be broken

**The updater's trusted repos.** Installed launchers only download updates from the GitHub releases of the repos
listed in `cli/src/update.rs` (`REPO`, `REPO_OLD`, `REPO_MOVED`, `REPO_FINAL`, checked by `trusted_url`). The repo
used to be `bcortezf/VI-MP` (`REPO_OLD`) and now lives at `VI-MP/VI-MP` (`REPO`, the one asked); GitHub redirects the
old name. Never create a new repo named `bcortezf/VI-MP`: it would take over that redirect and break updates for
everyone on an old version. Do not remove names from that list, and do not rename or move this repo without adding
the new name to it in a release first.

**The installer's AppId never changes.** `AppId` in `packaging/installer.iss` is how Windows knows VI:MP is
installed (`cli/src/link.rs` relies on it too). A new AppId would install a second copy next to the old one.

**Old clients keep working.** Players and servers do not update at the same time, so every protocol change must
work against the previous version on the other side. The way to do that is the handshake. A game joins with
HELLO and the server answers WELCOME. After that, each side announces what it can do with a `HELLO_<feature>`
message (`HELLO_CHAT`, `HELLO_COMBAT`, `HELLO_WORLD` and so on, listed in `docs/PROTOCOL.md`). A side only sends
the new messages of a feature once the other side has said that `HELLO_<feature>`. A side that does not know a
message ignores it. So a new feature needs:

- its own `HELLO_<feature>` message, sent after WELCOME;
- the server keeping the old behaviour for a client that never said it, and the client doing the same for a
  server that never answered;
- the change written into `docs/PROTOCOL.md`.

Do not change the layout of an existing message. Add new fields at the end, or add a new message. The protocol
version in HELLO is raised only for a change old clients cannot survive, and then they are refused with a
message telling them to update.

**Other rules.** The code is GPL-3.0-or-later; code ported from elsewhere is credited in `THIRD_PARTY.md` in the
same change. Secrets (tokens, Cloudflare ids, client secrets) never go into a file, a commit or a PR. Code,
commits, docs and release notes are in English.

## 5. Pending work

Known open items, so you do not start them by accident. Ask the VI-MP team before picking one up.

- A sync plan for players, vehicles and NPCs, worked through in batches. The first batch is in `develop`; the
  rest is paused.
- Server-controlled time and weather (`vimp_world` and friends): in `develop`, not finished.
- A base save so a server can open the map without each player's own savegame.
- In-game testing of what 0.3.0 brought.
