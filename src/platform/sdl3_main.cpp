// Cross-platform SDL3 native frontend for hell2k (Windows, macOS, Linux, Android).
// Shares the exact same psprecomp::Runtime, pspweb::Kernel, and HLE host as WebAssembly.

#include "ge_gl.hpp"
#include "iso_extract.hpp"
#include "jit_engine.hpp"
#include "kernel.hpp"
#include "overlay_dispatch.hpp"
#include "wtf_hooks.hpp"
#ifndef __ANDROID__
#include "memory_card_sync.hpp"
#include "memory_card_ui.hpp"
#endif
#include "psprecomp/common.hpp"
#include "psprecomp/elf32.hpp"
#include "psprecomp/interpreter.hpp"
#include "psprecomp/runtime.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#ifdef __ANDROID__
#include <jni.h>
#endif

namespace psprecomp {
void register_dynamic_code();
}

namespace {

constexpr int kPspWidth = 480;
constexpr int kPspHeight = 272;

std::unordered_map<std::uint32_t, std::pair<std::string, std::uint32_t>> g_interp_imports;
SDL_AudioStream *g_audio_stream = nullptr;
std::atomic<std::uint32_t> g_touch_buttons{0u};
std::atomic<int> g_touch_lx{128};
std::atomic<int> g_touch_ly{128};
std::atomic<bool> g_request_exit{false};
std::atomic<bool> g_save_sync_requested{false};
std::atomic<bool> g_android_paused{false};
std::atomic<bool> g_request_reload{false};
std::atomic<bool> g_mute_audio{false};
std::atomic<int> g_last_fps{0};
std::atomic<int> g_jit_blocks{-1}; // -1 = OFF/unavailable, >=0 = compiled blocks
std::atomic<bool> g_gamepad_connected{false};
std::mutex g_overlay_mutex;
std::string g_active_overlay_id;

void dispatch_interp_import(psprecomp::Runtime &rt, psprecomp::AllegrexContext &ctx) {
    const auto it = g_interp_imports.find(ctx.pc);
    if (it != g_interp_imports.end()) {
        rt.invoke_import(it->second.first, it->second.second, ctx);
    } else {
        rt.stop("Unknown import stub at " + psprecomp::hex32(ctx.pc));
    }
}

void play_debug_chime() {
    if (!g_audio_stream) return;
    // Crisp 4-note ascending retro arpeggio (C5 -> E5 -> G5 -> C6) played directly to SDL audio
    // so Debug Mode activation has unmistakable immediate feedback.
    constexpr int kRate = 44100;
    constexpr double kNotes[4] = {523.25, 659.25, 783.99, 1046.50};
    constexpr int kNoteSamples = kRate * 85 / 1000; // 85 ms per note (~340 ms total)
    std::vector<std::int16_t> pcm(static_cast<std::size_t>(4 * kNoteSamples * 2), 0);
    for (int n = 0; n < 4; ++n) {
        const double freq = kNotes[n];
        for (int i = 0; i < kNoteSamples; ++i) {
            const double t = static_cast<double>(i) / static_cast<double>(kRate);
            const double env = (i < 160) ? (static_cast<double>(i) / 160.0)
                                         : std::exp(-5.0 * static_cast<double>(i) / static_cast<double>(kNoteSamples));
            const double s = std::sin(2.0 * 3.141592653589793 * freq * t) * 0.7 +
                             std::sin(4.0 * 3.141592653589793 * freq * t) * 0.3;
            const auto sample = static_cast<std::int16_t>(std::clamp(s * env * 12000.0, -32767.0, 32767.0));
            const std::size_t idx = static_cast<std::size_t>((n * kNoteSamples + i) * 2);
            pcm[idx] = sample;
            pcm[idx + 1u] = sample;
        }
    }
    SDL_PutAudioStreamData(g_audio_stream, pcm.data(), static_cast<int>(pcm.size() * sizeof(std::int16_t)));
}

void sdl_audio_sink(const std::int16_t *samples, std::uint32_t frames) {
    if (!g_audio_stream || frames == 0u || g_mute_audio.load(std::memory_order_relaxed)) return;
    // Adaptive low-latency audio pacing (~50 ms target, ~120 ms hard cap):
    // smoothly nudges playback ratio (+/-2%) instead of dropping chunks so audio never crackles or drifts.
    const int queued = SDL_GetAudioStreamQueued(g_audio_stream);
    constexpr int kBytesPerSec = 44100 * 4;
    if (queued > kBytesPerSec / 8) { // > 125 ms: hard safety cap
        return;
    }
    if (queued > kBytesPerSec / 14) { // > ~71 ms: gently speed up to shed latency
        SDL_SetAudioStreamFrequencyRatio(g_audio_stream, 1.02f);
    } else if (queued < kBytesPerSec / 40) { // < 25 ms: gently slow down to prevent underrun
        SDL_SetAudioStreamFrequencyRatio(g_audio_stream, 0.985f);
    } else {
        SDL_SetAudioStreamFrequencyRatio(g_audio_stream, 1.0f);
    }
    SDL_PutAudioStreamData(g_audio_stream, samples, static_cast<int>(frames * 2u * sizeof(std::int16_t)));
}

void load_settings(const std::filesystem::path &path, hell2k::WtfConfig &cfg) {
    std::ifstream in(path);
    if (!in.is_open()) return;
    std::string line;
    while (std::getline(in, line)) {
        const auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = line.substr(0, eq);
        const std::string val = line.substr(eq + 1);
        if (key == "render_scale") {
            try { cfg.render_scale = std::clamp(std::stoi(val), 1, 4); } catch (...) {}
        } else if (key == "skip_intro") {
            cfg.skip_intro = (val == "1" || val == "true");
        } else if (key == "fullscreen" && cfg.allow_fullscreen) {
            cfg.fullscreen = (val == "1" || val == "true");
        }
    }
}

void save_settings(const std::filesystem::path &path, const hell2k::WtfConfig &cfg) {
    std::error_code ec;
    if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path(), ec);
    std::ofstream out(path, std::ios::trunc);
    if (!out.is_open()) return;
    out << "render_scale=" << std::clamp(cfg.render_scale, 1, 4) << "\n";
    out << "skip_intro=" << (cfg.skip_intro ? 1 : 0) << "\n";
    if (cfg.allow_fullscreen) {
        out << "fullscreen=" << (cfg.fullscreen ? 1 : 0) << "\n";
    }
}

