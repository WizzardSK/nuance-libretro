// NuanceResurrection libretro core
// Wraps the NUON emulator for use in RetroArch

#include "libretro.h"
#include "basetypes.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <sys/stat.h>
#include <unistd.h>
#include "gl_headers.h"
// GL/gl.h not needed; the header above already brings in every entry point
// this file calls, whether that is GLEW on the desktop or the platform's own
// GLES headers.
#include <mutex>
#include <cstdarg>
#ifdef _WIN32
#include <direct.h>     // _mkdir
#include <windows.h>    // GetModuleHandleEx / GetModuleFileName
#else
#include <dlfcn.h>      // dladdr / Dl_info
#endif

#include "byteswap.h"
#include "Utility.h"
#include "comm.h"
#include "audio.h"
#include "mpe.h"
#include "NuonEnvironment.h"
#include "NuonMemoryMap.h"
#include "joystick.h"
#include "video.h"
#include "ExecuteMEM.h"
#include "timer.h"
#include "Bios.h"
#include "archive.h"

// GLWindow stubs for libretro (no windowing needed)
#include "GLWindow.h"
GLWindow::GLWindow() : bFullScreen(false), bVisible(false), keyDownHandler(nullptr), keyUpHandler(nullptr),
    paintHandler(nullptr), resizeHandler(nullptr), applyControllerState(nullptr), inputManager(nullptr),
    clientWidth(720), clientHeight(480), x(0), y(0), width(720), height(480),
    fullScreenWidth(1920), fullScreenHeight(1080), hInstance(nullptr), hWnd(nullptr), hDC(nullptr), hRC(nullptr),
    windowStyle(0), windowExtendedStyle(0), fullScreenWindowStyle(0), fullScreenWindowExtendedStyle(0),
    threadHandle(0), threadID(0), restoreWidth(720), restoreHeight(480), restoreX(0), restoreY(0) {}
GLWindow::~GLWindow() {}
void GLWindow::UpdateRestoreValues() {}
void GLWindow::ToggleFullscreen() {}
bool GLWindow::ChangeScreenResolution(int,int) { return false; }
bool GLWindow::CreateWindowGL() { return false; }
void GLWindow::CleanUp() {}
bool GLWindow::RegisterWindowClass() { return false; }
bool GLWindow::Create() { return false; }
void GLWindow::MessagePump() {}
void GLWindow::OnResize(int,int) {}
unsigned GLWindow::GLWindowMain(void*) { return 0; }
GLWindow display;

// Globals
NuonEnvironment nuonEnv;
bool bQuit = false;
bool bRun = false;
std::string g_ISOPath;
std::string g_ISOPrefix;

extern ControllerData *controller;
extern VidChannel structMainChannel, structOverlayChannel;
extern bool bOverlayChannelActive, bMainChannelActive;
extern vidTexInfo videoTexInfo;

// Libretro callbacks
static retro_environment_t environ_cb;
static retro_video_refresh_t video_cb;
static retro_audio_sample_batch_t audio_batch_cb;
static retro_input_poll_t input_poll_cb;
static retro_input_state_t input_state_cb;
static retro_hw_render_callback hw_render;

static bool gl_initialized = false;
static bool game_loaded = false;

// Audio buffer
#define AUDIO_BUFFER_SIZE 4096
static int16_t audio_buffer[AUDIO_BUFFER_SIZE];

// Software framebuffer fallback
#define FB_WIDTH 720
#define FB_HEIGHT 480
static uint32_t framebuffer[FB_WIDTH * FB_HEIGHT];

// Into the frontend's log when it has one - stderr goes nowhere for a
// RetroArch started from a Windows desktop, so a report from there carried
// none of these lines - and to stderr otherwise.
static retro_log_printf_t log_cb = nullptr;

static void log_printf(const char* fmt, ...) {
    char line[2048];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    if (log_cb)
        log_cb(RETRO_LOG_INFO, "%s", line);
    else
        fputs(line, stderr);
}

// For the rest of the core: a shader that does not compile, and the like.
void libretro_log_info(const char* text)
{
    log_printf("libretro: %s\n", text);
}

void libretro_log_message(const char* caption, const char* text)
{
    if (log_cb)
        log_cb(RETRO_LOG_ERROR, "libretro: %s: %s\n", caption ? caption : "message", text ? text : "");
    else
        fprintf(stderr, "[%s] %s\n", caption ? caption : "message", text ? text : "");
}

// Stub functions needed by other modules
void StopEmulation(int) { bRun = false; }

