// vimp_stream.dll: a server's streamed files (the stream/ folders of its resources) given to the game as if they were
// in its own archives, as FiveM's stream/ does. The launcher downloads them before the game starts and says where they
// are (VIMP_STREAM_DIR, cli/src/streamcache.rs); new models (.ztyp) are only read while the game starts, so this is a
// DLL of the game layer's mods folder (larp and its forks load those before the game's first file), not part of
// vimp.asi, which ViceHook loads later.
//
// The work is VISE's vise-vfs Layer 2 (third_party/vise_vfs, MIT, letilav0/VISE): an inline hook on
// strPackfileManager::RegisterStreamingFile of game build 1.0.2.1, checked byte for byte before it is written. Any
// other build, or no VIMP_STREAM_DIR, and nothing is hooked. Files found before the hook binds go in at the next
// mount; what loads later is bound from vimp.asi's script fiber, which calls vimp_stream_sync every frame.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>

#include "stream_hook.hpp"
#include "stream_index.hpp"

namespace {

vise_vfs::StreamIndex* g_index = nullptr;
vise_vfs::StreamHook* g_hook = nullptr;
std::atomic<int> g_state{0};  // 0 nothing to do, 1 waiting for the game, 2 hooked, -1 failed
std::atomic<uint64_t> g_frames{0};
std::mutex g_logLock;
std::wstring g_logPath;
char g_last[512] = {};

void logLine(const std::string& s) {
    std::lock_guard<std::mutex> l(g_logLock);
    snprintf(g_last, sizeof g_last, "%s", s.c_str());
    if (g_logPath.empty()) return;
    FILE* f = _wfopen(g_logPath.c_str(), L"a");
    if (!f) return;
    SYSTEMTIME t;
    GetLocalTime(&t);
    fprintf(f, "%02d:%02d:%02d.%03d %s\n", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, s.c_str());
    fclose(f);
}

void onEvent(vise_vfs::StreamEventKind kind, const char* name, const char* detail, void*) noexcept {
    // Bound is one line a file: only the first few, the rest go in the summary.
    static std::atomic<int> bound{0};
    if (kind == vise_vfs::StreamEventKind::Bound && bound.fetch_add(1) >= 20) return;
    try {
        logLine(std::string("stream: ") + vise_vfs::stream_event_kind_name(kind) + " " + (name ? name : "") +
                (detail && *detail ? std::string(": ") + detail : std::string()));
    } catch (...) {
    }
}

std::wstring envW(const wchar_t* name) {
    wchar_t buf[1024];
    DWORD n = GetEnvironmentVariableW(name, buf, 1024);
    return n && n < 1024 ? std::wstring(buf, n) : std::wstring();
}

void watcher() {
    // Polls for the game's RawStreamer from load on: the hook must be in before the game reads its archetypes.
    const auto t0 = std::chrono::steady_clock::now();
    while (g_state.load() == 1) {
        std::string detail;
        auto r = g_hook->install(g_index, &onEvent, nullptr, &detail);
        using R = vise_vfs::StreamHookInstallResult;
        if (r == R::Installed || r == R::AlreadyInstalled) {
            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
            logLine("stream: hooked " + std::to_string(ms) + " ms after load: " + detail);
            g_state = 2;
            return;
        }
        if (r == R::PrologueMismatch || r == R::TrampolineAllocFailed || r == R::ProtectFailed || r == R::UnsupportedPlatform ||
            r == R::GameImageNotFound) {
            if (r != R::GameImageNotFound || std::chrono::steady_clock::now() - t0 > std::chrono::seconds(30)) {
                logLine(std::string("stream: off (") + vise_vfs::stream_hook_result_name(r) + "): " + detail +
                        "; the server's own models will be missing");
                g_state = -1;
                return;
            }
        }
        if (std::chrono::steady_clock::now() - t0 > std::chrono::minutes(10)) {
            logLine("stream: the game's streamer never came up in 10 minutes: off");
            g_state = -1;
            return;
        }
        Sleep(1);
    }
}

void start() {
    const std::wstring dir = envW(L"VIMP_STREAM_DIR");
    if (dir.empty()) return;
    const std::filesystem::path root(dir);
    std::error_code ec;
    // ...\cache\stream\servers\<server>\<revision>: the log goes beside `servers`.
    g_logPath = (root.parent_path().parent_path().parent_path() / L"vimp_stream.log").wstring();
    if (!std::filesystem::is_directory(root, ec)) {
        logLine("stream: VIMP_STREAM_DIR is not a folder");
        return;
    }
    g_index = new vise_vfs::StreamIndex();
    g_hook = new vise_vfs::StreamHook();
    const auto st = g_index->scan(root);
    logLine("stream: " + std::to_string(st.file_count) + " files (" + std::to_string(st.total_bytes / 1024) + " KB) in " +
            root.string() + (st.skipped_long_paths ? ", " + std::to_string(st.skipped_long_paths) + " with too long a path left out" : "") +
            (st.skipped_symlinks ? ", " + std::to_string(st.skipped_symlinks) + " links left out" : ""));
    if (!st.file_count) return;
    g_hook->register_addons_at_next_mount();
    g_state = 1;
    std::thread(watcher).detach();
}

}  // namespace

// From vimp.asi's script fiber, every frame. 0 nothing to do, 1 waiting for the game, 2 hooked, -1 off.
extern "C" __declspec(dllexport) int vimp_stream_sync() {
    const int s = g_state.load();
    if (s != 2) return s;
    const uint64_t f = g_frames.fetch_add(1) + 1;
    if (f == 1 || f % 60 == 0) {
        const auto c = g_index->state_counts();
        if (c.pending > 0 || c.bound_to_raw > 0) {
            const auto r = g_hook->sync_pending_on_main_thread();
            if (r.bound_now || r.addons_registered || r.late_replacements || r.skipped_loaded || r.failures)
                logLine("stream: sync: " + std::to_string(r.bound_now) + " bound, " + std::to_string(r.addons_registered) + " added, " +
                        std::to_string(r.late_replacements) + " replaced late, " + std::to_string(r.skipped_loaded) +
                        " already loaded (kept the game's), " + std::to_string(r.failures) + " failed");
        }
    }
    return 2;
}

// The same four states and nothing else: safe from any thread (vimp.asi asks as it says HELLO_STREAM).
extern "C" __declspec(dllexport) int vimp_stream_state() { return g_state.load(); }

// The last line this DLL logged, for vimp.log.
extern "C" __declspec(dllexport) const char* vimp_stream_status() { return g_last; }

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(module);
        // Not under the loader lock: a thread of its own scans the folder and waits for the game.
        std::thread([] {
            try {
                start();
            } catch (...) {
                logLine("stream: could not start");
            }
        }).detach();
    }
    return TRUE;
}