#ifndef HELL2K_VERSION
#define HELL2K_VERSION "0.0.0-dev"
#endif

#ifndef __ANDROID__
void update_window_title(SDL_Window *window, const hell2k::WtfConfig &cfg, int fps) {
    if (!window) return;
    std::string title = std::string("hell2k v") + HELL2K_VERSION + " — WTF: Work Time Fun [" +
                        std::to_string(std::clamp(cfg.render_scale, 1, 4)) + "X]";
    if (cfg.show_fps && fps > 0) {
        title += " (" + std::to_string(fps) + " FPS)";
    }
    if (cfg.debug_mode) {
        title += " [DEBUG]";
    }
    SDL_SetWindowTitle(window, title.c_str());
}
#endif

std::uint32_t poll_input(pspweb::Kernel &kernel, SDL_Gamepad *pad, std::uint32_t extra_buttons,
                         hell2k::WtfHooks &hooks, psprecomp::GuestMemory &mem) {
    std::uint32_t buttons = 0u;
    int lx = 128, ly = 128;

    const bool *keys = SDL_GetKeyboardState(nullptr);
    if (keys[SDL_SCANCODE_UP]) buttons |= pspweb::pad::kUp;
    if (keys[SDL_SCANCODE_DOWN]) buttons |= pspweb::pad::kDown;
    if (keys[SDL_SCANCODE_LEFT]) buttons |= pspweb::pad::kLeft;
    if (keys[SDL_SCANCODE_RIGHT]) buttons |= pspweb::pad::kRight;
    if (keys[SDL_SCANCODE_Z]) buttons |= pspweb::pad::kCross;
    if (keys[SDL_SCANCODE_X]) buttons |= pspweb::pad::kCircle;
    if (keys[SDL_SCANCODE_A]) buttons |= pspweb::pad::kSquare;
    if (keys[SDL_SCANCODE_S]) buttons |= pspweb::pad::kTriangle;
    if (keys[SDL_SCANCODE_Q]) buttons |= pspweb::pad::kL;
    if (keys[SDL_SCANCODE_W]) buttons |= pspweb::pad::kR;
    if (keys[SDL_SCANCODE_RETURN]) buttons |= pspweb::pad::kStart;
    if (keys[SDL_SCANCODE_RSHIFT] || keys[SDL_SCANCODE_LSHIFT]) buttons |= pspweb::pad::kSelect;
    if (keys[SDL_SCANCODE_J]) lx = 0;
    if (keys[SDL_SCANCODE_L]) lx = 255;
    if (keys[SDL_SCANCODE_I]) ly = 0;
    if (keys[SDL_SCANCODE_K]) ly = 255;

    if (pad) {
        if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_UP)) buttons |= pspweb::pad::kUp;
        if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_DOWN)) buttons |= pspweb::pad::kDown;
        if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_LEFT)) buttons |= pspweb::pad::kLeft;
        if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_RIGHT)) buttons |= pspweb::pad::kRight;
        if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_SOUTH)) buttons |= pspweb::pad::kCross;
        if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_EAST)) buttons |= pspweb::pad::kCircle;
        if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_WEST)) buttons |= pspweb::pad::kSquare;
        if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_NORTH)) buttons |= pspweb::pad::kTriangle;
        if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER)) buttons |= pspweb::pad::kL;
        if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER)) buttons |= pspweb::pad::kR;
        if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_START)) buttons |= pspweb::pad::kStart;
        if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_BACK)) buttons |= pspweb::pad::kSelect;
        const int gx = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX);
        const int gy = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY);
        if (gx < -4096 || gx > 4096) lx = std::clamp((gx + 32768) >> 8, 0, 255);
        if (gy < -4096 || gy > 4096) ly = std::clamp((gy + 32768) >> 8, 0, 255);
    }

    buttons |= g_touch_buttons.load(std::memory_order_relaxed);
    const int tlx = g_touch_lx.load(std::memory_order_relaxed);
    const int tly = g_touch_ly.load(std::memory_order_relaxed);
    if (tlx != 128) lx = tlx;
    if (tly != 128) ly = tly;

    const std::uint32_t user_buttons = buttons;
    std::uint32_t effective_buttons = buttons | extra_buttons;
    (void)hooks.filter_system_menu_input(mem, effective_buttons);
    kernel.set_pad(effective_buttons, static_cast<std::uint8_t>(lx), static_cast<std::uint8_t>(ly));
    return user_buttons;
}

#ifndef __ANDROID__
namespace fs = std::filesystem;

