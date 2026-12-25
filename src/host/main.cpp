// Host entry for the web profile.  The same code builds natively (headless,
// dumps the framebuffer to a PPM for checking) and with Emscripten (presents
// every frame to a <canvas> from requestAnimationFrame).

#include "ge_gl.hpp"
#include "jit_engine.hpp"
#include "kernel.hpp"
#include "overlay_dispatch.hpp"
#include "wtf_hooks.hpp"

#include "psprecomp/common.hpp"
#include "psprecomp/elf32.hpp"
#include "psprecomp/interpreter.hpp"
#include "psprecomp/runtime.hpp"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#if defined(__EMSCRIPTEN__)
#include <emscripten/emscripten.h>
#include <emscripten/html5.h>
#elif defined(HELL2K_HAS_GLES) && !defined(HELL2K_DESKTOP_GL)
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <atomic>
#include <chrono>
#include <thread>
#else
#include <atomic>
#include <chrono>
#include <thread>
#endif

namespace psprecomp {
void register_dynamic_code();
}

namespace {

constexpr std::uint32_t kWidth = 480u;
constexpr std::uint32_t kHeight = 272u;

struct Session {
    std::unique_ptr<psprecomp::Runtime> runtime;
    std::unique_ptr<pspweb::Kernel> kernel;
    std::unique_ptr<pspweb::GeGl> gl;     // null: software rendering; lives on the GE thread
    GLuint out_fbo{}, out_texture{};       // native presentation target
    std::vector<std::uint8_t> rgba = std::vector<std::uint8_t>(kWidth * kHeight * 4u);
    std::atomic<int> scale{1};             // GL internal resolution multiple (set on the GE thread)
    int max_scale{1};
    bool use_gl{};                         // the GL renderer is wanted (it may still be starting)
    std::atomic<bool> gl_ready{false};     // set on the GE thread once the renderer is up
    bool running{};
    hell2k::WtfHooks wtf_hooks;
    std::vector<std::uint8_t> banner_rgba;
    int banner_w{0}, banner_h{0};
    bool banner_was_active{false};
    int overlay_poll_frames{0};
    std::string last_overlay_id;
};

Session g_session;
std::filesystem::path g_dynamic_listing;

#if defined(HELL2K_PURE_INTERPRETER)
std::unordered_map<std::uint32_t, std::pair<std::string, std::uint32_t>> g_interp_imports;

void dispatch_interp_import(psprecomp::Runtime &rt, psprecomp::AllegrexContext &ctx) {
    const auto it = g_interp_imports.find(ctx.pc);
    if (it != g_interp_imports.end()) {
        rt.invoke_import(it->second.first, it->second.second, ctx);
    } else {
        rt.stop("Unknown import stub at " + psprecomp::hex32(ctx.pc));
    }
}
#endif

void capture_dynamic_code(std::uint32_t address, const std::uint32_t *words, std::size_t count) {
    std::ofstream out(g_dynamic_listing, std::ios::app);
    out << std::hex << std::uppercase << std::setfill('0') << std::setw(8) << address;
    for (std::size_t i = 0; i < count; ++i) out << ' ' << std::setw(8) << words[i];
    out << '\n';
}

bool start_session(const std::string &module_path, const std::string &disc_root,
                   const std::string &memstick_root, const std::string &guest_path,
                   const std::string &manifest = {}, const std::string &data_url = {}) {
    auto &s = g_session;
    s.runtime = std::make_unique<psprecomp::Runtime>();
    auto &rt = *s.runtime;
    const auto elf = psprecomp::Elf32Image::from_file(module_path);
    const std::uint32_t load_base = psprecomp::kDefaultPspUserLoadBase;
    const auto relocations = elf.load_and_relocate(rt.memory(), load_base);
    const auto module = elf.find_module_info(rt.memory(), load_base);
    if (!module) {
        std::cerr << "[pspweb] no module info in " << module_path << "\n";
        return false;
    }
    const auto imports = elf.scan_imports(rt.memory(), *module);

    std::uint32_t image_start = ~0u;
    std::uint32_t image_end = 0u;
    for (std::size_t i = 0; i < elf.segments().size(); ++i) {
        const auto &segment = elf.segments()[i];
        if (segment.type != 1u) continue;
        const std::uint32_t seg_start = elf.segment_runtime_address(i, load_base);
        image_start = std::min(image_start, seg_start);
        image_end = std::max(image_end, seg_start + segment.memory_size);
    }
    if (image_start == ~0u) image_start = load_base;

    psprecomp::register_generated_functions(rt);
    psprecomp::register_dynamic_code();
#if defined(HELL2K_PURE_INTERPRETER)
    g_interp_imports.clear();
    for (const auto &imp : imports) {
        g_interp_imports[imp.stub_address] = {imp.library, imp.nid};
        rt.register_function(imp.stub_address, &dispatch_interp_import, imp.library + ":" + psprecomp::hex32(imp.nid));
    }
    psprecomp::set_runtime_missing_code_handler(&hell2k::dispatch_overlay_or_interpret);
#else
    psprecomp::set_runtime_missing_code_handler(&psprecomp::run_dynamic_code);
#if !defined(__EMSCRIPTEN__)
    g_dynamic_listing = std::filesystem::path(module_path).parent_path() / "dynamic.txt";
    psprecomp::set_dynamic_code_capture(&capture_dynamic_code);
#endif
#endif
    s.kernel = std::make_unique<pspweb::Kernel>(rt);
    s.kernel->reserve(image_start, image_end - image_start, "module:" + module->name);
    s.kernel->set_roots(disc_root, memstick_root);
    s.kernel->set_flash_root(std::filesystem::path(module_path).parent_path() / "flash0");
    if (!manifest.empty() && !s.kernel->enable_webfs(manifest, data_url))
        std::cerr << "[pspweb] no disc manifest at " << manifest << ", using local files\n";
    s.kernel->add_main_module(*module, image_start, image_end - image_start);
    s.kernel->install(imports);
    if (s.wtf_hooks.install_unavailable_menu_hook(rt)) s.wtf_hooks.load_unavailable_feedback(*s.kernel);
#ifdef HELL2K_VERSION
    std::cerr << "[hell2k] version v" << HELL2K_VERSION << "\n";
#endif
#if defined(__EMSCRIPTEN__)
    s.kernel->set_savedata_boot_hold_frames(210);
#endif
    s.kernel->boot(elf.runtime_entry(load_base), module->gp, guest_path);
    s.running = true;

    std::cout << "[pspweb] module " << module->name << " loaded at 0x" << std::hex << image_start << "-0x"
              << image_end << std::dec << ", " << imports.size() << " imports, " << relocations.total
              << " relocations, " << rt.function_count() << " registered entries\n";
    return true;
}

// Switches the GE to the GL backend; a GL ES 3 context must be current.
bool enable_gl() {
    auto &s = g_session;
    auto gl = std::make_unique<pspweb::GeGl>(s.runtime->memory());
    if (!gl->init()) {
        std::cerr << "[pspweb] GL backend failed to initialize, using software rendering\n";
        return false;
    }
    s.gl = std::move(gl);
    s.kernel->ge().set_gl(s.gl.get());
#if defined(__EMSCRIPTEN__) || defined(HELL2K_HAS_GLES)
    std::cout << "[pspweb] GL renderer: " << reinterpret_cast<const char *>(glGetString(GL_RENDERER)) << "\n";
#endif
    return true;
}

// Runs one guest frame; returns false when done.
bool step(double budget_ms) {
    auto &s = g_session;
    if (!s.running) return false;
    s.running = s.kernel->frame(budget_ms);
    if (s.running && s.runtime) {
        (void)s.wtf_hooks.step_system_menu_shortcut(s.runtime->memory());
#if defined(__EMSCRIPTEN__)
        if ((s.overlay_poll_frames++ % 15) == 0) {
            const std::string &ov = s.wtf_hooks.detect_active_overlay_id(s.runtime->memory());
            if (ov != s.last_overlay_id) {
                s.last_overlay_id = ov;
                EM_ASM({ if (Module.pspOverlayChanged) Module.pspOverlayChanged(UTF8ToString($0)); }, ov.c_str());
            }
        }
#endif
    }
    bool banner_active = s.wtf_hooks.step_unavailable_banner(*s.kernel, s.banner_rgba, s.banner_w, s.banner_h);
#if defined(__EMSCRIPTEN__)
    int banner_tick = 0;
    if (!banner_active && s.kernel->is_savedata_banner_active(banner_tick)) {
        hell2k::WtfHooks::render_savedata_banner(banner_tick, s.banner_rgba, s.banner_w, s.banner_h);
        banner_active = true;
    }
#endif
    if (s.use_gl) {
        if (banner_active) {
            auto copy = s.banner_rgba;
            const int bw = s.banner_w, bh = s.banner_h;
            s.kernel->ge_worker().post([copy = std::move(copy), bw, bh] {
                if (auto *gl = g_session.gl.get()) gl->set_top_banner(copy.data(), bw, bh);
            });
        } else if (s.banner_was_active) {
            s.kernel->ge_worker().post([] {
                if (auto *gl = g_session.gl.get()) gl->set_top_banner(nullptr, 0, 0);
            });
        }
        s.banner_was_active = banner_active;
        s.kernel->ge_worker().post([] {
            if (auto *gl = g_session.gl.get()) gl->next_frame();
        });
    } else {
        s.kernel->read_framebuffer(s.rgba.data());
        if (banner_active)
            hell2k::WtfHooks::composite_banner(s.rgba.data(), s.banner_rgba.data(), s.banner_h);
    }
    if (!s.running) std::cout << "[pspweb] guest stopped: " << s.kernel->halt_reason() << "\n";
    return s.running;
}

// Queues drawing the displayed framebuffer with GL into `fbo` (0 = the canvas),
// after the GE work queued so far.
void present_gl(GLuint fbo) {
    auto &s = g_session;
    const auto &d = s.kernel->display();
    auto &worker = s.kernel->ge_worker();
    worker.post([&worker, fb = d.framebuffer, stride = d.stride, format = d.format, fbo] {
        auto *gl = g_session.gl.get();
        if (gl == nullptr) return;
        const int scale = gl->render_scale();
        gl->present(fb, stride, format, fbo, static_cast<int>(kWidth) * scale, static_cast<int>(kHeight) * scale);
        worker.mark_presented();
    });
}

// Runs on the thread with the GL context: sets up the GL renderer.
bool enable_gl_here() {
    if (!enable_gl()) return false;
    g_session.max_scale = g_session.gl->max_render_scale();
    g_session.gl_ready.store(true);
    return true;
}

void write_ppm(const std::string &path, const std::vector<std::uint8_t> &rgba, std::uint32_t width, std::uint32_t height) {
    std::ofstream out(path, std::ios::binary);
    out << "P6\n" << width << " " << height << "\n255\n";
    for (std::uint32_t i = 0; i < width * height; ++i) out.write(reinterpret_cast<const char *>(&rgba[i * 4u]), 3);
}

// Size of the presented picture: the PSP screen times the internal scale.
int out_width() { return static_cast<int>(kWidth) * g_session.scale.load(); }
int out_height() { return static_cast<int>(kHeight) * g_session.scale.load(); }

} // namespace

