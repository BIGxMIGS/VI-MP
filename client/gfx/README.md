# client/gfx

Scaleform movies `vimp.asi` carries (`gfx_movies.rc`) and shows through the game's own interface (`gfx.h`,
`docs/ENGINE-ADDRESSES.md`).

| File | What | From |
|---|---|---|
| `tags.gfx` | The name tags' movie: `root.playerTag(id, name, distance, x, y, mode, angle, scale, alpha, depth, colour)` | ReVIved-MP, https://github.com/ReVIvedMP/ReVIved-MP, commit 60ea182, `client/src/overlay/nametags/tags.gfx`, unchanged. GPL-3.0-or-later. Its source is `Main.hx` and `TagBuild.hx` in that folder, built with Haxe 4.3 by `build.py`. It embeds DejaVu Sans Bold (`third_party/licenses/DejaVu-LICENSE.txt`) and ReVIved-MP's own icon pack. |

The movie's font holds printable ASCII and a few symbols, so other characters of a name are shown as `?`. A movie
of our own (our look, accents, the health bar, who is talking) replaces it once the engine side is confirmed in the
game.