// InputManager stubs for libretro (input handled by retro_input_state)
#include "InputManager.h"
InputManager::~InputManager() {}
InputManager* InputManager::Create() { return nullptr; }
bool InputManager::StrToInputType(const char* str, InputType* type) {
    if (!strcasecmp("KEY", str)) { *type = KEY; return true; }
    if (!strcasecmp("JOYBUT", str)) { *type = JOYBUT; return true; }
    if (!strcasecmp("JOYAXIS", str)) { *type = JOYAXIS; return true; }
    if (!strcasecmp("JOYPOV", str)) { *type = JOYPOV; return true; }
    return false;
}
const char* InputManager::InputTypeToStr(InputType type) {
    switch (type) { case KEY: return "KEY"; case JOYBUT: return "JOYBUT"; case JOYAXIS: return "JOYAXIS"; case JOYPOV: return "JOYPOV"; default: return ""; }
}

static void ApplyControllerState(unsigned int controllerIdx, uint16 buttons)
{
    if (controller)
        controller[controllerIdx].buttons = SwapBytes(buttons);
}

static uint16 GetInputButtons()
{
    uint16 buttons = 0;
    if (input_state_cb(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_UP))    buttons |= CTRLR_DPAD_UP;
    if (input_state_cb(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_DOWN))  buttons |= CTRLR_DPAD_DOWN;
    if (input_state_cb(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_LEFT))  buttons |= CTRLR_DPAD_LEFT;
    if (input_state_cb(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_RIGHT)) buttons |= CTRLR_DPAD_RIGHT;
    if (input_state_cb(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_A))     buttons |= CTRLR_BUTTON_A;
    if (input_state_cb(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_B))     buttons |= CTRLR_BUTTON_B;
    if (input_state_cb(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_START)) buttons |= CTRLR_BUTTON_START;
    if (input_state_cb(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_SELECT))buttons |= CTRLR_BUTTON_NUON;
    if (input_state_cb(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L))     buttons |= CTRLR_BUTTON_L;
    if (input_state_cb(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R))     buttons |= CTRLR_BUTTON_R;
    if (input_state_cb(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_X))     buttons |= CTRLR_BUTTON_C_UP;
    if (input_state_cb(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_Y))     buttons |= CTRLR_BUTTON_C_LEFT;
    if (input_state_cb(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L2))    buttons |= CTRLR_BUTTON_C_DOWN;
    if (input_state_cb(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R2))    buttons |= CTRLR_BUTTON_C_RIGHT;
    // testing: NUANCE_AUTOPLAY=<first frame> presses buttons by itself from that
    // frame on, to get through menus into play in unattended runs: Start every
    // 240 frames, A every 60, B every 90, and a d-pad direction held for 45 frames
    // in turn
    static int autoplay_from = -2; static unsigned autoplay_frame = 0;
    if (autoplay_from == -2) { const char* e = getenv("NUANCE_AUTOPLAY"); autoplay_from = e ? atoi(e) : -1; }
    if (autoplay_from >= 0 && (int)(++autoplay_frame) >= autoplay_from) {
        const unsigned f = autoplay_frame - autoplay_from;
        if (f % 240 < 4) buttons |= CTRLR_BUTTON_START;
        if (f % 60 >= 30 && f % 60 < 34) buttons |= CTRLR_BUTTON_A;
        if (f % 90 >= 50 && f % 90 < 54) buttons |= CTRLR_BUTTON_B;
        static const uint16 dirs[6] = { CTRLR_DPAD_UP, CTRLR_DPAD_LEFT, 0, CTRLR_DPAD_RIGHT, CTRLR_DPAD_DOWN, CTRLR_DPAD_RIGHT };
        buttons |= dirs[(f / 45) % 6];
    }
    return buttons;
}

static void context_reset(void)
{
#if defined(NUANCE_GLES)
    log_printf("libretro: GLES context, no loader needed\n");
#else
    glewExperimental = GL_TRUE;
    GLenum glew_err = glewInit();
    // GLEW often reports GLEW_ERROR_NO_GL_VERSION on core/forward-compatible contexts
    // because glGetString(GL_VERSION) is unavailable; the function pointers still load.
    if (glew_err != GLEW_OK && glew_err != 4 /* GLEW_ERROR_NO_GL_VERSION */) {
        log_printf("libretro: glewInit failed: %s\n", glewGetErrorString(glew_err));
        gl_initialized = false;
        return;
    }
    log_printf("libretro: GL context reset OK (GL %s)\n", (const char*)glGetString(GL_VERSION));
#endif

    gl_initialized = true;

    // The GL context was just (re)created. RetroArch can call context_reset more
    // than once per session (e.g. it tears down and rebuilds the GL context on a
    // windowed->fullscreen switch, which happens when its primary video driver is
    // Vulkan). All GL object names from the previous context are now dead, so tell
    // the video module to rebuild its textures/shaders; otherwise it keeps the
    // one-time-init guards set and renders with stale handles -> black screen.
    VideoInvalidateGLState();

    // Init CPU extensions and lookup tables (deferred from retro_load_game)
    static bool tables_initialized = false;
    if (!tables_initialized) {
        init_supported_CPU_extensions();
        GenerateMirrorLookupTable();
        GenerateSaturateColorTables();
        tables_initialized = true;
        log_printf("libretro: tables initialized in context_reset\n");
    }

    // Setup GL state
    glViewport(0, 0, FB_WIDTH, FB_HEIGHT);
#if !defined(NUANCE_GLES)
    // The matrix stack is only still here for the no-shader fallback: the
    // shader path gets the same projection through the u_mvp uniform, and GLES
    // has no fixed-function matrices at all.
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0.0, 1.0, 0.0, 1.0, -1.0, 1.0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
#endif
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glClearColor(0, 0, 0, 1);
}

