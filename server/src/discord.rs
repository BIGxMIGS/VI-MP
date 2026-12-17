//! A trusted OAuth callback issues one ticket per launch. The game proves possession
//! over its exact HELLO. No network requests or Discord credentials on the game server.

use std::fs;
use std::io::Read;
use std::path::Path;
use vimp_proto::{sha256::sha256, Msg};

// RFC 2104 for the fixed 64-byte ASCII ticket key. See client/serverkeys.h.
fn mac(key: &[u8; 64], hello: &[u8]) -> [u8; 32] {
    let mut inner = key.map(|b| b ^ 0x36).to_vec();
    inner.extend_from_slice(hello);
    let mut outer = key.map(|b| b ^ 0x5c).to_vec();
    outer.extend_from_slice(&sha256(&inner));
    sha256(&outer)
}

pub(crate) fn redeem(dir: &Path, hello: &[u8], now: u64) -> Option<u64> {
    let (prefix, handle, proof) = Msg::hello_discord(hello)?;
    let path = dir.join(format!("{handle}.ticket"));
    let mut record = String::new();
    fs::File::open(&path).ok()?.take(128).read_to_string(&mut record).ok()?;
    let mut fields = record.split(' ');
    let expires: u64 = fields.next()?.parse().ok()?;
    let user = fields.next()?;
    let key: &[u8; 64] = fields.next()?.as_bytes().try_into().ok()?;
    // Core floors startup time and elapsed time separately. The callback floors
    // their sum, which can put a freshly issued ticket one second ahead.
    const MAX_AHEAD: u64 = 300 + 1;
    if fields.next().is_some() || expires <= now || expires - now > MAX_AHEAD || !key.iter().all(u8::is_ascii_hexdigit) {
        return None;
    }
    if !(17..=20).contains(&user.len()) || user.starts_with('0') || !user.bytes().all(|b| b.is_ascii_digit()) {
        return None;
    }
    let id = user.parse().ok()?;
    let mismatch = mac(key, prefix).iter().zip(proof).fold(0u8, |diff, (a, b)| diff | (a ^ b));
    if mismatch != 0 {
        return None;
    }
    // Only the first consumer can remove it. Repeated HELLOs while pending or
    // connected use the existing session and never need to redeem again.
    fs::remove_file(path).ok()?;
    Some(id)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn proof_is_bound_to_one_hello_and_consumed_only_once() {
        let mut hello = Msg::hello_with_server_key("Ana", "", "", 9, "0.3.5", "");
        let tag = mac(&[b'a'; 64], &hello);
        assert_eq!(tag.map(|b| format!("{b:02x}")).concat(), "eee8bb9d77607d7b2b49e2cfa92bd9ab95793ccee89fe91ebb351cfa7b59c004");
        hello.extend_from_slice(b"DC1aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
        hello.extend_from_slice(&tag);
        let dir = std::env::temp_dir().join(format!("vimp-discord-{}", std::process::id()));
        fs::create_dir_all(&dir).unwrap();
        let path = dir.join("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa.ticket");
        let issue = |id: &str| fs::write(&path, format!("301 {id} {}", "a".repeat(64))).unwrap();
        issue("owner");
        assert_eq!(redeem(&dir, &hello, 1), None);
        fs::write(&path, format!("302 123456789012345678 {}", "a".repeat(64))).unwrap();
        assert_eq!(redeem(&dir, &hello, 0), None);
        issue("123456789012345678");
        assert_eq!(redeem(&dir, &hello, 301), None);
        let mut tampered = hello.clone();
        tampered[6] ^= 1;
        assert_eq!(redeem(&dir, &tampered, 1), None);
        assert_eq!(redeem(&dir, &hello, 0), Some(123456789012345678));
        assert_eq!(redeem(&dir, &hello, 1), None);
        fs::remove_dir(dir).unwrap();
    }
}
