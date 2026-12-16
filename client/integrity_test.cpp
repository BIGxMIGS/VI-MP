// integrity_test: integrity.h (the report of the game's program files), no game.
#ifdef _WIN32
#include <windows.h>  // first, as in vimp.cpp
#endif

#include "integrity.h"

#include <cstdio>

static int g_fail = 0;
static void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++g_fail;
}

int main() {
    using namespace integrity;
    {
        // SHA-256 in pieces is SHA-256 of the whole (filecache.h), across the block boundaries.
        std::string data;
        for (int i = 0; i < 1000; ++i) data.push_back(static_cast<char>(i * 7));
        bool same = true;
        for (size_t len : {size_t(0), size_t(1), size_t(55), size_t(56), size_t(63), size_t(64), size_t(65), size_t(119), size_t(120), size_t(1000)}) {
            for (size_t piece : {size_t(1), size_t(7), size_t(64), size_t(300)}) {
                Sha256 s;
                for (size_t at = 0; at < len; at += piece)
                    s.update(reinterpret_cast<const uint8_t*>(data.data()) + at, std::min(piece, len - at));
                same = same && s.finish() == filecache::sha256(data.data(), len);
            }
        }
        check(same, "SHA-256 in pieces is that of the whole");
        Sha256 abc;
        abc.update(reinterpret_cast<const uint8_t*>("abc"), 3);
        check(filecache::hex(abc.finish()) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "SHA-256 of abc");
    }
    {
        const std::string mods = normDir("C:\\Vodka\\vodka-win64\\Mods"), game = normDir("C:/Vodka/vodka-win64/"), win = normDir("C:\\WINDOWS");
        check(mods == "c:\\vodka\\vodka-win64\\mods\\" && game == "c:\\vodka\\vodka-win64\\", "folders are normalised");
        auto place = [&](const char* p) { return placeOf(normPath(p), mods, game, win); };
        check(place("C:\\Vodka\\vodka-win64\\mods\\vimp.asi") == kPlaceMods, "a module of mods");
        check(place("C:\\Vodka\\vodka-win64\\mods\\more\\x.dll") == kPlaceMods, "and of a folder in mods");
        check(place("C:\\Vodka\\vodka-win64\\xinput1_4.dll") == kPlaceGame, "the loader, beside the game's exe");
        check(place("C:\\Windows\\System32\\xinput1_4.dll") == 0, "Windows' own is not reported");
        check(place("C:\\Windows\\WinSxS\\x\\comctl32.dll") == 0, "anywhere under Windows");
        check(place("C:\\WindowsApps\\x.dll") == kPlaceOther, "a folder that only starts like Windows is not Windows");
        check(place("C:\\Vodka\\vodka-win64\\bin\\x.dll") == kPlaceOther, "a folder under the game's is not the game's");
        check(place("D:\\cheats\\inject.dll") == kPlaceOther, "elsewhere");
        check(placeOf("d:\\x.dll", "", "", "") == kPlaceOther, "no folders known: elsewhere");
        check(program("trainer.asi") && program("a.dll") && program("x.exe") && !program("vimp.ini") && !program("vimp.log") && !program(".dll"),
              "programs by their ending");
        check(baseName("c:\\a\\b.dll") == "b.dll" && baseName("b.dll") == "b.dll", "the name without its folder");
    }
    {
        File a;
        a.place = kPlaceMods;
        a.flags = kLoaded;
        a.sha.fill(7);
        a.name = "vimp.asi";
        File b;
        b.place = kPlaceOther;
        b.flags = kLoaded | kSigned;
        b.sha.fill(9);
        b.name = "overlay64.dll";
        std::vector<File> files{b, a, a};
        tidy(files);
        check(files.size() == 2 && files[0].name == "vimp.asi", "sorted, without doubles");
        std::vector<uint8_t> v = encode(files);
        // As the server reads it (proto/src/blob.rs, integrity_round_trip).
        check(v.size() == 3 + (35 + 8) + (35 + 13), "the size");
        check(v[0] == 1 && v[1] == 2 && v[2] == 0, "format 1, two files");
        check(v[3] == kPlaceMods && v[4] == kLoaded && v[5] == 7 && v[36] == 7 && v[37] == 8 && v[38] == 'v', "the first file's layout");
        check(v[46] == kPlaceOther && v[47] == (kLoaded | kSigned), "the second file follows");
        File longName = a;
        longName.name = std::string(62, 'a') + "\xC3\xA9\xC3\xA9";  // 66 bytes: cut before the second accent, not inside it
        std::vector<uint8_t> l = encode({longName});
        check(l[37] == 64 && l.size() == 3 + 35 + 64, "a long name is cut at a character");
        longName.name = std::string(63, 'a') + "\xC3\xA9";
        l = encode({longName});
        check(l[37] == 63, "not inside a character");
        std::vector<File> many(600, a);
        for (size_t i = 0; i < many.size(); ++i) many[i].name = "f" + std::to_string(i) + ".dll";
        tidy(many);
        std::vector<uint8_t> m = encode(many);
        check(many.size() == kMaxFiles && m[1] == 0 && m[2] == 2, "at most 512 files");
    }
    std::printf(g_fail ? "%d FAILED\n" : "all ok\n", g_fail);
    return g_fail ? 1 : 0;
}