static void context_destroy(void)
{
    gl_initialized = false;
    // GL objects die with the context; make sure they are rebuilt after the next
    // context_reset rather than reused with stale handles.
    VideoInvalidateGLState();
}

// --- Libretro API ---

void retro_set_environment(retro_environment_t cb)
{
    environ_cb = cb;
    struct retro_log_callback logging;
    if (cb(RETRO_ENVIRONMENT_GET_LOG_INTERFACE, &logging))
        log_cb = logging.log;
    bool no_game = false;
    cb(RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME, &no_game);

    static struct retro_input_descriptor desc[] = {
        { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_UP, "D-Pad Up" },
        { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_DOWN, "D-Pad Down" },
        { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_LEFT, "D-Pad Left" },
        { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_RIGHT, "D-Pad Right" },
        { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_A, "A" },
        { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_B, "B" },
        { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_START, "Start" },
        { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_SELECT, "NUON" },
        { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L, "L Shoulder" },
        { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R, "R Shoulder" },
        { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_X, "C-Up" },
        { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_Y, "C-Left" },
        { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L2, "C-Down" },
        { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R2, "C-Right" },
        { 0, 0, 0, 0, NULL },
    };
    cb(RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS, desc);

    static const struct retro_variable vars[] = {
#if defined(__aarch64__) || defined(_M_ARM64)
        // The a64 dynarec is correct but currently slower than the interpreter,
        // so default it off on ARM and let users opt in.
        { "nuance_jit", "Dynamic recompiler (experimental on ARM); disabled|enabled" },
#else
        { "nuance_jit", "Dynamic recompiler; enabled|disabled" },
#endif
        { "nuance_crt_filter", "CRT filter; enabled|disabled" },
        { NULL, NULL },
    };
    cb(RETRO_ENVIRONMENT_SET_VARIABLES, (void*)vars);
}

// Read the core options and apply them. On a runtime change of the CRT filter,
// invalidate the GL state so the shader is reinstalled on the next frame.
static void update_variables(bool initial)
{
    struct retro_variable var;

    var.key = "nuance_jit";
    var.value = nullptr;
    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
        g_nuanceEnableJIT = (strcmp(var.value, "enabled") == 0);

    var.key = "nuance_crt_filter";
    var.value = nullptr;
    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value) {
        bool crt = (strcmp(var.value, "enabled") == 0);
        if (crt != nuonEnv.bUseCRTshader) {
            nuonEnv.bUseCRTshader = crt;
            if (!initial && gl_initialized)
                VideoInvalidateGLState();
        }
    }
}

void retro_set_video_refresh(retro_video_refresh_t cb) { video_cb = cb; }
void retro_set_audio_sample(retro_audio_sample_t) {}
void retro_set_audio_sample_batch(retro_audio_sample_batch_t cb) { audio_batch_cb = cb; }
void retro_set_input_poll(retro_input_poll_t cb) { input_poll_cb = cb; }
void retro_set_input_state(retro_input_state_t cb) { input_state_cb = cb; }

unsigned retro_api_version(void) { return RETRO_API_VERSION; }

void retro_get_system_info(struct retro_system_info *info)
{
    memset(info, 0, sizeof(*info));
    info->library_name = "Nuance";
    info->library_version = "0.6.7";
    info->valid_extensions = "run|cof|nuon|cd|iso|img|chd";
    info->need_fullpath = true;
    info->block_extract = false; // let RetroArch extract ZIPs for us
}

void retro_get_system_av_info(struct retro_system_av_info *info)
{
    info->geometry.base_width = FB_WIDTH;
    info->geometry.base_height = FB_HEIGHT;
    info->geometry.max_width = FB_WIDTH;
    info->geometry.max_height = FB_HEIGHT;
    info->geometry.aspect_ratio = 4.0f / 3.0f;
    info->timing.fps = VIDEO_HZ;
    info->timing.sample_rate = 32000.0;
}

#if defined(USE_ASMJIT) && (defined(__aarch64__) || defined(_M_ARM64))
extern bool NuanceJit_RunMicroTests(); // src/jit_microtest.cpp
#endif