bool has_boot_bin(const fs::path &dir) {
    std::error_code ec;
    return fs::is_regular_file(dir / "PSP_GAME" / "SYSDIR" / "BOOT.BIN", ec);
}

fs::path find_first_iso(const fs::path &dir) {
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) return {};
    for (const auto &entry : fs::directory_iterator(dir, ec)) {
        if (!entry.is_regular_file(ec)) continue;
        std::string ext = entry.path().extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (ext == ".iso") return entry.path();
    }
    return {};
}

bool resolve_desktop_disc(const fs::path &exe_dir, std::string &disc_root, bool disc_explicit, std::string &err) {
    if (disc_explicit && has_boot_bin(disc_root)) return true;

    // 1. Check already-extracted disc directories (game/*, ., work/disc).
    const std::vector<fs::path> dir_candidates = {
        exe_dir / "game" / "disc",
        exe_dir / "game",
        exe_dir / "disc",
        fs::current_path() / "game" / "disc",
        fs::current_path() / "game",
        fs::current_path() / "disc",
        fs::current_path() / "work" / "disc",
    };
    for (const auto &cand : dir_candidates) {
        if (has_boot_bin(cand)) {
            disc_root = cand.string();
            return true;
        }
    }

    // 2. Auto-discover a legal .iso in game/* or . (relative to exe or cwd) and extract on first run.
    const std::vector<fs::path> iso_dirs = {
        exe_dir / "game",
        exe_dir,
        fs::current_path() / "game",
        fs::current_path(),
    };
    for (const auto &d : iso_dirs) {
        const fs::path iso = find_first_iso(d);
        if (!iso.empty()) {
            const fs::path target = (d / "disc");
            std::cerr << "[hell2k-sdl3] Found ISO: " << iso.string() << " -> extracting to " << target.string() << "\n";
            if (!hell2k::extract_psp_iso(iso, target, err)) {
                return false;
            }
            disc_root = target.string();
            return true;
        }
    }

    err = "Could not find WTF: Work Time Fun (USA, ULUS-10172) game files.\n\n"
          "Place your legal .iso (or extracted disc folder) in:\n"
          "  - game/\n"
          "  - or the same folder as hell2k.exe\n\n"
          "Then relaunch hell2k.";
    return false;
}
#endif

} // namespace

