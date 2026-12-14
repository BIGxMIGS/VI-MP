# Base save

The save slot VI:MP's freeroam starts from (`vimp play`, cli/src/main.rs `put_base_save`): one story save past the
prologue, for game version 1.0.2.1. A new game is the prologue, and the prologue locks the pause menu's map.

Before each freeroam start the launcher clears the autosaves in VI:MP's own data folder and copies the `SARC*` folders
here into it, so every player starts from the same point. Only the slot is here: each player's profile (`Player`) and
settings stay their own. `vimp play --new-game` starts from a new game instead, `--save` from the player's own save.

The slot's title in the game's load menu is the Russian name of its last mission ("Крупный улов").
