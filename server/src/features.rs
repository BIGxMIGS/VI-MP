//! The optional parts of VI:MP a server turns on by running a resource (the server decides).
//!
//! Chat, the player list, name tags, player blips and voice chat are run by the client itself (native, in C++),
//! but only while the server runs a resource of that name, or one whose fxmanifest says `provide '<name>'`:
//!
//! | resource      | what every player gets                          |
//! |---------------|-------------------------------------------------|
//! | `chat`        | the text chat (and the server relays chat lines) |
//! | `playerlist`  | the player list                                 |
//! | `playernames` | name tags over the other players                |
//! | `playerblips` | a blip on every other player                    |
//! | `voice`       | voice chat (the server relays voice frames)     |
//!
//! Voice is also on while a pma-voice style resource runs: `pma-voice`, or one that provides `mumble-voip`,
//! `tokovoip` or `toko-voip` (pma-voice itself does), since those drive VI:MP's voice through its natives.
//!
//! The server tells the clients in the replicated convar [`CONVAR`]: the names with commas, or `none`. It is
//! sent to a player when they join and to everyone when a resource starts or stops. A server without a
//! server.cfg (no resources at all) says nothing, and everything stays on, as before resources decided.

pub const CONVAR: &str = "vimp_features";
pub const NAMES: [&str; 5] = ["chat", "playerlist", "playernames", "playerblips", "voice"];
/// Other names that turn voice on: pma-voice style resources run on VI:MP's voice.
pub const VOICE_ALIASES: [&str; 4] = ["pma-voice", "mumble-voip", "tokovoip", "toko-voip"];

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Features {
    pub chat: bool,
    pub playerlist: bool,
    pub playernames: bool,
    pub playerblips: bool,
    pub voice: bool,
}

impl Features {
    pub const ALL: Features = Features { chat: true, playerlist: true, playernames: true, playerblips: true, voice: true };
    pub const NONE: Features =
        Features { chat: false, playerlist: false, playernames: false, playerblips: false, voice: false };

    /// From the names of the started resources and what they `provide`.
    pub fn from_names<'a>(names: impl IntoIterator<Item = &'a str>) -> Features {
        let mut f = Features::NONE;
        for n in names {
            match n {
                "chat" => f.chat = true,
                "playerlist" => f.playerlist = true,
                "playernames" => f.playernames = true,
                "playerblips" => f.playerblips = true,
                "voice" => f.voice = true,
                n if VOICE_ALIASES.contains(&n) => f.voice = true,
                _ => {}
            }
        }
        f
    }

    fn flags(&self) -> [bool; 5] {
        [self.chat, self.playerlist, self.playernames, self.playerblips, self.voice]
    }

    /// The value of [`CONVAR`]: `chat,playerlist`, or `none`.
    pub fn convar(&self) -> String {
        let on: Vec<&str> = NAMES.iter().zip(self.flags()).filter(|(_, on)| *on).map(|(n, _)| *n).collect();
        if on.is_empty() { "none".into() } else { on.join(",") }
    }
}

impl Default for Features {
    fn default() -> Self {
        Features::ALL
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn features_come_from_resource_names() {
        let f = Features::from_names(["oxmysql", "chat", "my-blips", "playerblips"]);
        assert_eq!(f, Features { chat: true, playerlist: false, playernames: false, playerblips: true, voice: false });
        assert_eq!(f.convar(), "chat,playerblips");
        assert_eq!(Features::from_names(["hello"]).convar(), "none");
        assert_eq!(Features::ALL.convar(), "chat,playerlist,playernames,playerblips,voice");
        assert_eq!(Features::from_names(["voice"]).convar(), "voice");
        // pma-voice runs on VI:MP's voice: its name, or what it provides, turns voice on.
        assert!(Features::from_names(["pma-voice"]).voice);
        assert!(Features::from_names(["mumble-voip"]).voice);
        assert!(!Features::from_names(["pma-test"]).voice);
    }
}