#ifdef __ANDROID__
extern "C" {
JNIEXPORT void JNICALL Java_org_hell2k_app_GameActivity_nativeSetTouchInput(
    JNIEnv *, jclass, jint buttons, jint lx, jint ly) {
    g_touch_buttons.store(static_cast<std::uint32_t>(buttons), std::memory_order_relaxed);
    g_touch_lx.store(std::clamp(static_cast<int>(lx), 0, 255), std::memory_order_relaxed);
    g_touch_ly.store(std::clamp(static_cast<int>(ly), 0, 255), std::memory_order_relaxed);
}

JNIEXPORT void JNICALL Java_org_hell2k_app_GameActivity_nativeRequestExit(JNIEnv *, jclass) {
    g_request_exit.store(true, std::memory_order_relaxed);
}

JNIEXPORT jint JNICALL Java_org_hell2k_app_GameActivity_nativeGetFps(JNIEnv *, jclass) {
    return static_cast<jint>(g_last_fps.load(std::memory_order_relaxed));
}

JNIEXPORT jint JNICALL Java_org_hell2k_app_GameActivity_nativeGetJitBlocks(JNIEnv *, jclass) {
    return static_cast<jint>(g_jit_blocks.load(std::memory_order_relaxed));
}

JNIEXPORT jstring JNICALL Java_org_hell2k_app_GameActivity_nativeGetActiveOverlay(JNIEnv *env, jclass) {
    std::lock_guard<std::mutex> lock(g_overlay_mutex);
    return env->NewStringUTF(g_active_overlay_id.c_str());
}

JNIEXPORT jboolean JNICALL Java_org_hell2k_app_GameActivity_nativeHasGamepad(JNIEnv *, jclass) {
    return g_gamepad_connected.load(std::memory_order_relaxed) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_org_hell2k_app_GameActivity_nativeConsumeSaveSyncRequested(JNIEnv *, jclass) {
    return g_save_sync_requested.exchange(false, std::memory_order_relaxed) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL Java_org_hell2k_app_GameActivity_nativeSetPaused(JNIEnv *, jclass, jboolean paused) {
    g_android_paused.store(paused == JNI_TRUE, std::memory_order_relaxed);
}

JNIEXPORT void JNICALL Java_org_hell2k_app_GameActivity_nativeRequestReload(JNIEnv *, jclass) {
    g_request_reload.store(true, std::memory_order_relaxed);
}
}
#endif

int main(int argc, char **argv) {
    g_touch_buttons.store(0u, std::memory_order_relaxed);
    g_touch_lx.store(128, std::memory_order_relaxed);
    g_touch_ly.store(128, std::memory_order_relaxed);
    g_request_exit.store(false, std::memory_order_relaxed);
    g_android_paused.store(false, std::memory_order_relaxed);
    g_request_reload.store(false, std::memory_order_relaxed);

#ifdef __ANDROID__
    const char *ext = SDL_GetAndroidExternalStoragePath();
    const std::string base = ext ? std::string(ext) : std::string("/sdcard/hell2k");
    std::string disc_root = base + "/disc";
    std::string memstick_root = base + "/ms0";
    std::string module_path;
#else
    std::string module_path;
    std::string disc_root = "work/disc";
    std::string memstick_root = "work/ms0";
#endif
    int max_frames = 0;
    hell2k::WtfConfig wtf_cfg;
#ifdef __ANDROID__
    wtf_cfg.render_scale = 1;
    wtf_cfg.allow_fullscreen = false;
#else
    wtf_cfg.render_scale = 2;
    wtf_cfg.allow_fullscreen = true;
#endif

    bool disc_explicit = false;
    bool ms_explicit = false;
    bool scale_explicit = false;
    bool skip_explicit = false;
    std::string relay_url;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--disc" && i + 1 < argc) { disc_root = argv[++i]; disc_explicit = true; }
        else if (arg == "--ms" && i + 1 < argc) { memstick_root = argv[++i]; ms_explicit = true; }
        else if (arg == "--relay" && i + 1 < argc) { relay_url = argv[++i]; }
        else if (arg == "--max-frames" && i + 1 < argc) max_frames = std::stoi(argv[++i]);
        else if (arg == "--skip-intro") { wtf_cfg.skip_intro = true; skip_explicit = true; }
        else if (arg == "--no-skip-intro") { wtf_cfg.skip_intro = false; skip_explicit = true; }
        else if (arg == "--debug") wtf_cfg.debug_mode = true;
        else if (arg == "--show-fps") wtf_cfg.show_fps = true;
        else if (arg == "--no-fps") wtf_cfg.show_fps = false;
        else if (arg == "--jit") pspvjit::set_jit_enabled(true);
        else if (arg == "--no-jit") pspvjit::set_jit_enabled(false);
        else if (arg == "--scale" && i + 1 < argc) { wtf_cfg.render_scale = std::clamp(std::stoi(argv[++i]), 1, 4); scale_explicit = true; }
        else if (arg[0] != '-') module_path = arg;
    }

#ifndef __ANDROID__
    const fs::path exe_dir = (argc > 0 && argv[0] != nullptr)
                                 ? fs::weakly_canonical(fs::path(argv[0])).parent_path()
                                 : fs::current_path();
    if (!ms_explicit) {
        // Use local saves/ next to exe in standalone/private folders, or work/ms0 inside the repo.
        std::error_code ec;
        if (fs::is_directory(fs::current_path() / "work", ec)) {
            memstick_root = "work/ms0";
        } else {
            memstick_root = (exe_dir / "saves" / "ms0").string();
        }
    }
    const std::filesystem::path settings_path = std::filesystem::path(memstick_root).parent_path() / "hell2k_settings.cfg";
#else
    const std::filesystem::path settings_path = std::filesystem::path(base) / "hell2k_settings.cfg";
#endif
    {
        hell2k::WtfConfig persisted = wtf_cfg;
        load_settings(settings_path, persisted);
        if (!scale_explicit) wtf_cfg.render_scale = persisted.render_scale;
        if (!skip_explicit) wtf_cfg.skip_intro = persisted.skip_intro;
        wtf_cfg.fullscreen = persisted.fullscreen;
    }
    std::string debug_memstick_root = memstick_root + "_debug";
    // Keep Debug Mode saves completely isolated from normal saves (never synced).
    if (wtf_cfg.debug_mode && !ms_explicit) {
        memstick_root = debug_memstick_root;
    }

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD)) {
        std::cerr << "[hell2k-sdl3] SDL_Init failed: " << SDL_GetError() << "\n";
        return 1;
    }
    std::cerr << "[pspvjit] version=" << pspvjit::version() << " backend=" << pspvjit::jit_stats().backend_name
              << " enabled=" << (pspvjit::jit_enabled() ? "on" : "off") << "\n";

#ifndef __ANDROID__
    if (module_path.empty()) {
        std::string disc_err;
        if (!resolve_desktop_disc(exe_dir, disc_root, disc_explicit, disc_err)) {
            std::cerr << "[hell2k-sdl3] " << disc_err << "\n";
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "hell2k — Game ISO Not Found", disc_err.c_str(), nullptr);
            SDL_Quit();
            return 1;
        }
    }
#endif
    if (module_path.empty()) {
        module_path = disc_root + "/PSP_GAME/SYSDIR/BOOT.BIN";
    }

    SDL_Window *window = nullptr;
    SDL_GLContext gl_ctx = nullptr;
    SDL_Renderer *renderer = nullptr;
    SDL_Texture *texture = nullptr;
    bool use_gles = false;

#ifdef HELL2K_HAS_GLES
#ifdef HELL2K_DESKTOP_GL
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
#else
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    window = SDL_CreateWindow("hell2k — WTF: Work Time Fun", kPspWidth * 2, kPspHeight * 2,
                              SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE);
    if (window) {
        gl_ctx = SDL_GL_CreateContext(window);
        if (gl_ctx) {
#ifdef HELL2K_DESKTOP_GL
            if (hell2k_load_desktop_gl(reinterpret_cast<void *(*)(const char *)>(SDL_GL_GetProcAddress))) {
                SDL_GL_SetSwapInterval(0);
                use_gles = true;
            } else {
                SDL_GL_DestroyContext(gl_ctx);
                gl_ctx = nullptr;
                SDL_DestroyWindow(window);
                window = nullptr;
            }
#else
            // Avoid double-blocking VSync + software sleep on 90/120 Hz Android displays.
            SDL_GL_SetSwapInterval(0);
            use_gles = true;
#endif
        } else {
            SDL_DestroyWindow(window);
            window = nullptr;
        }
    }
