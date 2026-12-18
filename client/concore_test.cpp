// concore_test: concore.h (the F8 console's lines, words, on/off values, Tab and resmon's text), no game.
#include "concore.h"

#include <cstdio>
#include <thread>

static int g_fail = 0;
static void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++g_fail;
}

int main() {
    using namespace concore;
    check(levelOf("script error: [x] boom") == ERR && levelOf("download FAILED") == ERR, "errors by their words");
    check(levelOf("phone: cannot keep the key") == WARN && levelOf("Access denied for command x.") == WARN, "warnings");
    check(levelOf("scripts: started chat (1 scripts)") == INFO, "the rest is plain");
    {
        Log log(3);
        check(log.last() == 0 && log.since(0).empty() && log.first() == 1, "an empty log");
        for (const char* s : {"a", "b", "c", "d"}) log.push(s);
        auto t = log.since(0);
        check(log.size() == 3 && t.size() == 3 && t.front().text == "b" && t.back().text == "d", "keeps the newest");
        check(log.last() == 4 && t.back().seq == 4, "line numbers go on");
        auto s = log.since(3);
        check(s.size() == 1 && s[0].text == "d" && log.since(4).empty() && log.first() == 2, "only what is new");
        check(t.back().at > 0 && !t.back().own, "each line has its time");
        log.clear();
        check(log.size() == 0 && log.last() == 4 && log.first() == 5, "cleared, numbers kept");
    }
    {
        Log log(100000);
        std::thread a([&] { for (int i = 0; i < 20000; ++i) log.push("a"); });
        std::thread b([&] { for (int i = 0; i < 20000; ++i) log.push("b"); });
        for (int i = 0; i < 1000; ++i) log.since(log.last() > 30 ? log.last() - 30 : 0);
        a.join();
        b.join();
        check(log.size() == 40000 && log.last() == 40000, "several threads at once");
    }
    check(saidLevel("error: boom") == ERR && saidLevel("[ERROR] no money") == ERR && saidLevel("Error") == ERR, "a script's errors");
    check(saidLevel("warning: slow") == WARN && saidLevel("[Warn] slow") == WARN, "a script's warnings");
    check(saidLevel("no error here") == INFO && saidLevel("errors: 0") == INFO && saidLevel("") == INFO, "a script's plain lines");
    check(saidLevel("^1no money^7") == ERR && saidLevel("^3slow") == WARN && saidLevel("^2error: x") == ERR && saidLevel("^5hello") == INFO,
          "a script's colour codes");
    check(withoutColours("^1no^7 money ^x 2^") == "no money ^x 2^", "colour codes out");
    check(levelOf("nui: [hud] unhandled rejection: x") == ERR && levelOf("nui: [hud] Uncaught x") == ERR, "a page's uncaught errors");
    {
        auto one = [](uint32_t) { return 1.0f; };
        auto said = [&](const std::string& s, float first, float rest) {
            std::string out;
            for (const TextRow& r : wrap(s, first, rest, one)) out += (out.empty() ? "" : "|") + r.text + (r.more ? "+" : "");
            return out;
        };
        check(said("one two three", 20, 20) == "one two three", "a line that fits");
        check(said("one two three", 8, 8) == "one two|three", "cut between words");
        check(said("one two three four", 13, 5) == "one two three|four", "the rows after the first are narrower");
        check(said("abcdefghij", 4, 3) == "abcd|efg|hij", "a long word cut anywhere");
        check(said("ab\xc3\xa9\xc3\xa9z", 3, 3) == "ab\xc3\xa9|\xc3\xa9z", "letters kept whole");
        check(said("boom\n  at a\n  at b", 20, 20) == "boom|  at a+|  at b+", "a stack, a row each");
        check(said("a\n\nb", 9, 9) == "a|+|b+" && said("", 9, 9) == "", "empty rows");
        std::string all;
        for (const TextRow& r : wrap(std::string(3000, 'x') + "y", 7, 5, one)) all += r.text;
        check(all == std::string(3000, 'x') + "y", "nothing is lost");
    }
    {
        const Filter f = filterOf("  ERRORS  Shop pay ");
        check(f.level == ERR && f.text == "shop pay" && f.on(), "filter errors shop pay");
        check(filterOf("warnings").level == WARN && filterOf("shop errors").level == INFO && filterOf("shop errors").text == "shop errors", "filter words");
        check(!filterOf("  ").on(), "filter alone: every line");
    }
    {
        auto one = [](uint32_t) { return 1.0f; };
        auto texts = [](View& v, size_t n) {
            std::string out;
            for (const View::Shown& s : v.shown(n)) out += (out.empty() ? "" : "|") + s.entry->rows[s.row].text;
            return out;
        };
        Log log(6);
        View v;
        v.layout(5, 5, one);
        v.sync(log);
        check(texts(v, 3).empty(), "nothing to show");
        for (const char* s : {"a", "bb bb bb", "c", "d"}) log.push(s, INFO);
        v.sync(log);
        check(texts(v, 3) == "bb|c|d" && texts(v, 9) == "a|bb bb|bb|c|d", "the newest rows");
        v.scroll(1);
        check(texts(v, 3) == "bb bb|bb|c" && v.scrolled() == 1, "scrolled back a row");
        log.push("e", INFO);
        v.sync(log);
        check(texts(v, 3) == "bb bb|bb|c" && v.scrolled() == 2, "what is read stays in place");
        v.scroll(50);
        check(texts(v, 3) == "a|bb bb|bb" && v.scrolled() == 3, "stops at the start");
        v.toEnd();
        v.pick(1, 2);
        check(v.pickedText() == "e" && v.scrolled() == 0, "picks the newest first");
        v.pick(3, 2);
        check(v.pickedText() == "bb bb bb" && texts(v, 2) == "bb bb|bb", "and goes to it");
        v.pick(5, 2);
        check(v.pickedText() == "a", "stays on the oldest");
        v.pick(-9, 2);
        check(v.picked() == 0, "past the newest: none");
        v.toEnd();
        log.push("shop money", ERR);
        log.push("shop slow", WARN);
        v.sync(log);
        v.filter(filterOf("shop"));
        check(texts(v, 9) == "shop|money|shop|slow" && v.found() == 2, "only the lines with the word");
        v.filter(filterOf("errors shop"));
        check(v.found() == 1, "only its errors");
        v.filter(filterOf("warnings"));
        check(v.found() == 2, "warnings are with the errors");
        log.push("help", REPLY, true);
        log.push("plain", INFO);
        v.sync(log);
        check(v.found() == 3 && texts(v, 1) == "help", "an answer asked for since is shown");
        v.filter({});
        check(v.found() == 6, "every line again");
        log.clear();
        v.sync(log);
        check(v.found() == 0 && texts(v, 3).empty(), "cleared");
        log.push("^1x^7\r\n\ty\n", INFO);
        v.sync(log);
        check(texts(v, 9) == "x|    |y" || texts(v, 9) == "x|    y", "codes, tabs and line ends");
    }
    auto w = words("  set   tag_range  80 ");
    check(w.size() == 3 && w[0] == "set" && w[2] == "80", "words");
    check(rest("say  hola a  todos") == "hola a  todos" && rest("help") == "" && rest("  x y") == "y", "what follows");
    check(onOff("1") == 1 && onOff("On") == 1 && onOff("off") == 0 && onOff("NO") == 0 && onOff("2") == -1, "on and off");
    {
        std::vector<std::string> all = {"debug", "debug", "clear", "clearworld", "cmdlist", "resmon"};
        auto m = matches("CL", all);
        check(m.size() == 2 && m[0] == "clear" && m[1] == "clearworld", "what fits, sorted");
        check(matches("de", all).size() == 1, "each once");
        check(shared(m) == "clear" && shared({"cmdlist", "clear"}) == "c" && shared({}).empty(), "the start they share");
    }
    check(find("resmon") && find("ents")->kind == TEST && !find("nothing"), "the console's commands");
    {
        std::vector<Row> r = {{"b", 0.1f, 0, 1}, {"a", 0.1f, 0, 1}, {"c", 2.0f, 0, 1}};
        sortRows(r);
        check(r[0].name == "c" && r[1].name == "a" && r[2].name == "b", "busiest first, then by name");
    }
    {
        // As server/proto's resmon_round_trip_and_layout builds it: chat 0.5 / 0.25 / 312, x 0 / 0 / 90.
        std::vector<uint8_t> b = {0, 2, 0, 4, 0, 'c', 'h', 'a', 't'};
        auto put = [&](const void* p) { const uint8_t* q = static_cast<const uint8_t*>(p); b.insert(b.end(), q, q + 4); };
        float half = 0.5f, quarter = 0.25f, zero = 0;
        uint32_t kb1 = 312, kb2 = 90;
        put(&half); put(&quarter); put(&kb1);
        b.insert(b.end(), {1, 0, 'x'});
        put(&zero); put(&zero); put(&kb2);
        uint8_t st = 9;
        std::vector<Row> rows;
        check(readResmon(b.data(), b.size(), st, rows) && st == 0 && rows.size() == 2 && rows[0].name == "chat" &&
                  rows[0].ms == 0.5f && rows[0].peakMs == 0.25f && rows[0].kb == 312 && rows[1].name == "x" && rows[1].kb == 90,
              "a resmon answer");
        check(!readResmon(b.data(), b.size() - 1, st, rows), "cut short");
        b.push_back(0);
        check(!readResmon(b.data(), b.size(), st, rows), "bytes left over");
        const uint8_t denied[] = {1, 0, 0};
        check(readResmon(denied, 3, st, rows) && st == 1 && rows.empty(), "denied, no rows");
    }
    check(memText(312) == "312 KiB" && memText(1536) == "1.5 MiB", "memory");
    check(msText(0) == "0 ms" && msText(0.004f) == "<0.01 ms" && msText(1.234f) == "1.23 ms", "times");
    std::printf(g_fail ? "%d FAILED\n" : "all passed\n", g_fail);
    return g_fail ? 1 : 0;
}
