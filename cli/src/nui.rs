//! `vimp nui --port P --hwnd H --pid PID`: resource web pages (FiveM's NUI) over the game.
//!
//! vimp.asi starts this when a resource with a `ui_page` starts (client/nui.cpp). It is a borderless,
//! transparent WebView2 window owned by the game's window (so it stays above it, and hides with it), kept
//! on the game's client area. Each resource's page is an iframe of one root page, served from memory as
//! `http://nui.localhost/<resource>/<file>`. Into every page goes a small script that gives
//! `GetParentResourceName()` and turns `fetch`/`XMLHttpRequest` to `https://<resource>/<name>` into calls to
//! that resource's `RegisterNUICallback`, answered over the socket.
//!
//! While no page holds the focus the window lets the mouse through and never takes the keyboard (a layered
//! window: Windows draws one only once its layer attributes are set, which tao leaves out; without them every
//! page was invisible until one took the focus). When one
//! does (SetNuiFocus), the window comes to the front and the page gets both; then the game gets the
//! foreground back. It ends when the game's process does, or when the socket closes.
//!
//! The window shows only while the game is in use: hidden while another program has the foreground (alt-tab,
//! a click on Discord) or the game is minimized, shown again when the game (or a page with the focus) is back
//! in front. Without this the pages (HUD, minimap) stayed over every other program (12-13).
//!
//! The socket carries frames: u32 length, then u8 kind and its fields, each u32 length and bytes.
//!
//! The player's own pages (kind `page` from resources.vimp.app, client/personal.h) are iframes of the same root,
//! but served from another origin, `http://personal.localhost/<name>/<file>`, sandboxed (scripts only: no forms,
//! popups, dialogs, top navigation, nor the root's or the resources' pages) and with a Content-Security-Policy
//! that lets them load only their own files: nothing from the internet, nothing sent anywhere. They never take the
//! mouse or the keyboard, have no callbacks, and get only the client's fixed feed as `message` events. The
//! resources' pages ignore `message` events from them (SHIM).
//!
//! Links out: a resource page's `window.open(url)` or `<a target="_blank">` never opens a browser window of its
//! own. An `https:`, `http:` or `discord:` address goes to Windows (ShellExecute, as the launcher's links), so a
//! `https://discord.gg/...` invite opens the Discord app if it is installed, otherwise the browser; anything else is
//! dropped. The same goes for a page that tries to navigate the root page away. At most one address a second.

use std::collections::HashMap;
use std::io::{Read, Write};
use std::net::TcpStream;
use std::path::PathBuf;
use std::sync::{Arc, Mutex};
use std::time::Duration;

use tao::dpi::{PhysicalPosition, PhysicalSize};
use tao::event::Event;
use tao::event_loop::{ControlFlow, EventLoopBuilder};
use tao::platform::windows::{WindowBuilderExtWindows, WindowExtWindows};
use tao::window::WindowBuilder;
use wry::http::{header::CONTENT_TYPE, Request, Response};
use wry::{WebContext, WebViewBuilder};

// Frame kinds (client/nui.cpp has the same).
const TO_FILE: u8 = 1;
const TO_PAGE: u8 = 2;
const TO_DROP: u8 = 3;
const TO_MESSAGE: u8 = 4;
const TO_FOCUS: u8 = 5;
const TO_REPLY: u8 = 6;
// The player's own pages (client/nui.cpp has the same).
const TO_PFILE: u8 = 7;
const TO_PPAGE: u8 = 8;
const TO_PDROP: u8 = 9;
const TO_PMESSAGE: u8 = 12;
const FROM_CALL: u8 = 10;
const FROM_HELLO: u8 = 11;

#[repr(C)]
#[derive(Default)]
struct Rect {
    left: i32,
    top: i32,
    right: i32,
    bottom: i32,
}
#[repr(C)]
#[derive(Default)]
struct Point {
    x: i32,
    y: i32,
}

#[link(name = "user32")]
extern "system" {
    fn GetClientRect(hwnd: isize, r: *mut Rect) -> i32;
    fn ClientToScreen(hwnd: isize, p: *mut Point) -> i32;
    fn IsWindow(hwnd: isize) -> i32;
    fn IsIconic(hwnd: isize) -> i32;
    fn SetForegroundWindow(hwnd: isize) -> i32;
    fn SetLayeredWindowAttributes(hwnd: isize, key: u32, alpha: u8, flags: u32) -> i32;
    fn GetWindow(hwnd: isize, cmd: u32) -> isize;
    fn SetWindowPos(hwnd: isize, after: isize, x: i32, y: i32, cx: i32, cy: i32, flags: u32) -> i32;
    fn GetForegroundWindow() -> isize;
    fn GetWindowThreadProcessId(hwnd: isize, pid: *mut u32) -> u32;
    fn ShowWindow(hwnd: isize, cmd: i32) -> i32;
    fn GetWindowLongW(hwnd: isize, index: i32) -> i32;
}

const GW_HWNDPREV: u32 = 3;
const GWL_EXSTYLE: i32 = -20;
const WS_EX_TOPMOST: i32 = 0x0008;
const HWND_NOTOPMOST: isize = -2;
const SW_HIDE: i32 = 0;
const SW_SHOWNOACTIVATE: i32 = 4;

fn topmost(hwnd: isize) -> bool {
    hwnd != 0 && unsafe { GetWindowLongW(hwnd, GWL_EXSTYLE) } & WS_EX_TOPMOST != 0
}