#endif

    if (!use_gles) {
        window = SDL_CreateWindow("hell2k — WTF: Work Time Fun", kPspWidth * 2, kPspHeight * 2, SDL_WINDOW_RESIZABLE);
        renderer = window ? SDL_CreateRenderer(window, nullptr) : nullptr;
        texture = renderer
            ? SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING, kPspWidth, kPspHeight)
            : nullptr;
        if (!window || !renderer || !texture) {
            std::cerr << "[hell2k-sdl3] Video init failed: " << SDL_GetError() << "\n";
            SDL_Quit();
            return 1;
        }
        SDL_SetRenderLogicalPresentation(renderer, kPspWidth, kPspHeight, SDL_LOGICAL_PRESENTATION_LETTERBOX);
    }
#ifndef __ANDROID__
    update_window_title(window, wtf_cfg, 0);
    if (wtf_cfg.allow_fullscreen && wtf_cfg.fullscreen) {
        SDL_SetWindowFullscreen(window, true);
    }
#endif

    const SDL_AudioSpec spec{SDL_AUDIO_S16, 2, 44100};
    g_audio_stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (g_audio_stream) SDL_ResumeAudioStreamDevice(g_audio_stream);

    SDL_Gamepad *pad = nullptr;
    int pad_count = 0;
    if (SDL_JoystickID *ids = SDL_GetGamepads(&pad_count)) {
        if (pad_count > 0) pad = SDL_OpenGamepad(ids[0]);
        SDL_free(ids);
    }
    g_gamepad_connected.store(pad != nullptr, std::memory_order_relaxed);

    try {
        std::filesystem::create_directories(memstick_root);
        const auto elf = psprecomp::Elf32Image::from_file(module_path);
        const std::uint32_t load_base = psprecomp::kDefaultPspUserLoadBase;
#ifndef __ANDROID__
        hell2k::MemoryCardController mc_ctrl;
        mc_ctrl.configure(memstick_root, settings_path.parent_path(), relay_url);
        hell2k::MemoryCardOverlay mc_ui;
        int last_applied_saves = 0;
#endif
        bool running = true;
        bool force_skip_intro = false;
        std::vector<std::uint8_t> rgba(static_cast<std::size_t>(kPspWidth * kPspHeight * 4));
        std::vector<std::uint8_t> banner_rgba;

        while (running && !g_request_exit.load(std::memory_order_relaxed)) {
            bool reload_requested = false;
            if (g_audio_stream) SDL_ClearAudioStream(g_audio_stream);
            {
                std::lock_guard<std::mutex> lock(g_overlay_mutex);
                g_active_overlay_id.clear();
            }

            const std::string active_ms_root = (wtf_cfg.debug_mode && !ms_explicit) ? debug_memstick_root : memstick_root;
            std::filesystem::create_directories(active_ms_root);

            psprecomp::Runtime rt;
            (void)elf.load_and_relocate(rt.memory(), load_base);
            const auto mod = elf.find_module_info(rt.memory(), load_base);
            if (!mod) throw std::runtime_error("No PSP module info in " + module_path);
            const auto imports = elf.scan_imports(rt.memory(), *mod);

            std::uint32_t image_start = ~0u, image_end = 0u;
            for (std::size_t i = 0; i < elf.segments().size(); ++i) {
                const auto &seg = elf.segments()[i];
                if (seg.type != 1u) continue;
                const std::uint32_t s = elf.segment_runtime_address(i, load_base);
                image_start = std::min(image_start, s);
                image_end = std::max(image_end, s + seg.memory_size);
            }
            if (image_start == ~0u) image_start = load_base;

            psprecomp::register_generated_functions(rt);
            psprecomp::register_dynamic_code();
            g_interp_imports.clear();
            for (const auto &imp : imports) {
                g_interp_imports[imp.stub_address] = {imp.library, imp.nid};
                rt.register_function(imp.stub_address, &dispatch_interp_import, imp.library + ":" + psprecomp::hex32(imp.nid));
            }
            psprecomp::set_runtime_missing_code_handler(&hell2k::dispatch_overlay_or_interpret);

            pspweb::Kernel kernel(rt);
            hell2k::WtfHooks wtf_hooks;
            hell2k::WtfConfig boot_cfg = wtf_cfg;
            if (force_skip_intro) {
                boot_cfg.skip_intro = true;
                force_skip_intro = false;
            }
            wtf_hooks.set_config(boot_cfg);
            // Hold the boot kAutoLoad junk-machine screen for ~3.5 s (210 real vblank frames) when not
            // skipping intro so the "Work Time Fun!" voice clip finishes cleanly under our top status banner.
            kernel.set_savedata_boot_hold_frames(boot_cfg.skip_intro ? 0 : 210);
            kernel.set_savedata_observer([&](std::uint32_t addr, std::uint32_t size, bool is_load) {
                wtf_hooks.on_savedata_access(rt.memory(), addr, size, is_load);
            });
            std::unique_ptr<pspweb::GeGl> ge_gl;
            if (use_gles) {
                ge_gl = std::make_unique<pspweb::GeGl>(rt.memory());
                if (ge_gl->init()) {
                    ge_gl->set_render_scale(std::clamp(wtf_cfg.render_scale, 1, ge_gl->max_render_scale()));
                    kernel.ge().set_gl(ge_gl.get());
                } else {
                    ge_gl.reset();
                    use_gles = false;
                }
            }
            kernel.reserve(image_start, image_end - image_start, "module:" + mod->name);
            kernel.set_roots(disc_root, active_ms_root);
            kernel.add_main_module(*mod, image_start, image_end - image_start);
            kernel.install(imports);
            kernel.set_audio_sink(&sdl_audio_sink);
            kernel.boot(elf.runtime_entry(load_base), mod->gp, "disc0:/PSP_GAME/SYSDIR/BOOT.BIN");

            int banner_w = 0, banner_h = 0;
            bool banner_was_active = false;
#ifndef __ANDROID__
            bool mc_was_open = false;
#endif
            int frames_done = 0;
            int fps_frames = 0;
            auto fps_window_start = std::chrono::steady_clock::now();
            auto next_frame = fps_window_start;
            std::uint32_t last_user_buttons = 0u;

            auto activate_debug_mode = [&](const char *trigger) {
                if (wtf_cfg.debug_mode) return;
                wtf_cfg.debug_mode = true;
                wtf_hooks.set_debug_mode(true);
                if (!ms_explicit) {
                    kernel.set_roots(disc_root, debug_memstick_root);
                }
                (void)wtf_hooks.apply_debug_patches(rt.memory());
                play_debug_chime();
#ifndef __ANDROID__
                update_window_title(window, wtf_cfg, g_last_fps.load(std::memory_order_relaxed));
#endif
                std::cerr << "[hell2k-sdl3] DEBUG MODE activated via " << trigger
                          << " (isolated save: " << (ms_explicit ? memstick_root : debug_memstick_root) << ")\n";
            };

            while (running && !g_request_exit.load(std::memory_order_relaxed)) {
                const bool in_main_menu = g_active_overlay_id.empty();
                SDL_Event ev;
                while (SDL_PollEvent(&ev)) {
                    if (ev.type == SDL_EVENT_QUIT) running = false;
#ifndef __ANDROID__
                    if (ev.type == SDL_EVENT_KEY_DOWN && !ev.key.repeat &&
                        (ev.key.scancode == SDL_SCANCODE_F11 ||
                         ((ev.key.scancode == SDL_SCANCODE_RETURN || ev.key.scancode == SDL_SCANCODE_KP_ENTER) &&
                          (ev.key.mod & SDL_KMOD_ALT) != 0u))) {
                        if (wtf_cfg.allow_fullscreen && window) {
                            wtf_cfg.fullscreen = !wtf_cfg.fullscreen;
                            SDL_SetWindowFullscreen(window, wtf_cfg.fullscreen);
                            save_settings(settings_path, wtf_cfg);
                        }
                        continue;
                    }
                    if (ev.type == SDL_EVENT_KEY_DOWN && !ev.key.repeat && ev.key.scancode == SDL_SCANCODE_F2) {
                        if (mc_ui.is_open()) {
                            mc_ui.close(mc_ctrl);
                        } else {
                            mc_ctrl.configure(wtf_cfg.debug_mode && !ms_explicit ? debug_memstick_root : memstick_root,
                                              settings_path.parent_path(), relay_url);
                            mc_ui.open(mc_ctrl);
                        }
                        continue;
                    }
                    if (mc_ui.is_open()) {
                        if (ev.type == SDL_EVENT_KEY_DOWN) {
                            if (ev.key.scancode == SDL_SCANCODE_ESCAPE) mc_ui.on_cancel(mc_ctrl);
                            else if (ev.key.scancode == SDL_SCANCODE_RETURN || ev.key.scancode == SDL_SCANCODE_KP_ENTER) {
                                if (!mc_ui.on_apply(mc_ctrl)) mc_ui.on_confirm(mc_ctrl);
                            }
                            else if (ev.key.scancode == SDL_SCANCODE_BACKSPACE) mc_ui.on_backspace();
                            else if (ev.key.scancode == SDL_SCANCODE_UP) mc_ui.on_move(-1, mc_ctrl);
                            else if (ev.key.scancode == SDL_SCANCODE_DOWN) mc_ui.on_move(1, mc_ctrl);
                            else if (ev.key.scancode == SDL_SCANCODE_LEFT) mc_ui.on_horiz(-1, mc_ctrl);
                            else if (ev.key.scancode == SDL_SCANCODE_RIGHT) mc_ui.on_horiz(1, mc_ctrl);
                            else if (!ev.key.repeat && ev.key.key >= SDLK_A && ev.key.key <= SDLK_Z) {
                                mc_ui.on_char(static_cast<char>('A' + (ev.key.key - SDLK_A)), mc_ctrl);
                            } else if (!ev.key.repeat && ev.key.key >= SDLK_0 && ev.key.key <= SDLK_9) {
                                mc_ui.on_char(static_cast<char>('0' + (ev.key.key - SDLK_0)), mc_ctrl);
                            }
                        }
                        continue;
                    }
#endif
                    if (ev.type == SDL_EVENT_KEY_DOWN && ev.key.scancode == SDL_SCANCODE_ESCAPE) running = false;
                    if (ev.type == SDL_EVENT_KEY_DOWN && !ev.key.repeat &&
                        ev.key.key >= SDLK_A && ev.key.key <= SDLK_Z) {
                        const char ch = static_cast<char>('a' + (ev.key.key - SDLK_A));
                        if (wtf_hooks.feed_debug_char(ch, in_main_menu)) {
                            activate_debug_mode("keyboard 'debugpower'");
                        }
                    }
                    if (ev.type == SDL_EVENT_GAMEPAD_ADDED) {
                        if (!pad) pad = SDL_OpenGamepad(ev.gdevice.which);
                        g_gamepad_connected.store(pad != nullptr, std::memory_order_relaxed);
                    } else if (ev.type == SDL_EVENT_GAMEPAD_REMOVED) {
                        if (pad && SDL_GetGamepadID(pad) == ev.gdevice.which) {
                            SDL_CloseGamepad(pad);
                            pad = nullptr;
                            int cnt = 0;
                            if (SDL_JoystickID *ids = SDL_GetGamepads(&cnt)) {
                                if (cnt > 0) pad = SDL_OpenGamepad(ids[0]);
                                SDL_free(ids);
                            }
                        }
                        g_gamepad_connected.store(pad != nullptr, std::memory_order_relaxed);
                    }
                }
                if (!running || g_request_exit.load(std::memory_order_relaxed)) break;

#ifdef __ANDROID__
                if (g_android_paused.load(std::memory_order_relaxed)) {
                    g_mute_audio.store(true, std::memory_order_relaxed);
                    SDL_DelayPrecise(16683333u);
                    next_frame = std::chrono::steady_clock::now();
                    continue;
                }
                if (g_request_reload.exchange(false, std::memory_order_relaxed)) {
                    std::cerr << "[hell2k-sdl3] Reloading game to apply newly synced savegame...\n";
                    force_skip_intro = true;
                    reload_requested = true;
                    break;
                }
#else
                if (mc_ui.is_open()) {
                    g_mute_audio.store(true, std::memory_order_relaxed);
                    // Read gamepad D-pad/buttons for controller navigation inside the Memory Card overlay.
                    std::uint32_t ui_btns = 0u;
                    if (pad) {
                        if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_UP)) ui_btns |= pspweb::pad::kUp;
                        if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_DOWN)) ui_btns |= pspweb::pad::kDown;
                        if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_LEFT)) ui_btns |= pspweb::pad::kLeft;
                        if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_RIGHT)) ui_btns |= pspweb::pad::kRight;
                        if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_SOUTH)) ui_btns |= pspweb::pad::kCross;
                        if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_EAST)) ui_btns |= pspweb::pad::kCircle;
                        if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_WEST)) ui_btns |= pspweb::pad::kSquare;
                        if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_START)) ui_btns |= pspweb::pad::kStart;
                    }
                    mc_ui.step_buttons(ui_btns, mc_ctrl);
                    mc_ui.render(mc_ctrl.snapshot(), banner_rgba);
                    banner_w = hell2k::MemoryCardOverlay::kWidth;
                    banner_h = hell2k::MemoryCardOverlay::kHeight;
                    if (use_gles && ge_gl) {
                        ge_gl->set_top_banner(banner_rgba.data(), banner_w, banner_h);
                        int draw_w = kPspWidth * 2, draw_h = kPspHeight * 2;
                        SDL_GetWindowSizeInPixels(window, &draw_w, &draw_h);
                        const auto &d = kernel.display();
                        ge_gl->present(d.framebuffer, d.stride, d.format, 0u, draw_w, draw_h);
                        SDL_GL_SwapWindow(window);
                    } else if (renderer && texture) {
                        SDL_UpdateTexture(texture, nullptr, banner_rgba.data(), kPspWidth * 4);
                        SDL_RenderClear(renderer);
                        SDL_RenderTexture(renderer, texture, nullptr, nullptr);
                        SDL_RenderPresent(renderer);
                    }
                    mc_was_open = true;
                    SDL_DelayPrecise(16683333u);
                    next_frame = std::chrono::steady_clock::now();
                    continue;
                } else if (mc_was_open) {
                    mc_was_open = false;
                    g_mute_audio.store(false, std::memory_order_relaxed);
                    if (use_gles && ge_gl) ge_gl->set_top_banner(nullptr, 0, 0);
                    banner_was_active = false;
                    const int cur_saves = mc_ctrl.snapshot().saves_received_count;
                    if (cur_saves != last_applied_saves) {
                        last_applied_saves = cur_saves;
                        std::cerr << "[hell2k-sdl3] Reloading game to apply newly synced savegame...\n";
                        force_skip_intro = true;
                        reload_requested = true;
                        break;
                    }
                }
