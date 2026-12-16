# Maps and streamed files

A server can change the world in two ways, and a resource can use either or both:

1. **Map files**: props placed from a file, as a ymap is in FiveM. Each player's game makes the props near them and
   removes them as they move away. The props are the game's own models (or streamed ones, below).
2. **Streamed files**: the resource's `stream/` folder, as in FiveM. New models, textures and archetypes
   (`.zdr`, `.zft`, `.ztd`, `.ztyp`...) that the game loads as if they were in its own archives. They also replace a
   file of the game with the same name.

Both are new in `develop` and not tested in game yet.

## Map files

```lua
-- fxmanifest.lua
fx_version 'cerulean'
game 'gta6'

map 'maps/plaza.rmp'
-- or several: maps { 'maps/plaza.rmp', 'maps/road.xml' }
```

The server sends the map files with the resource's other client files. When the resource starts, every client reads
them; when it stops, its props go. Two formats are read (`client/mapper.h`):

- **GTA6 Mapper's export** (`.rmp`, first line `MAPLOADER_WORLD 1` to `3`): `A` and `P` lines add a prop, `H` hides
  one of the game's own objects, `R` hides one and puts another in its place. Vehicles in the file are left out.
- **IMZ Map Editor's XML** (`<IMZMap>`, saved by its in-game editor): `<Item kind="prop" .../>` and `<Hide .../>`.
  Vehicles and people are left out.

Angles in both are degrees. A model is the game's 64-bit key, or a name (turned into its key by the client).

How the client places them:

| | |
|---|---|
| A prop is made | within 150 m, nearest first, 4 a frame at most |
| A prop is removed | past 200 m, or when its resource stops |
| Props at once | 400, every map together; a near prop takes the place of one at least 10 m further away |
| An object of the game is hidden | within 80 m (restored past 130 m), 64 at once |
| A model the game refuses | asked again after 600 frames |

A prop of a map is local to each game: it is not synced, but every player has the same file, so everyone sees the
same props. Players can turn map props off in the launcher (Settings, Advanced, "Server map props"; `maps=0` in
`vimp.ini`). The client's log says what it loaded (`maps: <resource>/<file>: N props, N hides`) and, once a minute
while props change, how many it has made.

### Props from scripts

`CreateObject(model, x, y, z, isNetwork, netMissionEntity, dynamic)` and `CreateObjectNoOffset` with the same
arguments, from a client script's thread: they wait while the game makes the prop, as `CreateVehicle` does, and
return its handle (`0` if the game would not make it). `model` is a 64-bit key, or a name such as
`'prop_bench_01a'`; `GetModelKey(name)` gives the key of a name. The prop is frozen unless `dynamic` is true.
`isNetwork` is ignored: the prop is local to this game. `DeleteObject(obj)` removes it.

## Streamed files

Put the files in the resource's `stream/` folder (subfolders are fine; each file's name is what the game sees, so
two resources cannot stream a file of the same name). Then turn streaming on in `server.cfg`:

```
set vimp_stream true
set vimp_stream_max_file_mb 64      # default
set vimp_stream_max_total_mb 2048   # default
ensure my_map
```

New models are only read while the game starts, so the files go before it opens:

1. The server lists the files of its started resources at `/vimp/stream.json` (TCP, the game's port) and serves
   each by its SHA-256 at `/vimp/stream/<sha256>`. Files that are not models (`.md`, `.txt`, `.ini`) are left out.
2. The launcher downloads what it does not have into `%LOCALAPPDATA%\ViMP\cache\stream`, checks every hash, lays out
   the server's set, and starts the game with `VIMP_STREAM_DIR` (that set) and `VIMP_STREAM_REV` (its revision).
3. `vimp_stream.dll`, which the launcher puts in the game layer's `mods` folder, hooks the game's streaming file
   registration (game build 1.0.2.1 only; it checks the code before it changes it) and adds the files. Its log is
   `vimp_stream.log` in the cache folder.
4. The game tells the server which revision it has (`HELLO_STREAM`). A game without the server's revision is
   refused with a message to join again from the launcher: its world would be missing the server's models.

Restarting a resource after changing its streamed files changes the revision; players who join after that get the new
files, players already in keep theirs until they join again. Players can turn streamed files off in the launcher
(Settings, "Server files"); then they cannot join a server that streams.

The streaming layer is VISE's vise-vfs (MIT, https://github.com/letilav0/VISE), in `client/third_party/vise_vfs`.
OpenVI (https://github.com/TheoBIET/OpenVI) reads the game's RPF9 archives and helps find the names and files to
work from; files exported or made with any tool can go in `stream/`.