/// Whether the game is the program in use: not minimized, and the foreground window is one of the game's
/// process (the game, ViceHook's overlay, its console) or this one (a page with the focus). `None` while no
/// window has the foreground (Windows is switching, alt-tab): keep what is shown.
fn game_in_use(game: isize, game_pid: u32) -> Option<bool> {
    unsafe {
        if IsIconic(game) != 0 {
            return Some(false);
        }
        let fg = GetForegroundWindow();
        if fg == 0 {
            return None;
        }
        let mut pid = 0u32;
        GetWindowThreadProcessId(fg, &mut pid);
        Some(fg == game || pid == game_pid || pid == std::process::id())
    }
}

/// Keeps the pages window in front of the game's window. Being owned by it is not enough across two
/// processes: once a page gives the keyboard back (SetForegroundWindow on the game), the game's window can end
/// up in front of this one, and a page that holds no focus (a chat, a HUD) is then drawn under the game. Seen
/// on Windows 11 with the game borderless: front to back "ViceHook overlay, game, pages".
/// Puts it just in front of the game, under whatever is in front of the game, so a program in front of the
/// game still covers the pages. Does nothing while the order is already right.
fn keep_above_game(me: isize, game: isize) {
    unsafe {
        let mut h = GetWindow(game, GW_HWNDPREV);
        let mut n = 0;
        while h != 0 && n < 4096 {
            if h == me {
                return;
            }
            h = GetWindow(h, GW_HWNDPREV);
            n += 1;
        }
        // after: the window just in front of the game (0, HWND_TOP, when the game is the front one). Not a
        // topmost one (ViceHook's overlay is): put after it, this window became topmost too and stayed over
        // every program once the game lost the foreground. Then HWND_TOP: in front of the game, under them.
        let mut above = GetWindow(game, GW_HWNDPREV);
        if topmost(above) && !topmost(game) {
            above = 0;
        }
        if topmost(me) && !topmost(game) {
            SetWindowPos(me, HWND_NOTOPMOST, 0, 0, 0, 0, 0x0001 | 0x0002 | 0x0010 | 0x0200);
        }
        // SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE | SWP_NOOWNERZORDER
        SetWindowPos(me, above, 0, 0, 0, 0, 0x0001 | 0x0002 | 0x0010 | 0x0200);
    }
}

/// Whether the mouse goes through the window to the game. Through: tao makes the window layered
/// (WS_EX_TRANSPARENT | WS_EX_LAYERED), and a layered window is not drawn until its attributes are set
/// (LWA_ALPHA, opaque: the page's own transparency stays).
fn click_through(window: &tao::window::Window, on: bool) {
    let _ = window.set_ignore_cursor_events(on);
    if on {
        unsafe { SetLayeredWindowAttributes(window.hwnd() as isize, 0, 255, 2) };
    }
}
#[link(name = "kernel32")]
extern "system" {
    fn OpenProcess(access: u32, inherit: i32, pid: u32) -> *mut core::ffi::c_void;
    fn WaitForSingleObject(h: *mut core::ffi::c_void, ms: u32) -> u32;
}

enum Ev {
    Frame(u8, Vec<Vec<u8>>),
    Tick,
    Quit(String),
}

type Files = Arc<Mutex<HashMap<String, HashMap<String, Vec<u8>>>>>;