#endif

                std::uint32_t injected_buttons = 0u;
                const bool skipping_intro = wtf_hooks.step_intro_skip(last_user_buttons, injected_buttons);
                g_mute_audio.store(skipping_intro, std::memory_order_relaxed);
                last_user_buttons = poll_input(kernel, pad, injected_buttons, wtf_hooks, rt.memory());
                if (wtf_hooks.consume_save_sync_requested()) {
#ifdef __ANDROID__
                    g_save_sync_requested.store(true, std::memory_order_relaxed);
#else
                    mc_ctrl.configure(wtf_cfg.debug_mode && !ms_explicit ? debug_memstick_root : memstick_root,
                                      settings_path.parent_path(), relay_url);
                    mc_ui.open(mc_ctrl);
                    continue;
#endif
                }
                if (wtf_hooks.consume_config_changed()) {
                    wtf_cfg = wtf_hooks.config();
                    kernel.ge().invalidate_textures();
                    if (use_gles && ge_gl) {
                        ge_gl->set_render_scale(std::clamp(wtf_cfg.render_scale, 1, ge_gl->max_render_scale()));
                        ge_gl->invalidate_textures();
                    }
#ifndef __ANDROID__
                    if (wtf_cfg.allow_fullscreen && window) {
                        SDL_SetWindowFullscreen(window, wtf_cfg.fullscreen);
                    }
                    update_window_title(window, wtf_cfg, g_last_fps.load(std::memory_order_relaxed));
#endif
                    save_settings(settings_path, wtf_cfg);
                }
                if (wtf_hooks.feed_konami_buttons(last_user_buttons, in_main_menu)) {
                    activate_debug_mode("Konami Code");
                }

