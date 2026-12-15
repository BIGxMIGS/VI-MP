# Resource pages (NUI)

VI:MP shows a resource's `ui_page` with FiveM's NUI functions, so a resource can bring its own HTML menu or HUD.

The trainer (`vimp-trainer`, an F1 menu for vehicles, teleports, weapons and the server's time and weather) is a
resource of its own, kept and shipped apart from VI:MP: it is not in this repository, the example `server.cfg` or the
release. A server adds it like any resource (copy it into `resources` and `ensure vimp-trainer`).

The player's own pages from resources.vimp.app (kind `page`, no Lua) are shown by the same window, sandboxed apart
from the resources' pages: see RESOURCES.md, "Your own pages and theme".

## How resource pages work

FiveM draws every resource's `ui_page` with a Chromium inside the game. VI:MP uses the WebView2 that Windows already
has, in a window of its own over the game (decision of 2026-12-10, see FIVEM-COMPAT.md section 7):

1. The server sends a resource's client files, and its `ui_page` path as one more file (`__vimp_ui_page`). An older
   client keeps that as a file nobody reads.
2. When such a resource starts, vimp.asi (`client/nui.cpp`) starts `vimp.exe nui` once: the `vimp.exe` that started
   the game says where it is (`VIMP_NUI_HOST`; `nui_host` in `vimp.ini` also works). It listens on a free local
   port and hands it over with the game's window.
3. `vimp nui` (`cli/src/nui.rs`) opens a borderless, transparent, topmost window over the game's client area,
   which it follows at ~30 Hz. The window has no owner (issue #83): owned by the game's window from another
   process, it tied the two programs' input together and the game could hang as "not responding". It is shown only
   while the game is the program in use (not minimized, and the game or a focused page is the foreground window),
   hidden on alt-tab to anything else, and raised back to the top only when another program's topmost window
   covers it. Each change is logged (`window shown: ...` / `window hidden: ...`). Each resource's page runs as a
   cross-origin iframe of one root page (`http://nui.localhost/`), served from memory at its own FiveM-compatible origin
   `https://cfx-nui-<resource>/<file>` via WebView2's `WebResourceRequested` interceptor (with `http://nui.localhost/<resource>/<file>`
   kept as a fallback). This gives each resource isolated `localStorage`/`sessionStorage`/`IndexedDB`,
   root-relative paths (`/assets/...`), HTTP Range requests (`206 Partial Content`) for `<audio>`/`<video>`,
   and prevents one resource from touching the root page or another resource's DOM. `nui://<resource>/<file>`
   URLs are rewritten to `https://cfx-nui-<resource>/<file>` in HTML, CSS, and at runtime by the shim.
4. Into every HTML file goes a small script right after `<head ...>` (never before `<!DOCTYPE html>`):
   `GetParentResourceName()`, `invokeNative('openUrl', url)`, `nui://` URL rewriting, rate-limited JS error
   forwarding to the client log, and `fetch`/`XMLHttpRequest` (also jQuery's `$.post`) callback interception for
   `https://<resource>/<name>` (any method) and `https://cfx-nui-<resource>/<name>` (non-`GET`/`HEAD`/`OPTIONS`).
   `XMLHttpRequest` honors `responseType` (`json`, `text`, `arraybuffer`, `blob`). Calls go over verified
   `postMessage` to the root page, which assigns collision-free IDs and forwards JSON IPC to `vimp nui` and the
   game. The answer comes back as the response body (JSON).
5. `SendNUIMessage(table)` encodes a Lua table as JSON and `SendNuiMessage(jsonString)` sends a raw JSON string
   directly (or encodes a table). Messages reach the page as a `message` event (`window.addEventListener('message')`).
   Messages sent before the page loads wait for it.
6. While no page has the focus the window lets the mouse through and never takes the keyboard. `SetNuiFocus(true,
   true)` brings it to the front (vimp.asi allows it to take the foreground) and gives the page both; the game does
   not get keys meanwhile, and key mappings (`RegisterKeyMapping`) wait. `SetNuiFocus(false, false)` gives the game
   the foreground back.
7. `SetNuiFocusKeepInput(true)`: with cursor-only focus (`SetNuiFocus(false, true)`), the NUI window takes mouse
   clicks using `WS_EX_NOACTIVATE` without stealing foreground keyboard focus from the game. With keyboard focus
   (`SetNuiFocus(true, ...)`), `vimp nui` takes foreground for typing while `RegisterKeyMapping` and voice PTT
   remain active. `GetNuiCursorPosition()` returns client-area pixel coordinates and `SetCursorLocation(x, y)`
   moves the cursor within normalized `[0..1]` bounds while the game or NUI window is in front.
8. `RegisterNuiCallback` is aliased to `RegisterNUICallback`, and `RegisterNuiCallbackType(name)` dispatches
   `__cfx_nui:<name>` local events. Callback errors are caught with `xpcall`, logged, and answered with `{}` so
   pending page promises never hang.

The frames on the socket are `u32 length`, then `u8 kind` and its fields (each `u32 length` and bytes):

| Kind | Way | Fields |
|---|---|---|
| 1 file | to the window | resource, path, bytes |
| 2 page | to the window | resource, ui_page path |
| 3 drop | to the window | resource |
| 4 message | to the window | resource, JSON |
| 5 focus | to the window | resource, keyboard `1`/`0`, cursor `1`/`0`, optional keepInput `1`/`0` |
| 6 reply | to the window | call id, text |
| 10 call | to the game | resource, callback name, body, call id |
| 11 hello | to the game | (none) |
| 13 log | to the game | resource, message (JS errors, rate-limited, max 512 chars) |
| 14 devtools | to the window | (none; opens WebView2 DevTools from the F8 console command `nui_devtools`) |
| 15 surface | to the game | in-game mode only: picture section, width, height, frame event, input section, input event |
| 16 surface off | to the window | in-game mode only: vimp.asi cannot show the pictures; back to the window over the game (none) |

### Links out of a page

A page cannot open a browser window of its own. `window.open(url)`, a link with `target="_blank"`, or
`window.invokeNative('openUrl', url)` hands the address to Windows instead (as the launcher's links do), so a
Discord invite opens the Discord app, or the default browser if Discord is not installed:

```js
window.open('https://discord.gg/your-invite'); // the Discord app, or the browser
```

- Only `https:`, `http:` and `discord:` addresses go out (no spaces or quotes, at most 2048 characters); `file:`,
  `ms-settings:` and every other scheme are dropped. At most one address a second.
- A page that tries to navigate the whole window away (`target="_top"`, `top.location = ...`) is stopped, and an
  allowed address goes to Windows the same way. A plain link inside a page's own iframe is not caught: use
  `window.open` or `target="_blank"`.
- The player's own pages are sandboxed without popups, so they cannot open links.

Limits, for now:

- It does not work with the game in exclusive fullscreen (a window cannot be drawn over it). Larp's windowed and
  borderless modes are fine.
- No DUI (pages drawn on textures in the world) and no loading screens (`SendLoadingScreenMessage`).
- With `SetNuiFocus(true, ...)` + `SetNuiFocusKeepInput(true)`, Windows delivers raw keyboard events to only one
  foreground window at a time; `RegisterKeyMapping` and voice PTT keep working, while full raw movement requires
  cursor-only focus (`SetNuiFocus(false, true)`).
- A page that holds the focus also covers the game's own cursor; the mouse is the page's until it lets go.

## In-game mode (`nui_mode=ingame`, a test)

With `nui_mode=ingame` in vimp.ini the pages are drawn inside the game's window instead of in a window over it,
and the game keeps the foreground the whole time: no hitch when a page takes or gives back the keyboard, and every
key reaches the page from the game's own message queue (nothing is polled). Off by default; the window mode above is
unchanged. Resources change nothing: `SetNuiFocus`, `SetNuiFocusKeepInput`, `GetNuiCursorPosition` and
`SetCursorLocation` keep their meaning.

WebView2 cannot render off-screen the way CEF's OSR does, so:

1. vimp.asi starts `vimp nui ... --surface`. The helper keeps its WebView2 window off every monitor, never active,
   with Chromium's occlusion throttling off (an off-screen window would otherwise stop drawing), at the scale of the
   game's monitor (`cli/src/nui_surface.rs`).
2. It captures that window with Windows.Graphics.Capture (a D3D11 texture per new picture; nothing when the page
   does not change), copies it into a shared section of three slots (`Local\vimp-nui-surface-<pid>-<n>`, a new
   one per size) and announces it with frame 15. The slots are a lock-free triple buffer: the game always takes a
   whole, newest picture, with the rectangle that changed since the one it holds.
3. vimp.asi (`client/nui_surface.cpp`) shows it with `UpdateLayeredWindowIndirect` in a layered, click-through,
   never-activated window on the game's client area, kept right above the game in the window order (as ViceHook's
   overlay keeps itself), straight from the slot (a DIB section on the shared section: no copy) and only the
   changed rectangle, from a thread of its own woken by the helper's frame event.
4. Input: a `WH_GETMESSAGE` hook on the game window's thread takes the messages a page with the focus should get
   out of the game's queue: keys and characters while it has the keyboard (the hook runs `TranslateMessage`, so dead
   keys and the keyboard layout work), mouse messages while it has the cursor. They go into a second shared section
   (`Local\vimp-nui-input-<pid>`, a ring) and the helper gives them to the page with the DevTools protocol
   (`Input.dispatchKeyEvent` / `Input.dispatchMouseEvent`, with `Emulation.setFocusEmulationEnabled` so the page
   acts focused). While a page has the keyboard without `SetNuiFocusKeepInput`, the game's own keys are blocked
   every frame (as `SetGameKeyboardBlocked`), key mappings and voice PTT wait, and the chat, console and settings
   menu ignore keys; raw mouse input (`WM_INPUT`) is held back from the game while a page has the cursor.
5. The cursor (`nui_cursor`): while the game shows Windows' cursor, it is the page's. While the game hides it (it
   steers the camera), VI:MP draws an arrow of its own that the raw mouse moves.

Falling back: the in-game mode gives way to the window mode for the rest of the session, with one line in vimp.log
saying why, whenever a step fails:

- the capture cannot start, or gives no picture within 10 s of a page being shown: the helper goes back to the
  window over the game; vimp.asi has not heard frame 15, so it is still in the window mode too;
- vimp.asi cannot open a section or the frame event's picture, make its window or bitmaps, start its thread or hook
  the game window's thread: its thread removes the hook and ends, vimp.asi sends frame 16 and the focus held again,
  and the helper shows its window over the game as in the window mode;
- an older vimp.exe never sends frame 15, and an older vimp.asi never asks for `--surface`.

If the helper ends, the pages end with it, as in the window mode (the hook stays but routes nothing).

Where it shows:

- Windowed and borderless windowed (the usual "fullscreen" of a modern game): yes, on whichever monitor the game
  is, following it when it moves or changes size, at that monitor's scale.
- **Exclusive fullscreen: no.** A layered window over a game in exclusive fullscreen is not drawn (the game owns
  the screen; Windows composes nothing over it), so the pages are invisible there while still taking the input a
  page with the focus asks for. The window mode has the same limit. Play borderless with NUI pages.
- Alt+Tab: the pages stay right above the game in the window order, under the program in front; VI:MP's own
  cursor is hidden while another program is in front.

Not tried in a game yet: whether larp lets raw mouse input be held back this way (if the camera still turns under a
menu, a resource can disable the look controls itself; a game that reads raw input with `GetRawInputBuffer` is not
held back), whether Windows.Graphics.Capture gives pictures of a window kept off every monitor on every driver
(the 10 s fallback covers it if not), and how the capture's cost (one GPU-to-CPU copy and compare per change, in
the helper, and one `UpdateLayeredWindow` of the changed rectangle in the game) feels on a busy HUD. It assumes a
game that is DPI-aware (its client area in real pixels). With `nui_cursor=auto` and a game that hides Windows'
cursor without raw mouse input, VI:MP's cursor does not move: use `nui_cursor=windows`.

