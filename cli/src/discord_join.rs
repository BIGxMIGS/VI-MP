//! During play, servers advertising a Discord application can ask for identify.
//! The only URL opened by the launcher is Discord's. A fresh loopback listener
//! and state tie the answer to this launch. The OAuth code stays on the server.

use crate::{link, update::Json, window};
use std::io::{BufRead, BufReader, Read, Write};
use std::net::{TcpListener, TcpStream};
use std::time::{Duration, Instant};

fn state() -> Option<String> {
    #[link(name = "bcrypt")]
    extern "system" {
        fn BCryptGenRandom(algorithm: usize, bytes: *mut u8, len: u32, flags: u32) -> i32;
    }
    let mut bytes = [0u8; 24];
    // BCRYPT_USE_SYSTEM_PREFERRED_RNG, no algorithm handle.
    let status = unsafe { BCryptGenRandom(0, bytes.as_mut_ptr(), bytes.len() as u32, 2) };
    (status == 0).then(|| bytes.map(|b| format!("{b:02x}")).concat())
}

fn authorize(addr: &str, info: &str, state: &str) -> Option<String> {
    let server = link::server(&format!("vimp://{addr}"))?;
    if !server.eq_ignore_ascii_case(addr) {
        return None;
    }
    let (host, port) = server.rsplit_once(':')?;
    let json = Json::parse(info.trim())?;
    let app = json.get("vars")?.str("discord_application")?;
    if !(17..=20).contains(&app.len()) || !app.bytes().all(|b| b.is_ascii_digit()) {
        return None;
    }
    let redirect = format!("https%3A%2F%2F{host}%2Fvimp%2Fdiscord%2F{port}%2Fcallback");
    Some(format!("https://discord.com/oauth2/authorize?client_id={app}&response_type=code&scope=identify&redirect_uri={redirect}&state={state}&prompt=none"))
}

// Keep the ticket in a fragment (never in an HTTP request URL). Clear it
// immediately and POST to this listener, without any external page assets.
const PAGE: &str = r#"<!doctype html><title>VI:MP</title><p>Returning to VI:MP...</p>
<script>
const ticket = location.hash.slice(1);
const nonce = location.pathname.slice(1);
history.replaceState(null, "", "/");
fetch("/finish?" + nonce, {method:"POST", body:ticket})
.then(r => r.text()).then(text => document.querySelector("p").textContent = text);
</script>"#;

fn callback(stream: &mut TcpStream, state: &str, port: u16) -> Option<String> {
    stream.set_read_timeout(Some(Duration::from_secs(1))).ok()?;
    stream.set_write_timeout(Some(Duration::from_secs(1))).ok()?;
    let mut reader = BufReader::new((&mut *stream).take(4096));
    let mut line = String::new();
    reader.read_line(&mut line).ok()?;
    let get = line == format!("GET /{state} HTTP/1.1\r\n");
    if !get && line != format!("POST /finish?{state} HTTP/1.1\r\n") {
        return None;
    }
    let mut host = false;
    let mut len = None;
    loop {
        line.clear();
        reader.read_line(&mut line).ok()?;
        if line == "\r\n" {
            break;
        }
        let (name, value) = line.split_once(':')?;
        if name.eq_ignore_ascii_case("host") {
            host = value.trim() == format!("127.0.0.1:{port}");
        } else if name.eq_ignore_ascii_case("content-length") {
            len = value.trim().parse::<usize>().ok();
        }
    }
    if !host {
        return None;
    }
    let (kind, body, result) = if get {
        ("text/html", PAGE, None)
    } else {
        let mut data = [0; 96];
        let ticket = match len? {
            0 => String::new(),
            96 => {
                reader.read_exact(&mut data).ok()?;
                if !data.iter().all(u8::is_ascii_hexdigit) {
                    return None;
                }
                String::from_utf8(data.to_vec()).ok()?
            }
            _ => return None,
        };
        let message = if ticket.is_empty() { "Continuing without Discord." } else { "Return to VI:MP. You can close this tab." };
        ("text/plain", message, Some(ticket))
    };
    let _ = write!(stream, "HTTP/1.1 200 OK\r\nContent-Type: {kind}\r\nCache-Control: no-store\r\nReferrer-Policy: no-referrer\r\nConnection: close\r\nContent-Length: {}\r\n\r\n{body}", body.len());
    result
}