#ifdef __ANDROID__
                constexpr double kFrameBudgetMs = 24.0;
#else
                constexpr double kFrameBudgetMs = 16.0;
#endif
                if (!kernel.frame(skipping_intro ? 8.0 : kFrameBudgetMs)) {
                    std::cerr << "[hell2k-sdl3] guest halted: " << kernel.halt_reason() << "\n";
                    running = false;
                    break;
                }
                (void)wtf_hooks.step_system_menu_shortcut(rt.memory());
                if (wtf_cfg.debug_mode && (frames_done % 60) == 0) {
                    (void)wtf_hooks.apply_debug_patches(rt.memory());
                }
                if ((frames_done % 15) == 0) {
                    const std::string &ov = wtf_hooks.detect_active_overlay_id(rt.memory());
                    std::lock_guard<std::mutex> lock(g_overlay_mutex);
                    if (g_active_overlay_id != ov) g_active_overlay_id = ov;
                }

                int banner_tick = 0;
                const bool banner_active = kernel.is_savedata_banner_active(banner_tick);
                if (banner_active) {
                    hell2k::WtfHooks::render_savedata_banner(banner_tick, banner_rgba, banner_w, banner_h);
                    if (use_gles && ge_gl) {
                        ge_gl->set_top_banner(banner_rgba.data(), banner_w, banner_h);
                    }
                } else if (banner_was_active) {
                    if (use_gles && ge_gl) ge_gl->set_top_banner(nullptr, 0, 0);
                }
                banner_was_active = banner_active;

                if (use_gles && ge_gl) {
                    ge_gl->next_frame();
                    if (!skipping_intro || (frames_done % 15) == 0) {
                        int draw_w = kPspWidth * 2, draw_h = kPspHeight * 2;
                        SDL_GetWindowSizeInPixels(window, &draw_w, &draw_h);
                        const auto &d = kernel.display();
                        ge_gl->present(d.framebuffer, d.stride, d.format, 0u, draw_w, draw_h);
                        SDL_GL_SwapWindow(window);
                    }
                } else if (renderer && texture && (!skipping_intro || (frames_done % 15) == 0)) {
                    kernel.read_framebuffer(rgba.data());
                    if (banner_active && banner_w == kPspWidth && banner_h > 0 && banner_h <= kPspHeight) {
                        for (int i = 0; i < banner_w * banner_h; ++i) {
                            const std::uint8_t sa = banner_rgba[static_cast<std::size_t>(i * 4 + 3)];
                            if (sa == 0u) continue;
                            const int inv = 255 - sa;
                            for (int c = 0; c < 3; ++c) {
                                const std::size_t idx = static_cast<std::size_t>(i * 4 + c);
                                rgba[idx] = static_cast<std::uint8_t>((banner_rgba[idx] * sa + rgba[idx] * inv) / 255);
                            }
                        }
                    }
                    SDL_UpdateTexture(texture, nullptr, rgba.data(), kPspWidth * 4);
                    SDL_RenderClear(renderer);
                    SDL_RenderTexture(renderer, texture, nullptr, nullptr);
                    SDL_RenderPresent(renderer);
                }

                ++frames_done;
                ++fps_frames;
                const auto now = std::chrono::steady_clock::now();
                const auto fps_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - fps_window_start).count();
                if (fps_ms >= 500) {
                    const int fps = static_cast<int>((fps_frames * 1000) / std::max<long long>(fps_ms, 1));
                    g_last_fps.store(fps, std::memory_order_relaxed);
                    if (pspvjit::jit_enabled()) {
                        g_jit_blocks.store(static_cast<int>(pspvjit::jit_stats().compiled_blocks), std::memory_order_relaxed);
                    } else {
                        g_jit_blocks.store(-1, std::memory_order_relaxed);
                    }
#ifndef __ANDROID__
                    update_window_title(window, wtf_cfg, fps);
#endif
                    fps_frames = 0;
                    fps_window_start = now;
                }

                if (max_frames > 0 && frames_done >= max_frames) {
                    running = false;
                    continue;
                }

                if (skipping_intro) {
                    next_frame = now;
                } else {
                    // Exact 59.940 Hz PSP vblank cadence using SDL3 nanosecond-precise sleep
                    // (avoids millisecond truncation to 16ms = 62.5 FPS which caused audio buffer overflow crackles).
                    next_frame += std::chrono::nanoseconds(16683333);
                    if (next_frame > now) {
                        const auto wait_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(next_frame - now).count();
                        if (wait_ns > 0) SDL_DelayPrecise(static_cast<Uint64>(wait_ns));
                    } else if (now - next_frame > std::chrono::milliseconds(50)) {
                        next_frame = now;
                    }
                }
            }
            if (!reload_requested) break;
        }
    } catch (const std::exception &e) {
        std::cerr << "[hell2k-sdl3] fatal: " << e.what() << "\n";
    }

    if (pad) SDL_CloseGamepad(pad);
    if (g_audio_stream) SDL_DestroyAudioStream(g_audio_stream);
    if (texture) SDL_DestroyTexture(texture);
    if (renderer) SDL_DestroyRenderer(renderer);
    if (gl_ctx) SDL_GL_DestroyContext(gl_ctx);
    if (window) SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