pub fn run(args: &[String]) -> Result<(), String> {
    let arg = |name: &str| -> Option<String> {
        args.iter().position(|a| a == name).and_then(|i| args.get(i + 1)).cloned()
    };
    let port: u16 = arg("--port").and_then(|p| p.parse().ok()).ok_or("nui: --port is needed")?;
    let game: isize = arg("--hwnd").and_then(|h| h.parse::<u64>().ok()).unwrap_or(0) as isize;
    let pid: u32 = arg("--pid").and_then(|p| p.parse().ok()).unwrap_or(0);

    let stream = TcpStream::connect(("127.0.0.1", port)).map_err(|e| format!("nui: cannot reach the game: {e}"))?;
    let _ = stream.set_nodelay(true);
    let writer = Arc::new(Mutex::new(stream.try_clone().map_err(|e| e.to_string())?));

    let event_loop = EventLoopBuilder::<Ev>::with_user_event().build();
    let mut builder = WindowBuilder::new()
        .with_title("VI:MP pages")
        .with_decorations(false)
        .with_transparent(true)
        .with_resizable(false)
        .with_focused(false)
        .with_focusable(false)
        .with_skip_taskbar(true)
        .with_undecorated_shadow(false)
        .with_inner_size(PhysicalSize::new(1280u32, 720u32));
    if game != 0 {
        builder = builder.with_owner_window(game);
    }
    let window = builder.build(&event_loop).map_err(|e| format!("nui: cannot open the window: {e}"))?;
    click_through(&window, true);

    // The socket, read on a thread of its own.
    {
        let proxy = event_loop.create_proxy();
        let mut s = stream;
        std::thread::spawn(move || loop {
            let mut len = [0u8; 4];
            if s.read_exact(&mut len).is_err() {
                let _ = proxy.send_event(Ev::Quit("the game closed the socket".into()));
                return;
            }
            let mut body = vec![0u8; u32::from_le_bytes(len) as usize];
            if s.read_exact(&mut body).is_err() || body.is_empty() {
                let _ = proxy.send_event(Ev::Quit("the game closed the socket".into()));
                return;
            }
            let kind = body[0];
            let mut fields = Vec::new();
            let mut p = &body[1..];
            while p.len() >= 4 {
                let n = u32::from_le_bytes([p[0], p[1], p[2], p[3]]) as usize;
                if p.len() < 4 + n {
                    break;
                }
                fields.push(p[4..4 + n].to_vec());
                p = &p[4 + n..];
            }
            if proxy.send_event(Ev::Frame(kind, fields)).is_err() {
                return;
            }
        });
    }
    // Ten times a second: follow the game's window; end with the game.
    {
        let proxy = event_loop.create_proxy();
        std::thread::spawn(move || {
            // SYNCHRONIZE; the handle lives as long as this thread (as this program).
            let proc = if pid != 0 { (unsafe { OpenProcess(0x0010_0000, 0, pid) }) as usize } else { 0 };
            loop {
                std::thread::sleep(Duration::from_millis(100));
                if proc != 0 && unsafe { WaitForSingleObject(proc as *mut core::ffi::c_void, 0) } == 0 {
                    let _ = proxy.send_event(Ev::Quit("the game ended".into()));
                    return;
                }
                if proxy.send_event(Ev::Tick).is_err() {
                    return;
                }
            }
        });
    }

    let files: Files = Arc::new(Mutex::new(HashMap::new()));
    let personal: Files = Arc::new(Mutex::new(HashMap::new()));
    let served_personal = personal.clone();
    let data = std::env::var_os("LOCALAPPDATA").map(|d| PathBuf::from(d).join("ViMP").join("nui"));
    let mut web = WebContext::new(data);
    let served = files.clone();
    let calls = writer.clone();
    let webview = WebViewBuilder::new_with_web_context(&mut web)
        .with_transparent(true)
        .with_custom_protocol("nui".into(), move |_id, req| serve(&served, req))
        .with_custom_protocol("personal".into(), move |_id, req| serve_personal(&served_personal, req))
        .with_ipc_handler(move |req: Request<String>| {
            // "id\nresource\nname\nbody", from the root page's __vimpCall.
            let mut it = req.body().splitn(4, '\n');
            let (id, res, name, body) = (it.next(), it.next(), it.next(), it.next());
            if let (Some(id), Some(res), Some(name)) = (id, res, name) {
                send(&calls, FROM_CALL, &[res.as_bytes(), name.as_bytes(), body.unwrap_or("").as_bytes(), id.as_bytes()]);
            }
        })
        .with_new_window_req_handler(|url, _features| {
            // Never WebView2's own popup window: the address, if allowed, goes to Windows.
            open_external(&url);
            wry::NewWindowResponse::Deny
        })
        .with_navigation_handler(|url| {
            // The root page and the iframes' own origins stay; anything else would take every page down.
            if is_own_page(&url) {
                return true;
            }
            open_external(&url);
            false
        })
        .with_devtools(std::env::var_os("VIMP_NUI_DEVTOOLS").is_some())
        .with_url("http://nui.localhost/")
        .build(&window)
        .map_err(|e| format!("nui: cannot start WebView2 (is the WebView2 runtime installed?): {e}"))?;
    if std::env::var_os("VIMP_NUI_DEVTOOLS").is_none() {
        game_like(&webview);
    }
    send(&writer, FROM_HELLO, &[]);

    let mut last = (0, 0, 0, 0);
    let game_pid = if game != 0 {
        let mut p = 0u32;
        unsafe { GetWindowThreadProcessId(game, &mut p) };
        if p != 0 { p } else { pid }
    } else {
        pid
    };
    let mut shown = true;
    let mut kb_focus = false;
    let mut cursor_focus = false;
    let mut pages = 0usize;
    event_loop.run(move |event, _, flow| {
        *flow = ControlFlow::Wait;
        let Event::UserEvent(ev) = event else { return };
        match ev {
            Ev::Quit(why) => {
                eprintln!("vimp nui: {why}");
                *flow = ControlFlow::Exit;
            }
            Ev::Tick => {
                if game == 0 {
                    return;
                }
                if unsafe { IsWindow(game) } == 0 {
                    *flow = ControlFlow::Exit;
                    return;
                }
                match game_in_use(game, game_pid) {
                    Some(false) => {
                        if shown {
                            shown = false;
                            unsafe { ShowWindow(window.hwnd() as isize, SW_HIDE) };
                        }
                        return;
                    }
                    Some(true) if !shown => {
                        shown = true;
                        unsafe { ShowWindow(window.hwnd() as isize, SW_SHOWNOACTIVATE) };
                    }
                    _ => {}
                }
                if !shown || unsafe { IsIconic(game) } != 0 {
                    return;
                }
                let mut r = Rect::default();
                let mut p = Point::default();
                unsafe {
                    GetClientRect(game, &mut r);
                    ClientToScreen(game, &mut p);
                }
                keep_above_game(window.hwnd() as isize, game);
                let now = (p.x, p.y, r.right - r.left, r.bottom - r.top);
                if now != last && now.2 > 0 && now.3 > 0 {
                    last = now;
                    window.set_outer_position(PhysicalPosition::new(now.0, now.1));
                    window.set_inner_size(PhysicalSize::new(now.2 as u32, now.3 as u32));
                }
            }
            Ev::Frame(kind, f) => {
                let s = |i: usize| f.get(i).map(|b| String::from_utf8_lossy(b).to_string()).unwrap_or_default();
                match kind {
                    TO_FILE => {
                        if let (Some(res), Some(path), Some(bytes)) = (f.first(), f.get(1), f.get(2)) {
                            let res = String::from_utf8_lossy(res).to_string();
                            let path = String::from_utf8_lossy(path).replace('\\', "/");
                            if valid_resource_name(&res) && valid_file_path(&path) {
                                files.lock().unwrap().entry(res).or_default().insert(path, bytes.clone());
                            }
                        }
                    }
                    TO_PAGE => {
                        let (res, path) = (s(0), s(1).replace('\\', "/"));
                        let path = path.trim_start_matches('/').to_string();
                        if !valid_resource_name(&res) || !valid_file_path(&path) {
                            return;
                        }
                        pages += 1;
                        let _ = webview.evaluate_script(&format!(
                            "__vimpPage({},{})",
                            js_str(&res),
                            js_str(&format!("/{}/{}", res, path.trim_start_matches('/')))
                        ));
                    }
                    TO_DROP => {
                        let res = s(0);
                        pages = pages.saturating_sub(1);
                        files.lock().unwrap().remove(&res);
                        let _ = webview.evaluate_script(&format!("__vimpDrop({})", js_str(&res)));
                    }
                    TO_MESSAGE => {
                        // The text is JSON from the game's json.encode: a value JavaScript reads as it is.
                        let json = s(1);
                        let value = if json.trim().is_empty() { "null".to_string() } else { json };
                        let _ = webview.evaluate_script(&format!(
                            "__vimpMsg({},JSON.parse({}))",
                            js_str(&s(0)),
                            js_str(&value)
                        ));
                    }
                    TO_FOCUS => {
                        let (res, kb, cursor) = (s(0), s(1) == "1", s(2) == "1");
                        let wants = kb || cursor;
                        let _ = webview.evaluate_script(&format!(
                            "__vimpFocus({},{},{})",
                            js_str(&res),
                            kb,
                            cursor
                        ));
                        if wants != kb_focus || cursor != cursor_focus {
                            kb_focus = kb;
                            cursor_focus = cursor;
                            click_through(&window, !cursor_focus);
                            window.set_focusable(wants);
                            if wants {
                                unsafe { SetForegroundWindow(window.hwnd()) };
                                if kb {
                                    window.set_focus();
                                }
                                if kb || cursor {
                                    let _ = webview.focus();
                                }
                            } else if game != 0 {
                                unsafe { SetForegroundWindow(game) };
                            }
                        }
                    }
                    TO_PFILE => {
                        if let (Some(name), Some(path), Some(bytes)) = (f.first(), f.get(1), f.get(2)) {
                            let name = String::from_utf8_lossy(name).to_string();
                            let path = String::from_utf8_lossy(path).replace('\\', "/");
                            if valid_personal_name(&name) && valid_file_path(&path) {
                                personal.lock().unwrap().entry(name).or_default().insert(path, bytes.clone());
                            }
                        }
                    }
                    TO_PPAGE => {
                        let (name, path) = (s(0), s(1).replace('\\', "/"));
                        if !valid_personal_name(&name) || !valid_file_path(&path) {
                            return;
                        }
                        let _ = webview.evaluate_script(&format!(
                            "__vimpPPage({},{})",
                            js_str(&name),
                            js_str(&format!("http://personal.localhost/{name}/{path}"))
                        ));
                    }
                    TO_PDROP => {
                        let name = s(0);
                        personal.lock().unwrap().remove(&name);
                        let _ = webview.evaluate_script(&format!("__vimpPDrop({})", js_str(&name)));
                    }
                    TO_PMESSAGE => {
                        let json = s(1);
                        let value = if json.trim().is_empty() { "null".to_string() } else { json };
                        let _ = webview.evaluate_script(&format!("__vimpPMsg({},JSON.parse({}))", js_str(&s(0)), js_str(&value)));
                    }
                    TO_REPLY => {
                        let _ = webview.evaluate_script(&format!("__vimpReply({},{})", s(0).parse::<u32>().unwrap_or(0), js_str(&s(1))));
                    }
                    _ => {}
                }
            }
        }
    });
}