#if defined(__linux__) && defined(__aarch64__)
#include <signal.h>
#include <ucontext.h>
// testing: on SIGSEGV/SIGBUS/SIGILL print where it happened, whether the PC is
// in an MPE's JIT code cache, the code around it and every MPE's pcexec
static void nuance_crash_handler(int sig, siginfo_t* si, void* ctx)
{
    const ucontext_t* uc = (const ucontext_t*)ctx;
    const uint64 pc = uc->uc_mcontext.pc;
    fprintf(stderr, "CRASH sig=%d addr=%p pc=%llx lr=%llx\n", sig, si->si_addr, (unsigned long long)pc, (unsigned long long)uc->uc_mcontext.regs[30]);
    for (int r = 0; r < 31; r += 4)
        fprintf(stderr, "  x%d=%llx x%d=%llx x%d=%llx x%d=%llx\n", r, (unsigned long long)uc->uc_mcontext.regs[r], r+1, (unsigned long long)(r+1<31?uc->uc_mcontext.regs[r+1]:0), r+2, (unsigned long long)(r+2<31?uc->uc_mcontext.regs[r+2]:0), r+3, (unsigned long long)(r+3<31?uc->uc_mcontext.regs[r+3]:0));
    for (int i = 0; i < 4; ++i) {
        MPE& m = nuonEnv.mpe[i];
        const uint8* b = m.nativeCodeCache.GetBuffer();
        const uint64 used = m.nativeCodeCache.GetUsedCodeBufferSize();
        const bool in = pc >= (uint64)b && pc < (uint64)b + used;
        fprintf(stderr, "  mpe%d pcexec=%08X cache=%p used=%llu %s\n", i, m.pcexec, (const void*)b, (unsigned long long)used, in ? "<- PC IN THIS JIT CACHE" : "");
        if (in) {
            fprintf(stderr, "   regs:");
            for (int r = 0; r < 48; ++r) if (m.reg_union[r]) fprintf(stderr, " %d:%08x", r, m.reg_union[r]);
            fprintf(stderr, "\n   banks:");
            for (int k = 0; k < 16; ++k) fprintf(stderr, " %p", (void*)m.bankPtrTable[k]);
            fprintf(stderr, "\n   mainBus=%p systemBus=%p\n", (void*)nuonEnv.mainBusDRAM, (void*)nuonEnv.systemBusDRAM);
        }
        if (in) {
            // the whole cache to <NUANCE_CRASH>.bin, for objdump -b binary -m aarch64
            char fn[512]; snprintf(fn, sizeof(fn), "%s.bin", getenv("NUANCE_CRASH"));
            if (FILE* f = fopen(fn, "wb")) { fwrite(b, 1, used, f); fclose(f); }
            fprintf(stderr, "    pc offset in cache: 0x%llx, dumped to %s\n", (unsigned long long)(pc - (uint64)b), fn);
            const uint32* w = (const uint32*)((pc - 64) & ~3ull);
            for (int k = 0; k < 32; ++k)
                fprintf(stderr, "    %llx: %08x%s\n", (unsigned long long)(uint64)(w + k), w[k], (uint64)(w + k) == pc ? "  <==" : "");
        }
    }
    fflush(stderr);
    _exit(128 + sig);
}
static void nuance_install_crash_handler()
{
    if (!getenv("NUANCE_CRASH")) return;
    struct sigaction sa; memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = nuance_crash_handler; sa.sa_flags = SA_SIGINFO;
    sigaction(SIGSEGV, &sa, nullptr); sigaction(SIGBUS, &sa, nullptr); sigaction(SIGILL, &sa, nullptr);
}
#else
static void nuance_install_crash_handler() {}
#endif

void retro_init(void)
{
    log_printf("libretro: retro_init start\n");
    nuance_install_crash_handler();
    fflush(stderr);
#if defined(USE_ASMJIT) && (defined(__aarch64__) || defined(_M_ARM64))
    // NUANCE_JITTEST: run the a64 JIT primitive micro-tests and stop, so the
    // emitter can be validated without loading a NUON ROM.
    if (getenv("NUANCE_JITTEST")) {
        bool ok = NuanceJit_RunMicroTests();
        fflush(stderr);
        _exit(ok ? 0 : 1);
    }
#endif
    // Defer heavy init to retro_load_game
    log_printf("libretro: retro_init done\n");
    fflush(stderr);
}

void retro_deinit(void)
{
    log_printf("libretro: retro_deinit\n");
    CleanupArchives();
}

void retro_set_controller_port_device(unsigned, unsigned) {}

void retro_reset(void)
{
    for (int i = 0; i < 4; i++)
        nuonEnv.mpe[i].Reset();
}

static void NuanceBench_Run(); // defined below; self-driven interpreter benchmark