#if defined(__EMSCRIPTEN__)

namespace {
double g_last_frame_ms = 0.0;

// ?profile in the page URL sets PSPWEB_FRAME_PROFILE: a breakdown of each
// game frame is shown in the status bar every 60 frames.
struct WebProfile {
    bool enabled = std::getenv("PSPWEB_FRAME_PROFILE") != nullptr;
    int frames = 0, steps = 0;
    double step_ms = 0.0, ge_busy_from = 0.0, ge_wait_from = 0.0, gl_from = 0.0;
} g_web_profile;

void report_web_profile() {
    auto &p = g_web_profile;
    if (!p.enabled || ++p.frames < 60) return;
    auto &s = g_session;
    auto &worker = s.kernel->ge_worker();
    const double steps = std::max(p.steps, 1);
    const double ge_ms = (worker.busy_ms() - p.ge_busy_from) / steps;
    const double wait_ms = (s.kernel->ge_wait_ms() - p.ge_wait_from) / steps;
    const bool ready = s.gl_ready.load();
    const double gl_ms = ready ? s.gl->flush_ms() / steps : 0.0;
    // With a GE thread the guest's own time excludes waiting for it; without
    // one the GE runs inside the guest's time.
    const double game_ms = p.step_ms / steps - (worker.threaded() ? wait_ms : ge_ms);
    auto &ge = s.kernel->ge();
    const auto js = pspvjit::jit_stats();
    char text[320];
    std::snprintf(text, sizeof text,
                  "game %.1f | GE %.1f%s (GL %.1f) | waiting for GE %.1f | draws %.0f | tris %.0fk | readbacks %.1f | JIT:%s %llub/%lluh",
                  game_ms, ge_ms, worker.threaded() ? " on its own thread" : "", gl_ms, wait_ms,
                  ready ? s.gl->draw_calls() / steps : 0.0, static_cast<double>(ge.stats().triangles) / steps / 1000.0,
                  ready ? s.gl->downloads() / steps : 0.0,
                  pspvjit::jit_enabled() ? js.backend_name : "off",
                  static_cast<unsigned long long>(js.compiled_blocks),
                  static_cast<unsigned long long>(js.jit_hits));
    EM_ASM({ if (Module.pspProfile) Module.pspProfile(UTF8ToString($0)); }, text);
    ge.reset_stats();
    if (ready) s.gl->reset_counters();
    p = WebProfile{};
    p.ge_busy_from = worker.busy_ms();
    p.ge_wait_from = s.kernel->ge_wait_ms();
}

void set_drawing(bool enabled) {
    static bool current = true;
    if (current == enabled) return;
    current = enabled;
    g_session.kernel->ge_worker().post([enabled] { g_session.kernel->ge().set_drawing(enabled); });
}

// Runs as many guest frames as fit in one browser frame, like the SDL app does while skipping the intro.
// Drawing is most of a frame's cost, so only 2 frames in 16 are drawn (2, because the game may use two buffers).
// The skip counts frames of the intro, so frames that only wait for the disc do not count.
int skip_intro_frames(double start) {
    constexpr double kBatchMs = 40.0, kStepMs = 16.0;
    static unsigned total = 0u;
    auto &s = g_session;
    int frames = 0;
    do {
        set_drawing(total++ % 16u < 2u);
        std::uint32_t buttons = 0u;
        if (!s.kernel->disc_loading()) (void)s.wtf_hooks.step_intro_skip(0u, buttons);
        s.kernel->set_pad(buttons, 128u, 128u);
        ++frames;
        if (!step(kStepMs)) break;
    } while (s.wtf_hooks.is_skipping_intro() && !s.kernel->disc_loading() && emscripten_get_now() - start < kBatchMs);
    return frames;
}

void web_frame() {
    auto &s = g_session;
    auto &worker = s.kernel->ge_worker();
    // Advance the guest at the PSP's 59.94 Hz regardless of the display rate.
    const double now = emscripten_get_now();
    static double ge_busy_last = 0.0, ge_wait_last = 0.0;
    if (g_last_frame_ms == 0.0) g_last_frame_ms = now - 16.683;
    int frames = 0;
    if (s.wtf_hooks.is_skipping_intro()) {
        frames = skip_intro_frames(now);
        g_last_frame_ms = emscripten_get_now();
    }
    if (!s.wtf_hooks.is_skipping_intro()) set_drawing(true);
    while (now - g_last_frame_ms >= 16.683 && frames < 2) {
        g_last_frame_ms += 16.683;
        step(12.0);
        ++frames;
    }
    g_web_profile.steps += frames;
    if (now - g_last_frame_ms > 100.0) g_last_frame_ms = now;
    if (frames == 0) return;
    const double stepped = emscripten_get_now();
    g_web_profile.step_ms += stepped - now;
    if (s.use_gl) {
        present_gl(0);
        report_web_profile();
        // The frame's cost is whichever thread was busier: the guest (not
        // counting time spent waiting for the GE) or the GE.
        const double ge_busy = worker.busy_ms(), ge_wait = s.kernel->ge_wait_ms();
        double cost = stepped - now - (ge_wait - ge_wait_last);
        if (worker.threaded()) cost = std::max(cost, ge_busy - ge_busy_last);
        ge_busy_last = ge_busy;
        ge_wait_last = ge_wait;
        EM_ASM({ if (Module.pspFrame) Module.pspFrame($0, $1); }, cost, frames);
    } else {
        EM_ASM({ if (Module.pspPresent) Module.pspPresent(HEAPU8.subarray($0, $0 + $1 * $2 * 4), $1, $2); },
               s.rgba.data(), kWidth, kHeight);
    }
    if (!s.running) {
        EM_ASM({ if (Module.pspStatus) Module.pspStatus(UTF8ToString($0)); }, s.kernel->halt_reason().c_str());
    }
}
} // namespace