## Functions added with it

Added for the first menu built on NUI (a trainer), and open to any resource:

| Function | Notes |
|---|---|
| `SendNUIMessage`, `SendNuiMessage`, `RegisterNUICallback`, `RegisterNuiCallback`, `RegisterNuiCallbackType`, `SetNuiFocus`, `SetNuiFocusKeepInput`, `IsNuiFocused`, `IsNuiFocusKeepingInput`, `GetNuiCursorPosition`, `SetCursorLocation`, `GetParentResourceName`, `invokeNative('openUrl', url)` | See NUI above |
| `CreateVehicle(model, x, y, z, heading)` | GTA VI makes vehicles over a few frames: the script's thread waits (call it from a thread or a callback). Returns 0 if the game would not make it |
| `DeleteEntity`, `DeleteVehicle` | The native takes a pointer; this hides it, as FiveM does |
| `GetGroundZFor_3dCoord(x, y, z)` | Returns `found, z`, as in FiveM |
| `GetVehiclePedIsIn(ped, last)` | On top of `GET_VEHICLE_PED_IS_USING` |
| `GetEntityModel(e)` | The whole 64-bit key (the plain native keeps 32 bits) |
| `SetPlayerModel(player, model)` | GTA VI's own `SET_PLAYER_MODEL` does nothing in free roam. The client makes a ped of `model` (64-bit key: `"0x"` + 16 hex digits) where the player stands and moves the player's control into it; the body the game gave is kept hidden and comes back when its own model is asked for. Takes a few frames; on foot only. Returns true once asked. `GetPlayerModelChangeState()`: 0 none asked yet, 1 being made, 2 done, -1 the last one failed (the client log says why) |
| `GiveWeaponToPed(ped, weapon, ammo)` | GTA VI keeps weapons as inventory items: `weapon` is the item's hash (joaat of its `WEAPONSPEC_*` name, or that name), not a GTA V weapon hash. Only the player's own ped; needs `weapon_give=1` (the default). Returns `true`, or `false` and why |
| `SetPlayerOutfit(items)`, `GetPlayerOutfit()` | What the player's own ped wears, as items of the game's item database (clothes, hair, beards). `SetPlayerOutfit({0x..., ...})` puts the whole list on (at most 64 item hashes; the rest comes off) and returns true, or false and why. `GetPlayerOutfit()` returns `{ { hash, variant, category }, ... }` as last read. The others see the change as any change of clothes. Compile-checked, not yet tried in a game. |

Natives GTA VI does not have, so resources must do without: `SetPedArmour` (no armour), ammo by weapon, `NetworkOverrideClockTime` (keep the clock on the server and set it in each game).