/// Makes the pages behave like a game's UI and not like a browser, as FiveM's NUI does: no context menu on a
/// right click (Back, Reload, Print...), no browser shortcuts (F5, Ctrl+R, Ctrl+P, Ctrl+F, Alt+Left...), no
/// zoom (Ctrl+wheel, Ctrl+plus/minus) and no status bar with link addresses. Editing keys (typing, Ctrl+C/V in
/// a field) still work. `VIMP_NUI_DEVTOOLS` leaves everything as it was, for debugging pages.
fn game_like(webview: &wry::WebView) {
    use webview2_com::Microsoft::Web::WebView2::Win32::ICoreWebView2Settings3;
    use windows_core::Interface;
    use wry::WebViewExtWindows;
    let result: windows_core::Result<()> = (|| unsafe {
        let settings = webview.controller().CoreWebView2()?.Settings()?;
        settings.SetAreDefaultContextMenusEnabled(false)?;
        settings.SetIsZoomControlEnabled(false)?;
        settings.SetIsStatusBarEnabled(false)?;
        settings.cast::<ICoreWebView2Settings3>()?.SetAreBrowserAcceleratorKeysEnabled(false)?;
        Ok(())
    })();
    if let Err(e) = result {
        eprintln!("vimp nui: could not turn the browser features off: {e}");
    }
}

/// An address a page may hand to Windows: `https:`, `http:` (to a host) or `discord:`, short, and with no space,
/// quote or control character that ShellExecute or a command line could read another way. No `file:`,
/// `ms-settings:`, `javascript:` nor any other scheme.
fn external_link_allowed(url: &str) -> bool {
    if url.is_empty() || url.len() > 2048 || url.chars().any(|c| c.is_control() || c.is_whitespace() || matches!(c, '"' | '<' | '>' | '\\' | '^' | '`' | '|')) {
        return false;
    }
    let Some((scheme, rest)) = url.split_once(':') else {
        return false;
    };
    match scheme.to_ascii_lowercase().as_str() {
        "https" | "http" => rest.starts_with("//") && rest[2..].split(['/', '?', '#']).next().is_some_and(|h| !h.is_empty()),
        "discord" => !rest.is_empty(),
        _ => false,
    }
}