// Sets the internal resolution (1..4 times 480x272) and resizes the canvas.
// Returns the scale that will be used, or 0 while the GL renderer is not up yet.
extern "C" EMSCRIPTEN_KEEPALIVE int pspweb_set_render_scale(int scale) {
    auto &s = g_session;
    if (!s.gl_ready.load()) return 0;
    scale = std::clamp(scale, 1, s.max_scale);
    s.kernel->ge_worker().post([scale] {
        auto *gl = g_session.gl.get();
        const int used = gl->set_render_scale(scale);
        emscripten_set_canvas_element_size("#canvas", static_cast<int>(kWidth) * used, static_cast<int>(kHeight) * used);
        g_session.scale.store(used);
    });
    return scale;
}

// Mixed audio goes to the page, which plays it through Web Audio.
void web_audio_sink(const std::int16_t *samples, std::uint32_t frames) {
    if (g_session.wtf_hooks.is_skipping_intro()) return; // faster than real time
    EM_ASM({ if (Module.pspAudio) Module.pspAudio(HEAP16.subarray($0 >> 1, ($0 >> 1) + $1 * 2)); }, samples, frames);
}

extern "C" EMSCRIPTEN_KEEPALIVE void pspweb_set_extra_options(int skip_intro, int debug_mode, int jit_enabled) {
    pspvjit::set_jit_enabled(jit_enabled != 0);
    auto &hooks = g_session.wtf_hooks;
    // Not set_config(): it would start the intro skip again, which presses Cross during the game.
    hooks.set_skip_intro(skip_intro != 0);
    hooks.set_debug_mode((debug_mode != 0) || (g_session.runtime && hooks.config().debug_mode));
    if (hooks.config().debug_mode && g_session.runtime) {
        (void)g_session.wtf_hooks.apply_debug_patches(g_session.runtime->memory());
    }
}