bool retro_load_game(const struct retro_game_info *game)
{
    if (!game || !game->path) return false;

    log_printf("libretro: loading %s\n", game->path); fflush(stderr);

    // Defer CPU init to context_reset to avoid potential issues

    // Request OpenGL context
#if defined(NUANCE_GLES)
    // Android, iOS and tvOS have OpenGL ES and nothing else. Version 3 rather
    // than 2 for one reason: the texture formats. GL_RGBA8, GL_RG8 and GL_RG
    // are what the video buffers are declared with, and ES2 has no sized
    // internal formats and no two-channel one at all.
    hw_render.context_type = RETRO_HW_CONTEXT_OPENGLES3;
#else
    hw_render.context_type = RETRO_HW_CONTEXT_OPENGL;
#endif
    hw_render.context_reset = context_reset;
    hw_render.context_destroy = context_destroy;
    hw_render.depth = false;
    hw_render.stencil = false;
    hw_render.bottom_left_origin = true;
    hw_render.version_major = 2;
    hw_render.version_minor = 1;
    hw_render.cache_context = true;

    log_printf("libretro: requesting HW render...\n"); fflush(stderr);
    if (!environ_cb(RETRO_ENVIRONMENT_SET_HW_RENDER, &hw_render)) {
        log_printf("libretro: HW render not available, using software\n"); fflush(stderr);
    } else {
        log_printf("libretro: HW render OK\n"); fflush(stderr);
    }

    // Find game file
    log_printf("libretro: ResolveGameFile(%s)...\n", game->path); fflush(stderr);
    std::string gamePath = ResolveGameFile(game->path);
    log_printf("libretro: ResolveGameFile returned: '%s'\n", gamePath.c_str()); fflush(stderr);
    if (gamePath.empty()) {
        log_printf("libretro: cannot find NUON game in %s\n", game->path);
        return false;
    }

    log_printf("libretro: game file found: %s\n", gamePath.c_str()); fflush(stderr);

    // Initialize emulator
    // Find bios files - check system directory BEFORE Init (bios.cof is loaded during Init)
    const char* sysDir = nullptr;
    environ_cb(RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY, &sysDir);
    if (sysDir) {
        std::string biosPath = std::string(sysDir) + "/nuance/bios.cof";
        if (access(biosPath.c_str(), F_OK) == 0) {
            chdir((std::string(sysDir) + "/nuance").c_str());
            log_printf("libretro: bios dir: %s/nuance\n", sysDir); fflush(stderr);
        }
    }
    // Also check build directory (for development)
    if (access("bios.cof", F_OK) != 0) {
        // Try the directory containing the core library
        std::string soDir;
#ifdef _WIN32
        HMODULE hm = nullptr;
        char modPath[MAX_PATH];
        if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                               GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               (LPCSTR)(void*)retro_init, &hm) &&
            GetModuleFileNameA(hm, modPath, sizeof(modPath))) {
            soDir = modPath;
            size_t pos = soDir.find_last_of("/\\");
            if (pos != std::string::npos) soDir = soDir.substr(0, pos);
            else soDir.clear();
        }
#else
        Dl_info dl_info;
        if (dladdr((void*)retro_init, &dl_info) && dl_info.dli_fname) {
            soDir = dl_info.dli_fname;
            size_t pos = soDir.rfind('/');
            if (pos != std::string::npos) soDir = soDir.substr(0, pos);
            else soDir.clear();
        }
#endif
        if (!soDir.empty() && access((soDir + "/bios.cof").c_str(), F_OK) == 0) {
            chdir(soDir.c_str());
            log_printf("libretro: bios dir (from core lib): %s\n", soDir.c_str()); fflush(stderr);
        }
    }

    // Without the BIOS files InitBios() carries on with nothing loaded and
    // the first game crashes (iPad, #84): say which files go where instead
    static const char* const bios_files[] = { "bios.cof", "minibios.cof", "minibiosX.cof" };
    for (const char* f : bios_files) {
        if (access(f, F_OK) != 0) {
            char msg[256];
            snprintf(msg, sizeof(msg),
                     "Nuance: %s is missing. Put bios.cof, minibios.cof and minibiosX.cof in the system folder's nuance/ subfolder.", f);
            log_printf("libretro: %s\n", msg);
            struct retro_message rmsg = { msg, 600 };
            environ_cb(RETRO_ENVIRONMENT_SET_MESSAGE, &rmsg);
            return false;
        }
    }

    log_printf("libretro: nuonEnv.Init()...\n"); fflush(stderr);
    nuonEnv.Init();
    log_printf("libretro: nuonEnv.Init() done\n"); fflush(stderr);

    // Apply core options before the MPEs start running (sets JIT enable + CRT).
    update_variables(true);

    // Load game
    bool ok = nuonEnv.mpe[3].LoadNuonRomFile(gamePath.c_str());
    if (!ok) ok = nuonEnv.mpe[3].LoadCoffFile(gamePath.c_str());
    if (!ok) {
        log_printf("libretro: failed to load %s\n", gamePath.c_str());
        return false;
    }

    nuonEnv.SetDVDBaseFromFileName(gamePath.c_str());
    for(int i=0;i<4;i++) log_printf("libretro: mpe%d inten1=%08X inten2sel=%u intsrc=%08X intctl=%08X mpectl=%08X\n", i, nuonEnv.mpe[i].inten1, nuonEnv.mpe[i].inten2sel, nuonEnv.mpe[i].intsrc, nuonEnv.mpe[i].intctl, nuonEnv.mpe[i].mpectl); fflush(stderr);
    nuonEnv.mpe[3].Go();
    // Process any pending comm requests from BIOS init before starting emulation
    while (nuonEnv.pendingCommRequests) {
        log_printf("libretro: processing %d pending comm requests from init\n", nuonEnv.pendingCommRequests); fflush(stderr);
        DoCommBusController();
    }
    bRun = true;
    game_loaded = true;

    log_printf("libretro: game loaded successfully\n");

    if (getenv("NUANCE_BENCH"))
        NuanceBench_Run(); // self-driven interpreter benchmark; ends the process

    return true;
}