/// The pages' own addresses (the root, the resources' and the player's pages), which the window may navigate to.
fn is_own_page(url: &str) -> bool {
    let lower = url.to_ascii_lowercase();
    let rest = lower.strip_prefix("http://").or_else(|| lower.strip_prefix("https://"));
    lower == "about:blank"
        || rest.is_some_and(|r| {
            let host = r.split(['/', '?', '#']).next().unwrap_or("");
            host == "nui.localhost" || host == "personal.localhost"
        })
}

/// Hands an allowed address to Windows, at most one a second (a page cannot open a flood of tabs).
fn open_external(url: &str) {
    static LAST: Mutex<Option<std::time::Instant>> = Mutex::new(None);
    if !external_link_allowed(url) {
        eprintln!("vimp nui: not opening {:?}: only https, http and discord links", url.chars().take(200).collect::<String>());
        return;
    }
    {
        let mut last = LAST.lock().unwrap();
        if last.is_some_and(|t| t.elapsed() < Duration::from_secs(1)) {
            return;
        }
        *last = Some(std::time::Instant::now());
    }
    if !crate::window::open_url(url) {
        eprintln!("vimp nui: Windows could not open {url}");
    }
}

fn send(w: &Arc<Mutex<TcpStream>>, kind: u8, fields: &[&[u8]]) {
    let mut body = vec![kind];
    for f in fields {
        body.extend_from_slice(&(f.len() as u32).to_le_bytes());
        body.extend_from_slice(f);
    }
    let mut out = (body.len() as u32).to_le_bytes().to_vec();
    out.extend_from_slice(&body);
    let _ = w.lock().unwrap().write_all(&out);
}

/// A resource name the game may send: 1 to 64 of A-Z a-z 0-9 _ - (client/script_guard.h).
fn valid_resource_name(s: &str) -> bool {
    !s.is_empty() && s.len() <= 64 && s.bytes().all(|b| b.is_ascii_alphanumeric() || b == b'_' || b == b'-')
}

/// The path of a file in a resource: relative, '/' between non-empty parts, none "." or "..", and no
/// character a URL or Windows path could read another way (client/script_guard.h).
fn valid_file_path(s: &str) -> bool {
    !s.is_empty()
        && s.len() <= 260
        && !s.starts_with('/')
        && s.split('/').all(|p| {
            !p.is_empty()
                && p != "."
                && p != ".."
                && !p.chars().any(|c| c.is_control() || matches!(c, '\\' | ':' | '*' | '?' | '"' | '<' | '>' | '|'))
        })
}

/// A JavaScript string literal (JSON's rules, which JavaScript reads).
fn js_str(s: &str) -> String {
    let mut o = String::with_capacity(s.len() + 2);
    o.push('"');
    for c in s.chars() {
        match c {
            '"' => o.push_str("\\\""),
            '\\' => o.push_str("\\\\"),
            '\n' => o.push_str("\\n"),
            '\r' => o.push_str("\\r"),
            '\t' => o.push_str("\\t"),
            '\u{2028}' => o.push_str("\\u2028"),
            '\u{2029}' => o.push_str("\\u2029"),
            c if (c as u32) < 0x20 => o.push_str(&format!("\\u{:04x}", c as u32)),
            c => o.push(c),
        }
    }
    o.push('"');
    o
}

fn mime(path: &str) -> &'static str {
    let ext = path.rsplit('.').next().unwrap_or("").to_ascii_lowercase();
    match ext.as_str() {
        "html" | "htm" => "text/html; charset=utf-8",
        "js" | "mjs" => "text/javascript; charset=utf-8",
        "css" => "text/css; charset=utf-8",
        "json" => "application/json",
        "svg" => "image/svg+xml",
        "png" => "image/png",
        "jpg" | "jpeg" => "image/jpeg",
        "webp" => "image/webp",
        "gif" => "image/gif",
        "woff" => "font/woff",
        "woff2" => "font/woff2",
        "ttf" => "font/ttf",
        "otf" => "font/otf",
        "ogg" => "audio/ogg",
        "mp3" => "audio/mpeg",
        "wav" => "audio/wav",
        _ => "application/octet-stream",
    }
}

fn serve(files: &Files, req: Request<Vec<u8>>) -> Response<std::borrow::Cow<'static, [u8]>> {
    let path = percent_decode(req.uri().path());
    let reply = |status: u16, ty: &str, body: Vec<u8>| {
        Response::builder()
            .status(status)
            .header(CONTENT_TYPE, ty)
            .header("Cache-Control", "no-store")
            .body(std::borrow::Cow::Owned(body))
            .unwrap()
    };
    if path == "/" || path.is_empty() {
        return reply(200, "text/html; charset=utf-8", ROOT.as_bytes().to_vec());
    }
    let rest = path.trim_start_matches('/');
    let (res, file) = rest.split_once('/').unwrap_or((rest, ""));
    let got = files.lock().unwrap().get(res).and_then(|m| m.get(file).cloned());
    match got {
        Some(bytes) if mime(file).starts_with("text/html") => {
            // The page's own scripts run after ours: GetParentResourceName and the callbacks exist from the start.
            let shim = format!("<script>{}</script>", SHIM.replace("__RES__", &js_str(res)));
            let html = String::from_utf8_lossy(&bytes).to_string();
            let lower = html.to_ascii_lowercase();
            let at = lower.find("<head>").map(|i| i + 6).unwrap_or(0);
            let mut out = html[..at].to_string();
            out.push_str(&shim);
            out.push_str(&html[at..]);
            reply(200, mime(file), out.into_bytes())
        }
        Some(bytes) => reply(200, mime(file), bytes),
        None => reply(404, "text/plain", format!("not found: {path}").into_bytes()),
    }
}