extern "C" EMSCRIPTEN_KEEPALIVE void pspweb_set_pad(std::uint32_t buttons, std::uint32_t lx, std::uint32_t ly) {
    if (!g_session.kernel) return;
    if (g_session.runtime) {
        if (g_session.wtf_hooks.is_skipping_intro()) {
            if (buttons == 0u) return; // web_frame() drives the pad
            std::uint32_t none = 0u;
            (void)g_session.wtf_hooks.step_intro_skip(buttons, none); // any button ends the skip
        }
        (void)g_session.wtf_hooks.filter_system_menu_input(g_session.runtime->memory(), buttons);
        if (g_session.wtf_hooks.consume_config_changed()) {
            const int sc = std::clamp(g_session.wtf_hooks.config().render_scale, 1, 4);
            (void)pspweb_set_render_scale(sc);
            g_session.kernel->ge().invalidate_textures();
            g_session.kernel->ge_worker().post([] {
                if (auto *gl = g_session.gl.get()) gl->invalidate_textures();
            });
        }
        if (g_session.wtf_hooks.consume_save_sync_requested()) {
            EM_ASM({ if (window.hell2kOpenMemoryCard) window.hell2kOpenMemoryCard(); });
        }
    }
    g_session.kernel->set_pad(buttons, static_cast<std::uint8_t>(lx), static_cast<std::uint8_t>(ly));
}

