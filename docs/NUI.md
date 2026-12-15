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