/// A personal resource's name (the hub's rule): 2 to 48 of a-z 0-9 - _, starting with a letter or a digit.
fn valid_personal_name(s: &str) -> bool {
    let b = s.as_bytes();
    (2..=48).contains(&b.len())
        && (b[0].is_ascii_lowercase() || b[0].is_ascii_digit())
        && b.iter().all(|&c| c.is_ascii_lowercase() || c.is_ascii_digit() || c == b'-' || c == b'_')
}

/// What a personal page may load: its own folder and nothing else (no internet, no other page, no frames).
fn personal_csp(name: &str) -> String {
    let own = format!("http://personal.localhost/{name}/");
    format!(
        "default-src {own}; script-src {own} 'unsafe-inline' 'unsafe-eval'; style-src {own} 'unsafe-inline'; \
         img-src {own} data: blob:; font-src {own} data:; media-src {own} data: blob:; connect-src {own}; \
         worker-src 'none'; child-src 'none'; frame-src 'none'; object-src 'none'; form-action 'none'; base-uri 'none'"
    )
}

fn serve_personal(files: &Files, req: Request<Vec<u8>>) -> Response<std::borrow::Cow<'static, [u8]>> {
    let path = percent_decode(req.uri().path());
    // The page is sandboxed (its origin is "null"): its own fetches of its files need this answer; any other page
    // (a resource's, origin nui.localhost) gets no such header, so cannot read the player's pages.
    let sandboxed = req.headers().get("origin").map(|o| o.as_bytes() == b"null").unwrap_or(false);
    let rest = path.trim_start_matches('/');
    let (name, file) = rest.split_once('/').unwrap_or((rest, ""));
    let reply = |status: u16, ty: &str, body: Vec<u8>| {
        let mut r = Response::builder()
            .status(status)
            .header(CONTENT_TYPE, ty)
            .header("Cache-Control", "no-store")
            .header("X-Content-Type-Options", "nosniff")
            .header("Content-Security-Policy", personal_csp(if valid_personal_name(name) { name } else { "-" }));
        if sandboxed {
            r = r.header("Access-Control-Allow-Origin", "null");
        }
        r.body(std::borrow::Cow::Owned(body)).unwrap()
    };
    if !valid_personal_name(name) || !valid_file_path(file) {
        return reply(404, "text/plain", b"not found".to_vec());
    }
    let got = files.lock().unwrap().get(name).and_then(|m| m.get(file).cloned());
    match got {
        Some(bytes) if mime(file).starts_with("text/html") => {
            let html = String::from_utf8_lossy(&bytes).to_string();
            let lower = html.to_ascii_lowercase();
            let at = lower.find("<head>").map(|i| i + 6).unwrap_or(0);
            let mut out = html[..at].to_string();
            out.push_str(PSHIM);
            out.push_str(&html[at..]);
            reply(200, mime(file), out.into_bytes())
        }
        Some(bytes) => reply(200, mime(file), bytes),
        None => reply(404, "text/plain", b"not found".to_vec()),
    }
}

/// First in a personal page: what the sandbox and the CSP leave and a page does not need (peer-to-peer
/// connections are not covered by connect-src).
const PSHIM: &str = "<script>(function(){['RTCPeerConnection','webkitRTCPeerConnection','RTCDataChannel','WebTransport']\
.forEach(function(k){try{delete window[k]}catch(e){}try{Object.defineProperty(window,k,{value:undefined,configurable:false})}catch(e){}});})();</script>";

fn percent_decode(s: &str) -> String {
    let b = s.as_bytes();
    let mut out = Vec::with_capacity(b.len());
    let mut i = 0;
    while i < b.len() {
        if b[i] == b'%' && i + 2 < b.len() {
            if let Ok(v) = u8::from_str_radix(&s[i + 1..i + 3], 16) {
                out.push(v);
                i += 3;
                continue;
            }
        }
        out.push(b[i]);
        i += 1;
    }
    String::from_utf8_lossy(&out).to_string()
}

/// The root page: one iframe per resource page, the bridge to the window (window.ipc), and the focus.
const ROOT: &str = r#"<!doctype html><html><head><meta charset="utf-8"><style>
html,body{margin:0;width:100%;height:100%;overflow:hidden;background:transparent}
iframe{position:fixed;inset:0;width:100%;height:100%;border:0;background:transparent;pointer-events:none;z-index:1}
iframe.focus{pointer-events:auto;z-index:10}
iframe.personal{z-index:0;pointer-events:none}iframe.personal.hide{visibility:hidden}
</style></head><body><script>
const frames={},calls={};let next=1,order=0;
const msg=(w,d)=>{try{w.dispatchEvent(new MessageEvent('message',{data:d}))}catch(e){w.postMessage(d,'*')}};
window.__vimpPage=(res,url)=>{__vimpDrop(res);const el=document.createElement('iframe');el.setAttribute('allowtransparency','true');
 const fr={el,ready:false,q:[],z:++order};frames[res]=fr;el.style.zIndex=String(fr.z);
 el.onload=()=>{fr.ready=true;for(const m of fr.q)msg(el.contentWindow,m);fr.q=[]};
 el.src=url;document.body.appendChild(el)};
