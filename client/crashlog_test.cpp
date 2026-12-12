// crashlog_test: the hang watch, exception names and the previous session's excerpt (crashlog.h), no game.
#include "crashlog.h"

#include <cstdio>
#include <cstring>
#include <string>

static int g_failed = 0, g_checks = 0;
static void check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) {
        ++g_failed;
        std::printf("FAILED: %s\n", what);
    }
}

using W = crashlog::Watch;

static void watchTests() {
    W w;  // hang_log_ms 5000, a STILL every 15 s
    check(w.check(1000, 0) == W::NONE, "no pass yet: nothing said");
    check(w.check(4000, 1000) == W::NONE, "3 s since the pass: not stuck");
    check(w.check(5999, 1000) == W::NONE, "4.999 s: not stuck");
    check(w.check(6000, 1000) == W::STUCK, "5 s: stuck, said once");
    check(w.standing(6000) == 5000, "it has stood 5 s");
    check(w.check(6250, 1000) == W::NONE, "still stuck: not said again at once");
    check(w.check(20999, 1000) == W::NONE, "under 15 s later: nothing");
    check(w.check(21000, 1000) == W::STILL, "15 s later: still");
    check(w.check(21250, 1000) == W::NONE, "and then quiet again");
    check(w.check(22000, 21900) == W::OVER, "a pass ran: over");
    check(w.lasted == 20900, "it stood 20.9 s");
    check(!w.stuck && w.standing(22000) == 0, "not stuck after it is over");
    check(w.check(22100, 22050) == W::NONE, "passes running: nothing");
    check(w.check(30000, 24000) == W::STUCK, "stuck again later: said again");

    W off;
    off.hangMs = 0;
    check(off.check(100000, 1000) == W::NONE, "hang_log_ms=0: never");

    W back;  // the clock behind the beat (a beat set after now was read) is not a hang
    check(back.check(1000, 2000) == W::NONE, "a beat newer than now: nothing");
}

static void nameTests() {
    check(std::strcmp(crashlog::codeName(0xC0000005u), "EXCEPTION_ACCESS_VIOLATION") == 0, "access violation by name");
    check(std::strcmp(crashlog::codeName(0xC00000FDu), "EXCEPTION_STACK_OVERFLOW") == 0, "stack overflow by name");
    check(crashlog::codeName(0x12345678u) == nullptr, "an unknown code: no name");
    check(std::strcmp(crashlog::accessName(0), "reading") == 0 && std::strcmp(crashlog::accessName(1), "writing") == 0 &&
              std::strcmp(crashlog::accessName(8), "running code at") == 0,
          "what an access violation tried");
}

static void excerptTests() {
    std::string log = "line one\nline two\nline three\n";
    check(crashlog::previousExcerpt(log, 1000) == log, "a short log: all of it");
    check(crashlog::previousExcerpt(log, 11) == "line three\n", "the end, cut at a whole line");
    check(crashlog::previousExcerpt(log, 15) == "line three\n", "a cut line is dropped");
    check(crashlog::previousExcerpt(log, 20) == "line two\nline three\n", "a cut right after a newline keeps that line");
    check(crashlog::previousExcerpt("a\nunfinished", 100) == "a\nunfinished\n", "an unfinished last line gets its newline");
    check(crashlog::previousExcerpt("", 100).empty(), "an empty log: nothing");
    check(crashlog::previousExcerpt("averyveryverylongline", 5).empty(), "one line longer than the limit: nothing");
    check(crashlog::previousExcerpt(log, 0).empty(), "a limit of 0: nothing");

    check(crashlog::lastLine("a\nb\nlast one\n") == "last one", "the last line");
    check(crashlog::lastLine("a\r\nlast\r\n\n") == "last", "the last line without its line ends");
    check(crashlog::lastLine("only") == "only", "a log of one line");
    check(crashlog::lastLine("").empty() && crashlog::lastLine("\n\n").empty(), "no line: empty");
}

int main() {
    watchTests();
    nameTests();
    excerptTests();
    std::printf("crashlog_test: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