extern "C" EMSCRIPTEN_KEEPALIVE void pspweb_save_choice(int index) {
    if (g_session.kernel) g_session.kernel->savedata_choose(index);
}

namespace {
// Creates the WebGL2 context on the calling thread (the GE thread when there
// is one: the canvas has been handed to it) and the GL renderer.
void init_web_gl(bool threaded) {
    EmscriptenWebGLContextAttributes attributes;
    emscripten_webgl_init_context_attributes(&attributes);
    attributes.majorVersion = 2;
    attributes.minorVersion = 0;
    attributes.alpha = false;
    attributes.depth = false;
    attributes.stencil = false;
    attributes.antialias = false;
    attributes.preserveDrawingBuffer = false;
    if (threaded) attributes.proxyContextToMainThread = EMSCRIPTEN_WEBGL_CONTEXT_PROXY_DISALLOW;
    const EMSCRIPTEN_WEBGL_CONTEXT_HANDLE context = emscripten_webgl_create_context("#canvas", &attributes);
    if (context <= 0) {
        std::cerr << "[pspweb] WebGL2 is not available, using software rendering\n";
        return;
    }
    emscripten_webgl_make_context_current(context);
    enable_gl_here();
}
} // namespace

extern "C" EMSCRIPTEN_KEEPALIVE int hell2k_start_web() {
    if (g_session.running) return 1;
    const bool jit_on = EM_ASM_INT({
        if (/[?&]jit=0(&|$)/.test(location.search)) return 0;
        if (/[?&]jit=1(&|$)/.test(location.search)) return 1;
        try {
            var p = JSON.parse(localStorage.getItem('hell2k-settings') || '{}') || {};
            if (typeof p.enableJit === 'boolean') return p.enableJit ? 1 : 0;
        } catch (e) {}
        return 1;
    }) != 0;
    const bool skip_intro = EM_ASM_INT({
        try {
            var p = JSON.parse(localStorage.getItem('hell2k-settings') || '{}') || {};
            return p.skipIntro ? 1 : 0;
        } catch (e) { return 0; }
    }) != 0;
    const bool debug_mode = EM_ASM_INT({
        try {
            var p = JSON.parse(localStorage.getItem('hell2k-settings') || '{}') || {};
            return p.debugMode ? 1 : 0;
        } catch (e) { return 0; }
    }) != 0;
    pspvjit::set_jit_enabled(jit_on);
    hell2k::WtfConfig wcfg{};
    wcfg.skip_intro = skip_intro;
    wcfg.debug_mode = debug_mode;
    g_session.wtf_hooks.set_config(wcfg);
    std::cout << "[pspvjit] version=" << pspvjit::version() << " backend=" << pspvjit::jit_stats().backend_name
              << " enabled=" << (pspvjit::jit_enabled() ? "on" : "off") << "\n";
    const bool streamed = std::ifstream("/game/disc.manifest").good();
    // The page keeps ms0 in a browser database named after this path, on an origin shared with other sites.
    const std::string ms0_root = debug_mode ? "/hell2k/ms0_debug" : "/hell2k/ms0";
    if (!start_session("/game/EBOOT.BIN", "/game/disc", ms0_root, PSPWEB_GUEST_PATH,
                       streamed ? "/game/disc.manifest" : "", "disc"))
        return 0;
    g_session.kernel->set_savedata_boot_hold_frames(skip_intro ? 0 : 210);
    g_session.kernel->set_savedata_observer([](std::uint32_t addr, std::uint32_t size, bool is_load) {
        if (!g_session.runtime) return;
        g_session.wtf_hooks.on_savedata_access(g_session.runtime->memory(), addr, size, is_load);
        if (g_session.wtf_hooks.config().debug_mode) {
            (void)g_session.wtf_hooks.apply_debug_patches(g_session.runtime->memory());
        }
    });
    // The GE gets a thread of its own (with the canvas) unless ?threads=0, Firefox
    // (where OffscreenCanvas worker compositing throttles to ~24 FPS; override with ?threads=1),
    // or the browser cannot draw WebGL2 on an OffscreenCanvas.
    const bool threaded = EM_ASM_INT({
        if (/[?&]threads=1(&|$)/.test(location.search)) return 1;
        if (/[?&]threads=0(&|$)/.test(location.search)) return 0;
        if (navigator.userAgent.indexOf('Firefox/') !== -1) return 0;
        try {
            return typeof OffscreenCanvas != 'undefined' && !!new OffscreenCanvas(1, 1).getContext('webgl2') ? 1 : 0;
        } catch (e) {
            return 0;
        }
    }) != 0;
    g_session.use_gl = true;
    if (threaded) {
        g_session.kernel->ge_worker().start([] { init_web_gl(true); }, "#canvas");
    } else {
        init_web_gl(false);
    }
    std::cout << "[pspweb] GE " << (g_session.kernel->ge_worker().threaded() ? "on its own thread" : "on the main thread") << "\n";
    g_session.kernel->set_audio_sink(&web_audio_sink);
    EM_ASM({ if (Module.pspStatus) Module.pspStatus("running"); });
    emscripten_set_main_loop(web_frame, 0, false);
    return 1;
}

