# jumptest

Shows how other players' jumps look in your game, standing still, walking and running, for several ways of
playing a jump (`vimp_jump_style`), and measures each one.

1. On the server: `ensure jumptest` (in `server.cfg`, or in the server console).
2. Start the bot against that server: `vimp-bot --jumptest --server <ip>:7788` (it joins as `jumpbot` and
   stands 5 m in front of you).
3. In game, stand still facing the bot and type `/jumptest` in chat. Optional: the styles to try, e.g.
   `/jumptest 5 15` (default: 18 5 15). `/jumptest stop` ends it.

For each style the bot jumps 3 times standing, 3 walking and 3 running (about 35 s a style). Your game watches
the bot's copy for each jump and prints in chat and in `vimp.log` (lines starting with `[jumptest]`):
`PASS` if the copy rose 0.25 m or more, how high it rose against the bot's 0.55 m, and whether the jump
animation played. A summary per style comes at the end. The client's own `jump test:` lines in `vimp.log` say the
same from inside the client. When it ends, jumps are played your own way again.

Styles (client `jump_mode` ways): 18 (default) `TASK_JUMP`, and the sender's height when no jump animation comes
in 400 ms (16: in 150 ms; 17: a standing copy cleared first); 5 only the sender's height (the default before); 15 only `TASK_JUMP`; also 6 `TASK_CLIMB`, 9 `TASK_CLIMB`
and the height, 8 `_TASK_JUMP_2` and the height.

Unattended: `set jumptest_auto "18 5 15"` (and optionally `set jumptest_auto_wait 30`) in `server.cfg` starts the
test by itself once a player and the bot have both been in that many seconds (once per server start).
