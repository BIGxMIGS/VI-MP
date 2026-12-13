// filecache_test: filecache.h (the resource cache: SHA-256, where a file goes, reading back only a right file).
// No game, no server. The hashes are FIPS 180-4's examples; the launcher's (cli/src/rescache.rs) use the same layout.
#include "filecache.h"

#include <cstdio>
#include <cstdlib>

static int g_fail = 0;
static void check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        ++g_fail;
    }
}

int main() {
    using namespace filecache;
    namespace fs = std::filesystem;
    check(hex(sha256("")) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", "sha256 of nothing");
    check(hex(sha256("abc")) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "sha256 of abc");
    check(hex(sha256("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq")) ==
              "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1",
          "sha256 of 56 bytes (two padding blocks)");
    check(hex(sha256(std::string(1000000, 'a'))) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0",
          "sha256 of a million a");

    fs::path dir = fs::temp_directory_path() / "vimp-filecache-test";
    std::error_code ec;
    fs::remove_all(dir, ec);
    const std::string body = "print('hi')";
    Hash h = sha256(body);
    check(pathOf(dir, h) == dir / hex(h).substr(0, 2) / hex(h), "layout: two hex digits, then the hash");
    std::string out;
    check(!read(dir, h, body.size(), out), "nothing cached yet");
    check(write(dir, body), "written");
    check(read(dir, h, body.size(), out) && out == body, "read back");
    check(write(dir, body), "written again (already there)");
    // A file whose bytes changed is not taken, and is removed.
    {
        std::ofstream f(pathOf(dir, h), std::ios::binary | std::ios::trunc);
        f << "print('ho')";
    }
    out.clear();
    check(!read(dir, h, body.size(), out) && out.empty(), "a changed file is not taken");
    check(!fs::exists(pathOf(dir, h)), "and is removed");
    // A file of another size: the same.
    write(dir, body);
    check(!read(dir, h, body.size() + 1, out), "wrong size not taken");
    check(!read("", h, body.size(), out) && !write("", body), "no cache folder: nothing");
    fs::remove_all(dir, ec);
    if (g_fail) return 1;
    std::printf("filecache_test: ok\n");
    return 0;
}