bool retro_load_game_special(unsigned, const struct retro_game_info*, size_t) { return false; }

void retro_unload_game(void)
{
    bRun = false;
    game_loaded = false;
    VideoCleanup();
}

// Self-driven interpreter throughput benchmark. Runs the emulation loop with no
// video output: warms up for NUANCE_BENCH_WARMUP seconds (default 3) to get past
// boot, then measures MPE cycles/s over NUANCE_BENCH seconds. Wall-clock-paced
// timer/field-counter housekeeping mirrors retro_run so the MPEs progress.
// Driven from retro_load_game so it does not depend on the frontend calling
// retro_run. Diagnostic only; ends the process.
static void NuanceBench_Run()
{
    if (getenv("NUANCE_JIT")) g_nuanceEnableJIT = atoi(getenv("NUANCE_JIT")) != 0; // benchmark override
    const double warmup_s = getenv("NUANCE_BENCH_WARMUP") ? atof(getenv("NUANCE_BENCH_WARMUP")) : 3.0;
    const double measure_s = atof(getenv("NUANCE_BENCH")) > 0 ? atof(getenv("NUANCE_BENCH")) : 5.0;
    fprintf(stderr, "[bench] warmup %.1fs, measure %.1fs (JIT=%s)...\n",
            warmup_s, measure_s, g_nuanceEnableJIT ? "on" : "off"); fflush(stderr);
    const uint64 t0 = useconds_since_start();
    uint64 cyc = 0, iters = 0, lt0 = t0, lt1 = t0, lt2 = t0, tm0 = t0;
    bool measuring = false;
    for (;;) {
        iters++;
        { extern uint64 g_det_passes; g_det_passes++; }
        for (int i = 3; i >= 0; --i)
            if (i != 3 || nuonEnv.MPE3wait_fieldCounter == 0) {
                nuonEnv.mpe[i].FetchDecodeExecute();
                if (measuring) cyc += nuonEnv.mpe[i].cycleCounter;
            }
        if (nuonEnv.pendingCommRequests)
            DoCommBusController();
        if ((iters % 5000) == 0) {
            const uint64 nt = useconds_since_start();
            if (nuonEnv.timer_rate[0] > 0 && nt >= lt0 + (uint64)nuonEnv.timer_rate[0]) { nuonEnv.ScheduleInterrupt(INT_SYSTIMER0); lt0 = nt; }
            if (nuonEnv.timer_rate[1] > 0 && nt >= lt1 + (uint64)nuonEnv.timer_rate[1]) { nuonEnv.ScheduleInterrupt(INT_SYSTIMER1); lt1 = nt; }
            const uint64 vr = (nuonEnv.timer_rate[2] > 0) ? (uint64)nuonEnv.timer_rate[2] : 16667;
            if (nt >= lt2 + vr) {
                IncrementVideoFieldCounter();
                nuonEnv.TriggerVideoInterrupt();
                const uint32 fc = SwapBytes(*((uint32*)&nuonEnv.systemBusDRAM[VIDEO_FIELD_COUNTER_ADDRESS & SYSTEM_BUS_VALID_MEMORY_MASK]));
                if (fc >= nuonEnv.MPE3wait_fieldCounter) nuonEnv.MPE3wait_fieldCounter = 0;
                lt2 = nt;
            }
            if (!measuring && (nt - t0) >= (uint64)(warmup_s * 1e6)) { measuring = true; tm0 = nt; cyc = 0; }
            if (measuring && (nt - tm0) >= (uint64)(measure_s * 1e6)) break;
        }
    }
    const double secs = (useconds_since_start() - tm0) / 1e6;
    fprintf(stderr, "[bench] %.2f Mcycles/s | %llu cycles in %.2fs | JIT=%s\n",
            cyc / secs / 1e6, (unsigned long long)cyc, secs, g_nuanceEnableJIT ? "on" : "off");
    fflush(stderr);
    _exit(0);
}

