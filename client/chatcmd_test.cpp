// chatcmd_test: chatcmd.h (the chat's commands: words, coordinates, clock times, players, the server's list,
// where a line goes, Tab), no game.
#include "chatcmd.h"

#include <cstdio>

static int g_fail = 0;
static void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++g_fail;
}

int main() {
    using namespace chatcmd;
    check(word("/Tp 3") == "tp" && word("/help") == "help" && word("hello") == "" && word("/") == "", "the command word");
    check(rest("/me waves  hi") == "waves  hi" && rest("/help") == "" && rest("/x   ") == "", "what follows it");
    {
        std::vector<std::string> a = args("/tp 120.5, -340 21");
        float p[3];
        check(a.size() == 3 && coords(a, p) && p[0] == 120.5f && p[1] == -340.0f && p[2] == 21.0f, "coordinates, commas or not");
        check(!coords(args("/tp 1 2"), p) && !coords(args("/tp 1 2 z"), p), "not coordinates");
    }
    {
        int h = -1, m = -1;
        check(clock("14", h, m) && h == 14 && m == 0, "an hour");
        check(clock("7:05", h, m) && h == 7 && m == 5, "an hour and minutes");
        check(clock("Night", h, m) && h == 0 && clock("atardecer", h, m) && h == 19, "named times");
        check(!clock("24", h, m) && !clock("12:60", h, m) && !clock("x", h, m) && !clock("", h, m), "not a time");
    }
    {
        std::map<uint16_t, std::string> p;
        p[1] = "Ana";
        p[3] = "Anabel";
        p[7] = "Lucía";
        p[12] = "Mateo";
        check(player("7", p) == 7 && player("8", p) == -1, "by id");
        check(player("ana", p) == 1, "a whole name wins over a longer one");
        check(player("anab", p) == 3 && player("luc", p) == 7, "the start of a name");
        check(player("teo", p) == 12, "a part of a name");
        check(player("a", p) == -2, "more than one fits");
        check(player("zz", p) == -1, "nobody");
    }
    {
        ServerChat none = serverChat(R"({"resources":[],"server":"VI:MP 0.2.8","version":0})");
        check(!none.listed, "an older server lists nothing");
        ServerChat s = serverChat(R"({"server":"VI:MP 0.2.9","version":0,"vimpChat":{"commands":["passive","pvp","team","kick","Car"],"tp":true}})");
        check(s.listed && s.commands.size() == 5 && s.commands[4] == "car" && s.tp, "the server's commands and /tp");
        ServerChat no = serverChat(R"({"vimpChat":{"commands":[],"tp":false}})");
        check(no.listed && no.commands.empty() && !no.tp, "none, and no /tp");

        check(route("help", none) == RUN_HERE && route("tp", none) == RUN_HERE, "ours run here");
        check(route("passive", none) == TO_SERVER && route("whatever", none) == TO_SERVER, "an older server gets the rest, as before");
        check(route("me", s) == TO_SERVER, "/me goes out as a line");
        check(route("passive", s) == TO_SERVER && route("car", s) == TO_SERVER, "the server's go to it");
        check(route("nope", s) == UNKNOWN, "a server that lists its commands: an unknown one stays here");
        ServerChat own = s;
        own.commands.push_back("tp");
        check(route("tp", own) == TO_SERVER, "a server command with our name wins");

        std::vector<Match> m = matches("p", s, false);
        bool players = false, passive = false, pvp = false;
        for (auto& x : m) {
            players = players || (x.name == "players" && !x.server);
            passive = passive || (x.name == "passive" && x.server);
            pvp = pvp || x.name == "pvp";
        }
        check(players && passive && pvp && m.size() == 5, "the commands that start with p: ours and the server's");
        check(matches("car", s, false).size() == 1 && matches("car", s, false)[0].server, "the server's /car, not our test one");
        check(matches("cle", none, false).size() == 1 && matches("cle", none, true).size() == 2, "test commands only when asked");
        check(complete("/pl", matches("pl", s, false)) == "/players ", "Tab: the one that fits");
        check(complete("/p", matches("p", s, false)) == "/p", "Tab: nothing in common past what is typed");
        check(complete("/pa", matches("pa", s, false)) == "/passive ", "Tab: passive");
        std::vector<Match> two = {{"banlist", "", "", true}, {"ban", "", "", true}};
        check(complete("/b", two) == "/ban", "Tab: the start they share");
        check(complete("/tp 3", matches("tp", s, false)) == "/tp 3", "Tab after the command does nothing");
    }
    check(meAction("/me waves") == "waves" && meAction("/ME  sits") == "sits" && meAction("/me") == "" &&
              meAction("/meet") == "" && meAction("hello") == "",
          "/me lines");
    std::printf(g_fail ? "%d FAILED\n" : "all passed\n", g_fail);
    return g_fail ? 1 : 0;
}
