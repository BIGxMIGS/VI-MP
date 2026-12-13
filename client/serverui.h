// serverui.h: the parts of VI:MP's own interface a server turns off for its players.
//
// A server with an interface of its own (a chat page, its own name tags, a HUD) does not want VI:MP's drawn
// beside it. Replicated convars in its server.cfg say which parts go, for every player while connected,
// whatever their vimp.ini says (a player can still turn off more, never bring one back):
//
//   setr vimp_builtin_ui off     all of the parts below
//   setr vimp_ui_tags off        name tags over the other players
//   setr vimp_ui_players off     the player list (F3)
//   setr vimp_ui_notices off     notices, top left
//   setr vimp_ui_chat off        the text chat: no lines, its key does nothing, no client commands
//   setr vimp_ui_voice off       the voice chip ("PUSH N TO TALK", who talks); the voice itself stays
//   setr vimp_ui_badge off       the connection badge, bottom left
//   setr vimp_ui_drops off       the tag over a weapon on the ground (picking it up stays; a resource can draw
//                                its own from the server's weaponDropped / weaponPickedUp / weaponDropGone)
//
// A part's own convar wins over vimp_builtin_ui: `setr vimp_builtin_ui off` with `setr vimp_ui_badge on`
// keeps only the badge. The join screen, the connection-lost box and the settings menu are never turned off:
// a player has to see that the game is loading, that the link dropped, and reach their settings.
//
// No game here: serverui_test.cpp runs it.
#pragma once

#include <cctype>
#include <string>

namespace serverui {

enum Part { kTags, kPlayers, kNotices, kChat, kVoice, kBadge, kDrops, kParts };

inline const char* convarOf(int part) {
    static const char* const names[kParts] = {"vimp_ui_tags", "vimp_ui_players", "vimp_ui_notices",
                                              "vimp_ui_chat", "vimp_ui_voice",   "vimp_ui_badge",
                                              "vimp_ui_drops"};
    return part >= 0 && part < kParts ? names[part] : "";
}
inline const char* labelOf(int part) {
    static const char* const names[kParts] = {"name tags", "player list", "notices", "chat", "voice chip", "badge",
                                              "weapon tags"};
    return part >= 0 && part < kParts ? names[part] : "";
}
constexpr const char* kAllConvar = "vimp_builtin_ui";

// What a convar's text says: 1 on, 0 off, -1 nothing (not set, or a word we do not know: as if not set).
inline int says(const std::string& text) {
    std::string v;
    for (char c : text)
        if (!std::isspace(static_cast<unsigned char>(c))) v += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (v == "off" || v == "0" || v == "false" || v == "no") return 0;
    if (v == "on" || v == "1" || v == "true" || v == "yes") return 1;
    return -1;
}

struct Off {
    bool part[kParts] = {};
    bool any() const {
        for (bool p : part)
            if (p) return true;
        return false;
    }
    bool operator==(const Off& o) const {
        for (int i = 0; i < kParts; ++i)
            if (part[i] != o.part[i]) return false;
        return true;
    }
    bool operator!=(const Off& o) const { return !(*this == o); }
    // "name tags, chat", for the log.
    std::string list() const {
        std::string s;
        for (int i = 0; i < kParts; ++i)
            if (part[i]) s += (s.empty() ? "" : ", ") + std::string(labelOf(i));
        return s;
    }
};

// convar(name) gives the server's replicated value, empty when it set none.
template <typename Convar>
Off read(Convar&& convar) {
    Off o;
    int all = says(convar(kAllConvar));
    for (int i = 0; i < kParts; ++i) {
        int own = says(convar(convarOf(i)));
        o.part[i] = own >= 0 ? own == 0 : all == 0;
    }
    return o;
}

}  // namespace serverui