window.__vimpDrop=res=>{const fr=frames[res];if(fr){fr.el.remove();delete frames[res]}};
window.__vimpMsg=(res,data)=>{const fr=frames[res];if(!fr)return;if(fr.ready)msg(fr.el.contentWindow,data);else fr.q.push(data)};
window.__vimpFocus=(res,kb,cursor)=>{for(const k in frames){const f=frames[k];if(!f)continue;
 const on=k===res&&(kb||cursor);f.el.classList.toggle('focus',on&&cursor);f.el.style.zIndex=on?'10':String(f.z);
 if(on&&kb){f.el.focus();try{f.el.contentWindow.focus()}catch(e){}}}};
window.__vimpCall=(res,name,body)=>new Promise(ok=>{const id=next++;calls[id]=ok;
 window.ipc.postMessage(id+'\n'+res+'\n'+name+'\n'+(body==null?'{}':String(body)))});
window.__vimpReply=(id,text)=>{const ok=calls[id];delete calls[id];if(ok)ok(text==null||text===''?'{}':text)};
const mine={};
window.__vimpPPage=(name,url)=>{__vimpPDrop(name);const el=document.createElement('iframe');el.className='personal';
 el.setAttribute('sandbox','allow-scripts');el.setAttribute('allowtransparency','true');el.setAttribute('tabindex','-1');
 el.setAttribute('referrerpolicy','no-referrer');const fr={el,ready:false,last:null};mine[name]=fr;
 el.onload=()=>{fr.ready=true;if(fr.last)el.contentWindow.postMessage(fr.last,'*')};el.src=url;document.body.prepend(el)};
window.__vimpPDrop=name=>{const fr=mine[name];if(fr){fr.el.remove();delete mine[name]}};
window.__vimpPMsg=(name,data)=>{const fr=mine[name];if(!fr)return;fr.el.classList.toggle('hide',!!(data&&data.paused));
 if(fr.ready)fr.el.contentWindow.postMessage(data,'*');else fr.last=data};
</script></body></html>"#;