void retro_run(void)
{
    if (!game_loaded) return;

    bool options_updated = false;
    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE, &options_updated) && options_updated)
        update_variables(false);

    // Input
    input_poll_cb();
    uint16 buttons = GetInputButtons();
    ApplyControllerState(1, buttons);

    // Run emulation until video trigger or real-time budget (~16ms for 60fps)
    nuonEnv.trigger_render_video = false;
    uint32 cycles = 0;
    static uint64 last_time0 = useconds_since_start();
    static uint64 last_time1 = useconds_since_start();
    static uint64 last_time2 = useconds_since_start();
    static uint64 last_time3 = useconds_since_start();
    const uint64 frame_budget_start = useconds_since_start();
    // During BIOS init (before video is configured), allow longer execution time
    // Use 100ms budget for first 100 frames to allow BIOS init to complete
    static int init_frames = 0;
    const uint64 frame_budget_us = (init_frames < 100) ? 50000 : 16000;
    init_frames++;
    while (bRun && !nuonEnv.trigger_render_video)
    {
        cycles++;
        { extern uint64 g_det_passes; g_det_passes++; }

        for (int i = 3; i >= 0; --i)
            if (i != 3 || nuonEnv.MPE3wait_fieldCounter == 0)
                nuonEnv.mpe[i].FetchDecodeExecute();

        if (nuonEnv.pendingCommRequests)
            DoCommBusController();

        if ((cycles % 5000) == 0)
        {
            const uint64 new_time = useconds_since_start();
            // Time-based frame budget: break after ~16ms to return control to retroarch
            if ((new_time - frame_budget_start) >= frame_budget_us) {
                static int flog = 0;
                if (flog < 5) { fprintf(stderr, "FRAME[%d]: %u cycles in %lums budget=%lums\n", init_frames, cycles, (unsigned long)(new_time - frame_budget_start)/1000, (unsigned long)frame_budget_us/1000); flog++; }
                break;
            }

            if (nuonEnv.timer_rate[0] > 0 && new_time >= last_time0 + (uint64)nuonEnv.timer_rate[0]) {
                nuonEnv.ScheduleInterrupt(INT_SYSTIMER0); last_time0 = new_time;
            } else if (nuonEnv.timer_rate[0] <= 0) last_time0 = new_time;

            if (nuonEnv.timer_rate[1] > 0 && new_time >= last_time1 + (uint64)nuonEnv.timer_rate[1]) {
                nuonEnv.ScheduleInterrupt(INT_SYSTIMER1); last_time1 = new_time;
            } else if (nuonEnv.timer_rate[1] <= 0) last_time1 = new_time;

            {
                // Video field counter update: use timer_rate[2] if set, otherwise default ~60Hz (16667us)
                const uint64 vidRate = (nuonEnv.timer_rate[2] > 0) ? (uint64)nuonEnv.timer_rate[2] : 16667;
                if (new_time >= last_time2 + vidRate) {
                    IncrementVideoFieldCounter();
                    nuonEnv.TriggerVideoInterrupt();
                    nuonEnv.trigger_render_video = true;
                    const uint32 fieldCounter = SwapBytes(*((uint32*)&nuonEnv.systemBusDRAM[VIDEO_FIELD_COUNTER_ADDRESS & SYSTEM_BUS_VALID_MEMORY_MASK]));
                    if (fieldCounter >= nuonEnv.MPE3wait_fieldCounter)
                        nuonEnv.MPE3wait_fieldCounter = 0;
                    last_time2 = new_time;
                }
            }

            // Audio: feed the host audio ring (RetroArch drains it via
            // DrainAudioRing below). Push one Nuon audio period when the game has
            // re-armed its HALF/WRAP interrupt and INT_AUDIO is not already
            // pending. The pacing interval is the period's TRUE playback duration
            // at the Nuon rate (AudioPeriodIntervalUs), not the 60Hz video field:
            // a period is half the game-chosen DMA buffer (1K..64K), so pacing on
            // the field overproduces for >4K buffers (RetroArch audio_sync then
            // throttles the whole frontend -> slowdown) and underruns for <4K.
            const uint64 audioIntervalUs = nuonEnv.AudioPeriodIntervalUs();
            if (audioIntervalUs > 0) {
                if (nuonEnv.pNuonAudioBuffer &&
                    (new_time >= last_time3 + audioIntervalUs) &&
                    ((nuonEnv.nuonAudioChannelMode & (ENABLE_WRAP_INT | ENABLE_HALF_INT)) != (nuonEnv.oldNuonAudioChannelMode & (ENABLE_WRAP_INT | ENABLE_HALF_INT))) &&
                    ((((nuonEnv.mpe[0].intsrc & nuonEnv.mpe[0].inten1) | (nuonEnv.mpe[1].intsrc & nuonEnv.mpe[1].inten1) | (nuonEnv.mpe[2].intsrc & nuonEnv.mpe[2].inten1) | (nuonEnv.mpe[3].intsrc & nuonEnv.mpe[3].inten1)) & INT_AUDIO) == 0)) {
                    if (nuonEnv.TryPushAudioPeriod()) {
                        // Keep to the schedule, not to when this check happened to run:
                        // the check is only made every few thousand emulation steps and
                        // not at all between retro_run calls, so restarting the interval
                        // from "now" made every period a little late and delivered less
                        // audio than playback consumes - audible as gaps. If the game has
                        // fallen a whole period behind there is nothing to catch up to,
                        // so start again from here.
                        last_time3 += audioIntervalUs;
                        if (new_time - last_time3 >= audioIntervalUs)
                            last_time3 = new_time;
                    }
                }
            } else last_time3 = new_time;
        }

        nuonEnv.TriggerScheduledInterrupts();
    }

    // Render video
    if (gl_initialized) {
        glBindFramebuffer(GL_FRAMEBUFFER, hw_render.get_current_framebuffer());
        glViewport(0, 0, FB_WIDTH, FB_HEIGHT);
        // Once: what a black screen comes down to is in these.
        static bool reported = false;
        const GLenum fbStatus = reported ? GL_FRAMEBUFFER_COMPLETE : glCheckFramebufferStatus(GL_FRAMEBUFFER);
        RenderVideo(FB_WIDTH, FB_HEIGHT);
        if (!reported) {
            reported = true;
            log_printf("libretro: first frame: GL %s on %s, framebuffer %u (status 0x%04X), GL error 0x%04X\n",
                (const char*)glGetString(GL_VERSION), (const char*)glGetString(GL_RENDERER),
                (unsigned)hw_render.get_current_framebuffer(), (unsigned)fbStatus, (unsigned)glGetError());
        }
        // A few times once the game runs: whether the Nuon has a picture,
        // whether drawing it raised a GL error, and what landed in
        // RetroArch's framebuffer - which of the three a black screen is
        // (#79). At about 5, 20 and 60 seconds.
        {
            static unsigned frames = 0;
            ++frames;
            if (frames == 300 || frames == 1200 || frames == 3600) {
                char state[256];
                VideoDebugState(state, sizeof(state));
                const GLenum err = glGetError();
                unsigned char px[3][4] = {};
                glReadPixels(FB_WIDTH / 2, FB_HEIGHT / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px[0]);
                glReadPixels(FB_WIDTH / 4, FB_HEIGHT / 4, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px[1]);
                glReadPixels(FB_WIDTH * 3 / 4, FB_HEIGHT * 3 / 4, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px[2]);
                log_printf("libretro: frame %u: %s; GL error 0x%04X; framebuffer %u pixels %02X%02X%02X %02X%02X%02X %02X%02X%02X\n",
                    frames, state, (unsigned)err, (unsigned)hw_render.get_current_framebuffer(),
                    px[0][0], px[0][1], px[0][2], px[1][0], px[1][1], px[1][2], px[2][0], px[2][1], px[2][2]);
            }
        }
        video_cb(RETRO_HW_FRAME_BUFFER_VALID, FB_WIDTH, FB_HEIGHT, 0);
    } else {
        // Software fallback - black frame
        memset(framebuffer, 0, sizeof(framebuffer));
        video_cb(framebuffer, FB_WIDTH, FB_HEIGHT, FB_WIDTH * 4);
    }

    // Audio: drain the host audio ring. DrainAudioRing emits native-endian s16
    // (the ring holds little-endian samples; swapped only on big-endian hosts),
    // so what audio_batch_cb expects
    uint32 frames = nuonEnv.DrainAudioRing(audio_buffer, AUDIO_BUFFER_SIZE / 2);
    if (frames)
        audio_batch_cb(audio_buffer, frames);
}

size_t retro_serialize_size(void) { return 0; }
bool retro_serialize(void*, size_t) { return false; }
bool retro_unserialize(const void*, size_t) { return false; }
void retro_cheat_reset(void) {}
void retro_cheat_set(unsigned, bool, const char*) {}
unsigned retro_get_region(void) { return RETRO_REGION_NTSC; }
void *retro_get_memory_data(unsigned) { return nullptr; }
size_t retro_get_memory_size(unsigned) { return 0; }

// Swap buffers stub for video.cpp
void SDL2_SwapWindow() {}