pub fn request(addr: &str) -> Option<String> {
    let info = window::http_get(&crate::resolve(addr)?, "/info.json")?;
    launch(addr, &info, window::open_url)
}

fn launch(addr: &str, info: &str, open: impl FnOnce(&str) -> bool) -> Option<String> {
    // Do not open a listener on legacy servers.
    if !info.contains("discord_application") {
        return None;
    }
    let listener = TcpListener::bind(("127.0.0.1", 0)).ok()?;
    let port = listener.local_addr().ok()?.port();
    let nonce = state()?;
    let url = authorize(addr, info, &format!("{port}.{nonce}"))?;
    listener.set_nonblocking(true).ok()?;
    println!("Waiting for Discord in your browser. Decline to continue without an identifier.");
    if !open(&url) {
        return None;
    }
    let start = Instant::now();
    while start.elapsed() < Duration::from_secs(120) {
        match listener.accept() {
            Ok((mut stream, _)) => {
                stream.set_nonblocking(false).ok()?;
                if let Some(ticket) = callback(&mut stream, &nonce, port) {
                    return (!ticket.is_empty()).then_some(ticket);
                }
            }
            Err(e) if e.kind() == std::io::ErrorKind::WouldBlock => std::thread::sleep(Duration::from_millis(50)),
            Err(_) => break,
        }
    }
    None
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn server_cannot_choose_a_browser_url_or_extra_scopes() {
        let info = r#"{"vars":{"discord_application":"123456789012345678"}}"#;
        let url = authorize("play.example:7788", info, "state").unwrap();
        assert!(url.starts_with("https://discord.com/oauth2/authorize?"));
        assert!(url.contains("&scope=identify&redirect_uri=https%3A%2F%2Fplay.example%2Fvimp%2Fdiscord%2F7788%2Fcallback"));
        assert!(authorize("play.example:7788", "{}", "state").is_none());
        assert!(authorize("play.example:7788", &info.replace("123", "&scope="), "state").is_none());
        assert!(authorize("play.example@other:7788", info, "state").is_none());
    }

    #[test]
    fn launch_follows_the_browser_return_and_legacy_servers_skip_it() {
        assert!(launch("play.example:7788", "{}", |_| panic!("opened a browser")).is_none());
        let info = r#"{"vars":{"discord_application":"123456789012345678"}}"#;
        let result = launch("play.example:7788", info, |url| {
            let state = url.split_once("&state=").unwrap().1.split('&').next().unwrap();
            let (port, nonce) = state.split_once('.').unwrap();
            let host = format!("127.0.0.1:{port}");
            let nonce = nonce.to_owned();
            std::thread::spawn(move || {
                let mut browser = TcpStream::connect(&host).unwrap();
                write!(browser, "GET /{nonce} HTTP/1.1\r\nHost: {host}\r\n\r\n").unwrap();
                let mut page = String::new();
                browser.read_to_string(&mut page).unwrap();
                assert!(page.contains(PAGE));
                let mut post = TcpStream::connect(&host).unwrap();
                write!(post, "POST /finish?{nonce} HTTP/1.1\r\nHost: {host}\r\nContent-Length: 96\r\n\r\n{}", "a".repeat(96)).unwrap();
                let mut reply = String::new();
                post.read_to_string(&mut reply).unwrap();
            });
            true
        });
        assert_eq!(result, Some("a".repeat(96)));
    }

    #[test]
    fn loopback_only_accepts_this_launch() {
        let listener = TcpListener::bind("127.0.0.1:0").unwrap();
        let port = listener.local_addr().unwrap().port();
        let nonce = state().unwrap();
        let send = |path: &str, data: &str| {
            let mut client = TcpStream::connect(listener.local_addr().unwrap()).unwrap();
            write!(client, "POST /finish?{path} HTTP/1.1\r\nHost: 127.0.0.1:{port}\r\nContent-Length: {}\r\n\r\n{data}", data.len()).unwrap();
            callback(&mut listener.accept().unwrap().0, &nonce, port)
        };
        let ticket = "b".repeat(96);
        assert_eq!(send("other", &ticket), None);
        assert_eq!(send(&nonce, "123456789012345678"), None);
        assert_eq!(send(&nonce, ""), Some(String::new()));
        assert_eq!(send(&nonce, &ticket), Some(ticket));
    }
}
