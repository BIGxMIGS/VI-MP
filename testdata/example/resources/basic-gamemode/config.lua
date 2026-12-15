-- basic-gamemode: the server's say on where every player starts and with which body. Change it here; a server that
-- wants its own rules (a framework, a character menu) stops this resource and calls spawnmanager itself.
Config = {}

-- Where players start and come back after dying: { x = , y = , z = , heading = }, or nil to leave them where
-- server.cfg's vimp_spawn (or, without it, the game) put them. Set one or the other, not both: VI:MP places a player
-- at vimp_spawn first, and this moves them again a moment later.
Config.spawn = nil
-- Example, the beach in Vice City that the launcher's Host server uses:
-- Config.spawn = { x = -2283.9, y = -5936.5, z = 2.9, heading = 0.0 }

-- The body every player gets: a model's 64-bit key as "0x" + 16 hex digits, or nil to keep the game's own
-- character. GTA VI's models are not joaat names, so a name does not work here.
Config.model = nil
-- Example: Lucia.
-- Config.model = '0x6B13B6B43F959856'

-- Put the player back at Config.spawn (and in Config.model) after dying. The game brings them back first, at a
-- hospital; this moves them a couple of seconds later.
Config.respawn = true