int main() {
#ifdef HELL2K_VERSION
    std::cerr << "[hell2k] version v" << HELL2K_VERSION << "\n";
    EM_ASM({ if (Module.pspVersion) Module.pspVersion("v" + UTF8ToString($0)); }, HELL2K_VERSION);
#endif
    const bool preloaded = std::ifstream("/game/EBOOT.BIN").good();
    EM_ASM({
        if ($0) {
            if (Module.pspReadyToPlay) Module.pspReadyToPlay();
        } else if (Module.pspNeedIso) {
            Module.pspNeedIso();
        }
    }, preloaded);
    return 0;
}

#else

namespace {
#if defined(HELL2K_HAS_GLES)
// Headless GL ES 3 context (Mesa surfaceless platform) for testing the GL path.
bool create_headless_gl() {
    auto get_display = reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(eglGetProcAddress("eglGetPlatformDisplayEXT"));
    EGLDisplay display = get_display != nullptr
        ? get_display(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr)
        : eglGetDisplay(EGL_DEFAULT_DISPLAY);
    EGLint major = 0, minor = 0;
    if (display == EGL_NO_DISPLAY || !eglInitialize(display, &major, &minor)) {
        std::cerr << "[pspweb] EGL initialisation failed\n";
        return false;
    }
    eglBindAPI(EGL_OPENGL_ES_API);
    const EGLint config_attributes[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_NONE};
    EGLConfig config = nullptr;
    EGLint count = 0;
    eglChooseConfig(display, config_attributes, &config, 1, &count);
    const EGLint context_attributes[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_NONE};
    EGLContext context = eglCreateContext(display, count > 0 ? config : EGL_NO_CONFIG_KHR, EGL_NO_CONTEXT, context_attributes);
    if (context == EGL_NO_CONTEXT || !eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, context)) {
        std::cerr << "[pspweb] EGL context creation failed (0x" << std::hex << eglGetError() << std::dec << ")\n";
        return false;
    }
    return true;
}
#else
bool create_headless_gl() { return false; }
#endif

// Dumps are GL captures at the internal scale, or the guest framebuffer.
std::uint32_t capture_width() { return g_session.gl ? static_cast<std::uint32_t>(out_width()) : kWidth; }
std::uint32_t capture_height() { return g_session.gl ? static_cast<std::uint32_t>(out_height()) : kHeight; }

// --wav: everything the game plays, written out at the end.
std::vector<std::int16_t> g_wav;
void wav_sink(const std::int16_t *samples, std::uint32_t frames) { g_wav.insert(g_wav.end(), samples, samples + frames * 2u); }

void write_wav(const std::string &path) {
    std::ofstream out(path, std::ios::binary);
    auto u32 = [&](std::uint32_t v) { out.write(reinterpret_cast<const char *>(&v), 4); };
    auto u16 = [&](std::uint16_t v) { out.write(reinterpret_cast<const char *>(&v), 2); };
    const auto bytes = static_cast<std::uint32_t>(g_wav.size() * 2u);
    out.write("RIFF", 4); u32(36u + bytes); out.write("WAVEfmt ", 8);
    u32(16u); u16(1u); u16(2u); u32(44100u); u32(44100u * 4u); u16(4u); u16(16u);
    out.write("data", 4); u32(bytes);
    out.write(reinterpret_cast<const char *>(g_wav.data()), bytes);
}

