# Native Mac NUI pilot

The stock VODKA session connects the Windows NUI helper, then loses it before the Derby page appears. The game invalidates the helper listener after that failure; an already-open game cannot pick up this pilot. Nothing in this directory is loaded by the default launcher or installed by the Windows release workflow.

This pilot uses native WebKit and the existing VI:MP NUI resource messages. It is not Chromium/CEF and does not provide the Windows compositor, a DevTools endpoint, personal pages, or arbitrary network access. The transport stays on private local sockets; this implementation is an engineering pilot, not suitable for exposing network services or replacing the Windows backend.

## Verify without starting the game

Run from a Mac development checkout with `python3` and the Swift command-line tools. Pass the HTML directory from the current Derby resource checkout:

```sh
bash launcher/macos/nui-pilot/smoke.sh /path/to/server-data/resources/vimp-derby/html
```

The fixture loads the original Derby files in a real WKWebView behind the private broker. It announces a second Trainer page after Derby and verifies that its focus and unload frames leave Derby usable. It checks the loader handshake, rendered car catalog, a synthetic selection and Escape callback. It does not use Wine, physical input, a game window, or measure visible FPS. See [the acceptance checklist](ACCEPTANCE.md) for in-game tests.

## Pilot limits

- The Win64 dispatcher is compiled with `x86_64-w64-mingw32-gcc -municode -Wall -Wextra -Werror -O2 dispatcher.c -lws2_32 -o vimp-nui-dispatch.exe`. Its sibling original `vimp.exe` stays unchanged. The dispatcher is never copied into the current installation.
- The integrated developer supervisor is currently limited to hidden fixtures. For a visible HUD, the host accepts only a verified native macOS PID, CoreGraphics window ID, and measured content insets; the Wine HWND/PID cannot stand in for them. A fresh launch must attest the game window before the helper can show anything. No automatic window selection by title.
- Passive rendering never requests input. `--interactive` opts into native modal focus only for the verified active target; test physical input and Escape only after passive acceptance. The browser fixture verifies events, not real mouse capture or frame cadence.
- The pilot intentionally pins its only view to `vimp-derby`. Assets, page changes, messages, focus requests and unloads for other resources are ignored, not rendered. The server cannot select another resource by announcing it last. Multi-resource display/order, correct input on a running game, full-screen alignment, and end-to-end FPS are pending. Windows stays unchanged.

`GameWindowIdentity.swift` and `VIProcessIdentity.c` are standalone diagnostics for pinning a game window to a known fresh launch group, process start time and exact executable identity. No automatic live activation is wired; a probe without measured content bounds cannot authorize showing an overlay.