/// Put first in every resource page. `https://<resource>/<name>` (a host with no dot) is a callback; the rest
/// goes out as usual.
const SHIM: &str = r#"(function(){var R=__RES__;window.GetParentResourceName=function(){return R};var P=window.parent;
window.addEventListener('message',function(e){if(e.origin==='null'||e.origin==='http://personal.localhost')e.stopImmediatePropagation()},true);
function cb(u){try{var x=new URL(String(u),location.href);var h=x.hostname,p=x.protocol;
 if(p!=='https:'&&p!=='http:')return null;if(h.indexOf('.')>=0&&h!=='localhost')return null;
 var name=decodeURIComponent(x.pathname.replace(/^\//,''));if(!name)return null;
 return[h.replace(/^cfx-nui-/i,''),name]}catch(e){}return null}
function bodyOf(o){if(!o||o.body==null)return'{}';return typeof o.body==='string'?o.body:String(o.body)}
function resp(t){if(t==null||t==='')t='{}';return new Response(t,{status:200,headers:{'Content-Type':'application/json; charset=UTF-8'}})}
var F=window.fetch;window.fetch=function(u,o){var url=u&&typeof u==='object'&&u.url?u.url:u;var c=cb(url);if(!c)return F.apply(this,arguments);
 return P.__vimpCall(c[0],c[1],bodyOf(o)).then(resp)};
var X=window.XMLHttpRequest.prototype,O=X.open,S=X.send,H=X.setRequestHeader;
X.open=function(m,u){this.__v=cb(u);if(!this.__v)return O.apply(this,arguments);this.__vm=m||'POST'};
X.setRequestHeader=function(){if(!this.__v)return H.apply(this,arguments)};
X.send=function(b){var t=this;if(!t.__v)return S.apply(t,arguments);P.__vimpCall(t.__v[0],t.__v[1],b==null?'{}':b).then(function(r){
 ['readyState','status','responseText','response','statusText'].forEach(function(k,i){Object.defineProperty(t,k,{value:[4,200,r,r,'OK'][i],configurable:true})});
 t.getResponseHeader=function(){return'application/json; charset=UTF-8'};t.getAllResponseHeaders=function(){return'content-type: application/json; charset=UTF-8\r\n'};
 ['readystatechange','load','loadend'].forEach(function(e){var h=t['on'+e];if(h)h.call(t,new Event(e));t.dispatchEvent(new Event(e))})})};
})();"#;

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn strings_for_javascript() {
        assert_eq!(js_str("a\"b\\c\nd"), r#""a\"b\\c\nd""#);
        assert_eq!(js_str("\u{1}"), "\"\\u0001\"");
    }

    #[test]
    fn pages_get_the_shim_and_files_their_type() {
        let files: Files = Arc::new(Mutex::new(HashMap::new()));
        files.lock().unwrap().entry("menu".into()).or_default().insert("html/index.html".into(), b"<html><head><title>x</title></head></html>".to_vec());
        files.lock().unwrap().entry("menu".into()).or_default().insert("html/app.js".into(), b"1".to_vec());
        let get = |p: &str| serve(&files, Request::builder().uri(format!("http://nui.localhost{p}")).body(Vec::new()).unwrap());
        let page = get("/menu/html/index.html");
        let body = String::from_utf8(page.body().to_vec()).unwrap();
        assert!(body.starts_with("<html><head><script>(function(){var R=\"menu\""), "{body}");
        assert!(body.contains("<title>x</title>"));
        assert_eq!(get("/menu/html/app.js").headers()[CONTENT_TYPE], "text/javascript; charset=utf-8");
        assert_eq!(get("/menu/html/none.js").status(), 404);
        assert_eq!(get("/other/html/app.js").status(), 404);
        assert!(String::from_utf8(get("/").body().to_vec()).unwrap().contains("__vimpCall"));
    }

    #[test]
    fn names_and_paths_from_the_game_are_checked() {
        for ok in ["menu", "my-res_2", "A"] {
            assert!(valid_resource_name(ok), "{ok}");
        }
        for bad in ["", "a.b", "../x", "a/b", "a\\b", "a:b", "a\0b", "evil.com", &"x".repeat(65)] {
            assert!(!valid_resource_name(bad), "{bad}");
        }
        for ok in ["html/index.html", "__vimp_ui_page", "a b/c.js"] {
            assert!(valid_file_path(ok), "{ok}");
        }
        for bad in ["", "/x", "../x", "a/../b", "a//b", "./a", "a\\b", "c:/x", "a:stream", "a\0b", "x?y"] {
            assert!(!valid_file_path(bad), "{bad}");
        }
    }

    #[test]
    fn personal_pages_are_kept_to_their_own_files() {
        let files: Files = Arc::new(Mutex::new(HashMap::new()));
        files.lock().unwrap().entry("my-hud".into()).or_default().insert("index.html".into(), b"<html><head></head><body>hi</body></html>".to_vec());
        files.lock().unwrap().entry("my-hud".into()).or_default().insert("data.json".into(), b"{}".to_vec());
        let get = |p: &str, origin: Option<&str>| {
            let mut r = Request::builder().uri(format!("http://personal.localhost{p}"));
            if let Some(o) = origin {
                r = r.header("origin", o);
            }
            serve_personal(&files, r.body(Vec::new()).unwrap())
        };
        let page = get("/my-hud/index.html", None);
        let body = String::from_utf8(page.body().to_vec()).unwrap();
        assert!(body.starts_with("<html><head><script>(function(){['RTCPeerConnection'"), "{body}");
        assert!(!body.contains("__vimpCall") && !body.contains("GetParentResourceName"), "no callbacks for personal pages");
        let csp = page.headers()["Content-Security-Policy"].to_str().unwrap().to_string();
        assert!(csp.starts_with("default-src http://personal.localhost/my-hud/;"), "{csp}");
        assert!(csp.contains("connect-src http://personal.localhost/my-hud/;") && csp.contains("frame-src 'none'"), "{csp}");
        assert!(!csp.contains("https:") && !csp.contains(" *"), "nothing from the internet: {csp}");
        assert_eq!(get("/my-hud/data.json", Some("null")).headers()["Access-Control-Allow-Origin"], "null");
        assert!(get("/my-hud/data.json", Some("http://nui.localhost")).headers().get("Access-Control-Allow-Origin").is_none());
        assert_eq!(get("/my-hud/../x", None).status(), 404);
        assert_eq!(get("/Bad/index.html", None).status(), 404);
        assert_eq!(get("/other/index.html", None).status(), 404);
        let root = String::from_utf8(serve(&files, Request::builder().uri("http://nui.localhost/").body(Vec::new()).unwrap()).body().to_vec()).unwrap();
        assert!(root.contains("'sandbox','allow-scripts'") && root.contains("__vimpPMsg"));
        assert!(SHIM.contains("e.origin==='null'"), "resource pages ignore the personal pages' messages");
        for ok in ["my-hud", "a1", "9x"] {
            assert!(valid_personal_name(ok), "{ok}");
        }
        for bad in ["a", "My-hud", "-a", "a.b", "a/b", &"x".repeat(49)] {
            assert!(!valid_personal_name(bad), "{bad}");
        }
    }

    #[test]
    fn paths_are_decoded() {
        assert_eq!(percent_decode("/a%20b/c%2Fd"), "/a b/c/d");
        assert_eq!(percent_decode("/a%2"), "/a%2");
    }

    #[test]
    fn only_web_and_discord_links_go_out() {
        for ok in ["https://discord.gg/hJqGZ6JxWJ", "HTTPS://discord.com/invite/x", "http://example.com", "https://a.b/c?d=e#f", "discord://-/invite/x"] {
            assert!(external_link_allowed(ok), "{ok}");
        }
        for bad in [
            "",
            "file:///C:/Windows/System32/calc.exe",
            "ms-settings:privacy",
            "javascript:alert(1)",
            "data:text/html,x",
            "nui://menu/x",
            "C:\\Windows\\notepad.exe",
            "https:",
            "https://",
            "https:///x",
            "https:/discord.gg",
            "discord:",
            "https://a.b/ x",
            "https://a.b/\"x",
            "https://a.b/\nx",
            "//discord.gg/x",
        ] {
            assert!(!external_link_allowed(bad), "{bad}");
        }
        assert!(!external_link_allowed(&format!("https://a.b/{}", "x".repeat(2048))));
    }

    #[test]
    fn the_window_stays_on_its_own_pages() {
        for own in ["http://nui.localhost/", "http://nui.localhost/menu/index.html", "https://personal.localhost/p/a", "about:blank"] {
            assert!(is_own_page(own), "{own}");
        }
        for other in ["https://discord.gg/x", "http://nui.localhost.evil.com/", "http://evil.com/nui.localhost", "file:///C:/x"] {
            assert!(!is_own_page(other), "{other}");
        }
    }
}