// Presents with GL and reads the result back into session.rgba (top row first).
void capture_gl() {
#if defined(HELL2K_HAS_GLES)
    auto &s = g_session;
    if (!s.gl) return;
    present_gl(s.out_fbo);
    s.kernel->ge_worker().call([] {
        auto &session = g_session;
        const auto width = static_cast<std::uint32_t>(out_width()), height = static_cast<std::uint32_t>(out_height());
        std::vector<std::uint8_t> pixels(width * height * 4u);
        glBindFramebuffer(GL_FRAMEBUFFER, session.out_fbo);
        glReadPixels(0, 0, static_cast<GLsizei>(width), static_cast<GLsizei>(height), GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        session.rgba.resize(width * height * 4u);
        for (std::uint32_t y = 0; y < height; ++y)
            std::memcpy(&session.rgba[y * width * 4u], &pixels[(height - 1u - y) * width * 4u], width * 4u);
    });
#endif
}

// Runs on the GE thread: headless GL context, renderer and capture target.
void init_native_gl() {
#if defined(HELL2K_HAS_GLES)
    auto &s = g_session;
    if (!create_headless_gl() || !enable_gl_here()) return;
    s.scale.store(s.gl->set_render_scale(s.scale.load()));
    glGenTextures(1, &s.out_texture);
    glBindTexture(GL_TEXTURE_2D, s.out_texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, out_width(), out_height(), 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glGenFramebuffers(1, &s.out_fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, s.out_fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, s.out_texture, 0);
#endif
}
} // namespace

int main(int argc, char **argv) {
    if (argc < 2) {
        std::cerr << "usage: " << argv[0] << " <module.prx|EBOOT.ELF> [--disc dir] [--ms dir] [--frames n]"
                  << " [--dump out.ppm]\n";
        return 2;
    }
    std::string disc = ".", memstick = ".", dump = "frame.ppm", wav;
    int frames = 600, dump_every = 0;
    std::string manifest;
    bool use_gl = false, threads = true;
    struct Press { int frame, length; std::uint32_t buttons; };
    std::vector<Press> presses; // --press frame:buttons_hex:length
    struct Stick { int frame, length, x, y; };
    std::vector<Stick> sticks;  // --stick frame:x,y:length (0..255, 128 = centre)
    for (int i = 2; i < argc; ) {
        const std::string flag = argv[i];
        if (flag == "--no-jit") { pspvjit::set_jit_enabled(false); i += 1; continue; }
        if (flag == "--jit") { pspvjit::set_jit_enabled(true); i += 1; continue; }
        if (i + 1 >= argc) break;
        if (flag == "--disc") disc = argv[i + 1];
        else if (flag == "--ms") memstick = argv[i + 1];
        else if (flag == "--frames") frames = std::stoi(argv[i + 1]);
        else if (flag == "--dump") dump = argv[i + 1];
        else if (flag == "--dump-every") dump_every = std::stoi(argv[i + 1]);
        else if (flag == "--webfs") manifest = argv[i + 1];
        else if (flag == "--gl") use_gl = std::string(argv[i + 1]) != "0";
        else if (flag == "--scale") g_session.scale.store(std::stoi(argv[i + 1]));
        else if (flag == "--threads") threads = std::string(argv[i + 1]) != "0";
        else if (flag == "--wav") wav = argv[i + 1];
        else if (flag == "--press") {
            const std::string spec = argv[i + 1];
            const auto a = spec.find(':'), b = spec.rfind(':');
            presses.push_back({std::stoi(spec.substr(0, a)), std::stoi(spec.substr(b + 1u)),
                               static_cast<std::uint32_t>(std::stoul(spec.substr(a + 1u, b - a - 1u), nullptr, 16))});
        } else if (flag == "--stick") {
            const std::string spec = argv[i + 1];
            const auto a = spec.find(':'), comma = spec.find(','), b = spec.rfind(':');
            sticks.push_back({std::stoi(spec.substr(0, a)), std::stoi(spec.substr(b + 1u)),
                              std::stoi(spec.substr(a + 1u, comma - a - 1u)), std::stoi(spec.substr(comma + 1u, b - comma - 1u))});
        }
        i += 2;
    }
    try {
        if (!start_session(argv[1], disc, memstick, PSPWEB_GUEST_PATH, manifest, disc)) return 1;
        if (!wav.empty()) g_session.kernel->set_audio_sink(&wav_sink);
        if (use_gl) {
            g_session.use_gl = true;
            // The GE (and its GL context) gets a thread of its own unless --threads 0.
            if (threads) g_session.kernel->ge_worker().start(&init_native_gl);
            else init_native_gl();
            std::cout << "[pspweb] GE " << (g_session.kernel->ge_worker().threaded() ? "on its own thread" : "on the main thread") << "\n";
        }
        // Watchdog: reports where the guest spins when no frame completes for 5 s.
        static std::atomic<int> progress{0};
        std::thread([] {
            int last = -1;
            for (;;) {
                std::this_thread::sleep_for(std::chrono::seconds(5));
                const int now = progress.load();
                if (now == last) {
                    const auto &c = g_session.runtime->cpu();
                    std::cerr << "[watchdog] no frame for 5 s: dispatch=0x" << std::hex << psprecomp::runtime_dispatch_pc()
                              << " thread=" << std::dec << psprecomp::runtime_thread_name() << std::hex
                              << " ra=0x" << c.gpr[31] << " sp=0x" << c.gpr[29] << " v0=0x" << c.gpr[2]
                              << " a0=0x" << c.gpr[4] << " a1=0x" << c.gpr[5] << " s0=0x" << c.gpr[16]
                              << " s1=0x" << c.gpr[17] << std::dec << std::endl;
                }
                last = now;
            }
        }).detach();
        int frame = 0;
        auto window_start = std::chrono::steady_clock::now();
        std::uint64_t last_flips = 0;
        while (frame < frames) {
            std::uint32_t buttons = 0u;
            for (const auto &p : presses)
                if (frame >= p.frame && frame < p.frame + p.length) buttons |= p.buttons;
            int lx = 128, ly = 128;
            for (const auto &s : sticks)
                if (frame >= s.frame && frame < s.frame + s.length) lx = s.x, ly = s.y;
            if (g_session.runtime) {
                (void)g_session.wtf_hooks.filter_system_menu_input(g_session.runtime->memory(), buttons);
                if (g_session.wtf_hooks.consume_config_changed()) {
                    g_session.kernel->ge().invalidate_textures();
                    if (g_session.gl) g_session.gl->invalidate_textures();
                }
                if (g_session.wtf_hooks.consume_save_sync_requested()) {
#ifdef __EMSCRIPTEN__
                    EM_ASM({
                        if (window.hell2kOpenMemoryCard) window.hell2kOpenMemoryCard();
                    });
#endif
                }
            }
            g_session.kernel->set_pad(buttons, static_cast<std::uint8_t>(lx), static_cast<std::uint8_t>(ly));
            if (!step(50.0)) break;
            ++frame;
            progress.store(frame);
            const auto &ge = g_session.kernel->ge().stats();
            if (frame % 60 == 0) {
                std::cout << "[frame " << frame << "] fb=0x" << std::hex << g_session.kernel->display().framebuffer
                          << std::dec << " ge lists=" << ge.lists << " prims=" << ge.prims << " tris=" << ge.triangles
                          << " culled=" << ge.culled
                          << " sprites=" << ge.sprites << " pixels=" << ge.pixels << " transfers=" << ge.transfers
                          << " flips=" << g_session.kernel->display().flips - last_flips
                          << " ge_ms/frame=" << ge.nanoseconds / 60000000.0
                          << " frame_ms=" << std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - window_start).count() / 60.0 << "\n";
                window_start = std::chrono::steady_clock::now();
                last_flips = g_session.kernel->display().flips;
                g_session.kernel->ge().reset_stats();
                if (g_session.gl) {
                    std::cout << "[frame " << frame << "] gl draw calls/frame=" << g_session.gl->draw_calls() / 60.0
                              << " downloads/frame=" << g_session.gl->downloads() / 60.0
                              << " uploads/frame=" << g_session.gl->uploads() / 60.0
                              << " upload_kpx/frame=" << g_session.gl->upload_pixels() / 60.0 / 1000.0 << "\n";
                    const auto &p = g_session.gl->passes();
                    std::cout << "[frame " << frame << "] gl passes/frame: alpha=" << p.alpha_resolves / 60.0
                              << " stencil=" << p.stencil_resolves / 60.0 << " reinterpret=" << p.reinterprets / 60.0
                              << " feedback=" << p.feedback_copies / 60.0 << " blits=" << p.blits / 60.0
                              << " extra_mpx=" << p.pixels / 60.0 / 1e6 << "\n";
                    g_session.gl->reset_passes();
                    if (frame >= 900 && std::getenv("PSPWEB_GE_PROFILE") != nullptr) g_session.gl->report_targets();
                    g_session.gl->reset_counters();
                }
                if (frame >= 900) pspweb::Ge::report_targets();
            }
            if (dump_every > 0 && frame % dump_every == 0) {
                capture_gl();
                write_ppm(dump + "." + std::to_string(frame) + ".ppm", g_session.rgba, capture_width(), capture_height());
            }
        }
        std::cout << "[pspweb] ran " << frame << " frames, vcount=" << g_session.kernel->display().vcount
                  << ", framebuffer=0x" << std::hex << g_session.kernel->display().framebuffer << std::dec << "\n";
        const auto js = pspvjit::jit_stats();
        std::cout << "[pspvjit] version=" << pspvjit::version() << " backend=" << js.backend_name
                  << " enabled=" << (pspvjit::jit_enabled() ? "on" : "off")
                  << " compiled=" << js.compiled_blocks << " rejected=" << js.rejected_blocks
                  << " hits=" << js.jit_hits << " bailouts=" << js.jit_bailouts
                  << " fallbacks=" << js.interp_fallbacks
                  << " compile_ms=" << js.compile_ms << "\n";
        capture_gl();
        write_ppm(dump, g_session.rgba, capture_width(), capture_height());
        std::cout << "[pspweb] wrote " << dump << "\n";
        if (!wav.empty()) {
            write_wav(wav);
            std::cout << "[pspweb] wrote " << wav << " (" << g_wav.size() / 2u / 44100.0 << " s)\n";
        }
        g_session.kernel->dump_threads();
    } catch (const std::exception &e) {
        std::cerr << "[pspweb] fatal: " << e.what() << "\n";
        return 1;
    }
    return 0;
}

#endif
