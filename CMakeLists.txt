cmake_minimum_required(VERSION 3.24)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" HELL2K_VERSION_RAW)
string(STRIP "${HELL2K_VERSION_RAW}" HELL2K_VERSION)
if(NOT HELL2K_VERSION MATCHES "^([0-9]+\\.[0-9]+\\.[0-9]+)(-.*)?$")
    message(FATAL_ERROR "Invalid VERSION file contents: '${HELL2K_VERSION}' (expected MAJOR.MINOR.PATCH[-prerelease])")
endif()
set(HELL2K_CMAKE_VERSION "${CMAKE_MATCH_1}")
project(hell2k VERSION ${HELL2K_CMAKE_VERSION} LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(HELL2K_FRAMEWORK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/work/framework" CACHE PATH
    "Path to patched PSPRecomp checkout (created by 'py build.py setup')")
set(HELL2K_GENERATED_DIR "${CMAKE_CURRENT_SOURCE_DIR}/work/generated/hell2k" CACHE PATH
    "Path to AOT-recompiled C++ units (created by 'py build.py recomp')")
set(HELL2K_PRELOAD_DIR "" CACHE PATH
    "Emscripten only: host directory preloaded as /game (EBOOT.BIN, disc.manifest, ms0/)")
set(HELL2K_GUEST_PATH "disc0:/PSP_GAME/SYSDIR/BOOT.BIN" CACHE STRING
    "Module path passed to module_start as argp")
set(HELL2K_LINK_OPT "1" CACHE STRING "Emscripten link optimization level")
option(HELL2K_PURE_INTERPRETER "Build Zero-Build Pure Interpreter mode (zero game code linked)" ON)
option(HELL2K_ZERO_PRELOAD "Emscripten only: omit --preload-file for 0-byte game-data GitHub Pages bundle" OFF)
option(HELL2K_ENABLE_SDL3 "Build native SDL3 desktop/Android GUI frontend (fetches SDL3 if missing)" OFF)
option(HELL2K_ENABLE_JIT "Enable dynamic MIPS JIT engine (WebAssembly on Web, ARM64 on Android/Apple Silicon)" ON)
option(HELL2K_BUILD_TESTS "Build native C++ regression test suite" ON)

if(NOT EXISTS "${HELL2K_FRAMEWORK_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "Missing PSPRecomp framework at ${HELL2K_FRAMEWORK_DIR}. Run 'py build.py setup' first.")
endif()

if(EMSCRIPTEN)
    add_compile_options(-pthread -fwasm-exceptions -msimd128)
endif()

# Include PSPRecomp core without building its own tests/profile.
set(PSPRECOMP_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(PSPRECOMP_PROFILE "" CACHE STRING "" FORCE)
add_subdirectory("${HELL2K_FRAMEWORK_DIR}" "${CMAKE_BINARY_DIR}/psprecomp_framework" EXCLUDE_FROM_ALL)
if(EMSCRIPTEN)
    # Emscripten 7.x libc++ no longer transitively pulls <algorithm> into allegrex_context.hpp.
    target_compile_options(psprecomp_core PUBLIC -include algorithm)
endif()

# ATRAC3 / ATRAC3+ standalone decoder (FFmpeg via PPSSPP & psp-web-recomp, LGPL-2.1+).
set(HELL2K_AT3_DIR "${CMAKE_CURRENT_SOURCE_DIR}/src/third_party/at3_standalone")
add_library(hell2k_at3 STATIC
    "${HELL2K_AT3_DIR}/atrac.cpp"
    "${HELL2K_AT3_DIR}/atrac3.cpp"
    "${HELL2K_AT3_DIR}/atrac3plus.cpp"
    "${HELL2K_AT3_DIR}/atrac3plusdec.cpp"
    "${HELL2K_AT3_DIR}/atrac3plusdsp.cpp"
    "${HELL2K_AT3_DIR}/get_bits.cpp"
    "${HELL2K_AT3_DIR}/compat.cpp"
    "${HELL2K_AT3_DIR}/fft.cpp"
    "${HELL2K_AT3_DIR}/mem.cpp"
)
target_include_directories(hell2k_at3 PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/third_party/at3_shim")
target_include_directories(hell2k_at3 PUBLIC "${HELL2K_AT3_DIR}")
target_compile_options(hell2k_at3 PRIVATE -O2 -w)

# Standalone, zero-game-dependency dynamic MIPS Allegrex JIT engine (clean-room MIT).
# Reusable across any PSPRecomp project: WebAssembly backend (Browser) + ARM64 backend (Android/Apple Silicon).
add_library(pspjit STATIC
    src/jit/jit_block.cpp
    src/jit/jit_engine.cpp
    src/jit/jit_wasm.cpp
    src/jit/jit_arm64.cpp
)
target_include_directories(pspjit PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src/jit")
target_link_libraries(pspjit PUBLIC psprecomp_core)
target_compile_options(pspjit PRIVATE -Wall -Wextra -Wno-unused-parameter)
if(HELL2K_ENABLE_JIT)
    target_compile_definitions(pspjit PUBLIC HELL2K_ENABLE_JIT=1)
else()
    target_compile_definitions(pspjit PUBLIC HELL2K_ENABLE_JIT=0)
endif()
if(EMSCRIPTEN)
    target_compile_options(pspjit PRIVATE -O3 -msimd128)
endif()

# Shared PSP HLE host library (cross-platform: Windows / macOS / Linux / Emscripten).
set(HELL2K_HOST_SOURCES
    src/host/kernel.cpp
    src/host/devices.cpp
    src/host/io.cpp
    src/host/modules.cpp
    src/host/pgd.cpp
    src/host/mpeg.cpp
    src/host/sas.cpp
    src/host/atrac.cpp
    src/host/font.cpp
    src/host/savedata.cpp
    src/host/hell2k_hle.cpp
    src/host/psmf_demuxer.cpp
    src/profiles/wtf/wtf_hooks.cpp
    src/host/overlay_dispatch.cpp
    src/host/ge.cpp
    src/host/ge_worker.cpp
    src/host/webfs.cpp
    src/host/no_modules.cpp
    src/host/no_dynamic_code.cpp
)
if(EMSCRIPTEN OR ANDROID)
    list(APPEND HELL2K_HOST_SOURCES src/host/ge_gl.cpp)
elseif(HELL2K_ENABLE_SDL3)
    list(APPEND HELL2K_HOST_SOURCES src/host/ge_gl.cpp src/host/gl_desktop.cpp)
else()
    list(APPEND HELL2K_HOST_SOURCES src/host/ge_gl_stub.cpp)
endif()

add_library(hell2k_host STATIC ${HELL2K_HOST_SOURCES})
target_include_directories(hell2k_host PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src/host"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/profiles/wtf"
)
target_link_libraries(hell2k_host PUBLIC psprecomp_core pspjit hell2k_at3)
target_compile_definitions(hell2k_host PUBLIC HELL2K_VERSION="${HELL2K_VERSION}")
target_compile_options(hell2k_host PRIVATE -Wall -Wextra -Wno-unused-parameter)

if(EMSCRIPTEN)
    target_compile_options(psprecomp_core PRIVATE -O3 -msimd128)
    target_compile_options(hell2k_host PRIVATE -O3 -msimd128)
    target_compile_options(hell2k_at3 PRIVATE -O3 -msimd128)
    target_compile_definitions(hell2k_host PUBLIC HELL2K_HAS_GLES=1)
else()
    find_package(Threads REQUIRED)
    target_link_libraries(hell2k_host PUBLIC Threads::Threads)
    if(ANDROID)
        target_compile_definitions(hell2k_host PUBLIC HELL2K_HAS_GLES=1)
        target_link_libraries(hell2k_host PUBLIC GLESv3 log)
    endif()
endif()

# Helper to define either a Zero-Build Pure Interpreter or AOT Static Recomp executable.
function(hell2k_add_runner target_name is_interp)
    add_executable(${target_name} src/host/main.cpp)
    target_compile_definitions(${target_name} PRIVATE PSPWEB_GUEST_PATH="${HELL2K_GUEST_PATH}")
    if(is_interp)
        target_sources(${target_name} PRIVATE src/host/no_generated.cpp src/host/no_overlay_aot.cpp)
        target_compile_definitions(${target_name} PRIVATE HELL2K_PURE_INTERPRETER=1)
        target_link_libraries(${target_name} PRIVATE hell2k_host)
    else()
        file(GLOB_RECURSE HELL2K_GEN_CPP CONFIGURE_DEPENDS "${HELL2K_GENERATED_DIR}/*.cpp")
        if(NOT HELL2K_GEN_CPP)
            message(FATAL_ERROR "No AOT C++ found in ${HELL2K_GENERATED_DIR}. Run 'py build.py recomp' first.")
        endif()
        add_library(${target_name}_gen STATIC ${HELL2K_GEN_CPP})
        target_link_libraries(${target_name}_gen PUBLIC psprecomp_core)
        target_compile_options(${target_name}_gen PRIVATE -O2 -w)
        set(_hell2k_ov_dir "${CMAKE_CURRENT_SOURCE_DIR}/work/generated/overlays")
        if(EXISTS "${_hell2k_ov_dir}/overlay_table.cpp")
            file(GLOB_RECURSE _hell2k_ov_cpp CONFIGURE_DEPENDS "${_hell2k_ov_dir}/*.cpp")
            add_library(${target_name}_ov_gen STATIC ${_hell2k_ov_cpp})
            target_include_directories(${target_name}_ov_gen PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/host")
            target_link_libraries(${target_name}_ov_gen PUBLIC psprecomp_core)
            target_compile_options(${target_name}_ov_gen PRIVATE -O2 -w)
            target_link_libraries(${target_name} PRIVATE ${target_name}_gen ${target_name}_ov_gen hell2k_host)
        else()
            target_sources(${target_name} PRIVATE src/host/no_overlay_aot.cpp)
            target_link_libraries(${target_name} PRIVATE ${target_name}_gen hell2k_host)
        endif()
    endif()

    if(EMSCRIPTEN)
        if(NOT HELL2K_ZERO_PRELOAD AND HELL2K_PRELOAD_DIR STREQUAL "")
            message(FATAL_ERROR "HELL2K_PRELOAD_DIR is required unless HELL2K_ZERO_PRELOAD=ON")
        endif()
        set_target_properties(${target_name} PROPERTIES OUTPUT_NAME "index" SUFFIX ".html")
        target_link_options(${target_name} PRIVATE
            -O${HELL2K_LINK_OPT}
            -sINITIAL_MEMORY=268435456
            -sSTACK_SIZE=8388608
            -sEXIT_RUNTIME=0
            -fwasm-exceptions
            -pthread
            -sPTHREAD_POOL_SIZE=2
            -sDEFAULT_PTHREAD_STACK_SIZE=2097152
            -sOFFSCREENCANVAS_SUPPORT=1
            -lidbfs.js
            "-sEXPORTED_FUNCTIONS=_main,_malloc,_free,_hell2k_start_web"
            "-sEXPORTED_RUNTIME_METHODS=wasmMemory,wasmTable"
            -sALLOW_TABLE_GROWTH=1
            -sMIN_WEBGL_VERSION=2
            -sMAX_WEBGL_VERSION=2
            "--shell-file=${CMAKE_CURRENT_SOURCE_DIR}/web/shell.html"
        )
        if(NOT HELL2K_ZERO_PRELOAD)
            target_link_options(${target_name} PRIVATE "--preload-file=${HELL2K_PRELOAD_DIR}@/game")
        endif()
        set_property(TARGET ${target_name} APPEND PROPERTY LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/web/shell.html")
        add_custom_command(TARGET ${target_name} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_SOURCE_DIR}/web/style.css"
                "${CMAKE_CURRENT_SOURCE_DIR}/web/coi-serviceworker.js"
                "${CMAKE_CURRENT_SOURCE_DIR}/web/iso_bridge.js"
                "${CMAKE_CURRENT_SOURCE_DIR}/web/webcodecs_video.js"
                "${CMAKE_CURRENT_SOURCE_DIR}/web/savedata_parser.js"
                "${CMAKE_CURRENT_SOURCE_DIR}/web/memory_card.js"
                "${CMAKE_CURRENT_SOURCE_DIR}/web/touch_overlay.js"
                "${CMAKE_CURRENT_SOURCE_DIR}/config/controls.json"
                "${CMAKE_CURRENT_SOURCE_DIR}/web/favicon.ico"
                "${CMAKE_CURRENT_SOURCE_DIR}/web/favicon.svg"
                "${CMAKE_CURRENT_SOURCE_DIR}/web/apple-touch-icon.png"
                "${CMAKE_CURRENT_SOURCE_DIR}/web/icon-192.png"
                "${CMAKE_CURRENT_SOURCE_DIR}/web/icon-512.png"
                "$<TARGET_FILE_DIR:${target_name}>"
        )
    endif()
endfunction()

if(EMSCRIPTEN)
    if(HELL2K_PURE_INTERPRETER)
        hell2k_add_runner(hell2k_web ON)
    else()
        hell2k_add_runner(hell2k_web OFF)
    endif()
else()
    hell2k_add_runner(hell2k_headless_interp ON)
    if(EXISTS "${HELL2K_GENERATED_DIR}/register_functions.cpp" OR NOT HELL2K_PURE_INTERPRETER)
        file(GLOB_RECURSE _hell2k_check_gen "${HELL2K_GENERATED_DIR}/*.cpp")
        if(_hell2k_check_gen)
            hell2k_add_runner(hell2k_headless_aot OFF)
        endif()
    endif()

    if(HELL2K_ENABLE_SDL3)
        find_package(SDL3 QUIET)
        if(NOT SDL3_FOUND)
            include(FetchContent)
            set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
            set(SDL_TESTS OFF CACHE BOOL "" FORCE)
            set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
            FetchContent_Declare(
                SDL3
                GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
                GIT_TAG release-3.2.8
                GIT_SHALLOW TRUE
            )
            FetchContent_MakeAvailable(SDL3)
        endif()
        if(NOT ANDROID)
            target_compile_definitions(hell2k_host PUBLIC HELL2K_HAS_GLES=1 HELL2K_DESKTOP_GL=1)
            target_link_libraries(hell2k_host PUBLIC SDL3::Headers)
            if(WIN32)
                target_link_libraries(hell2k_host PUBLIC opengl32)
            elseif(APPLE)
                target_link_libraries(hell2k_host PUBLIC "-framework OpenGL")
            else()
                find_package(OpenGL REQUIRED)
                target_link_libraries(hell2k_host PUBLIC OpenGL::GL)
            endif()
        endif()

        set(_hell2k_sdl3_sources src/platform/sdl3_main.cpp)
        if(NOT ANDROID)
            list(APPEND _hell2k_sdl3_sources
                src/platform/memory_card_sync.cpp
                src/platform/memory_card_ui.cpp
            )
        endif()
        set(_hell2k_sdl3_aot OFF)
        set(_hell2k_sdl3_ov_aot OFF)
        if(NOT HELL2K_PURE_INTERPRETER)
            file(GLOB_RECURSE _hell2k_sdl3_gen_cpp CONFIGURE_DEPENDS "${HELL2K_GENERATED_DIR}/*.cpp")
            if(_hell2k_sdl3_gen_cpp)
                add_library(hell2k_sdl3_gen STATIC ${_hell2k_sdl3_gen_cpp})
                target_link_libraries(hell2k_sdl3_gen PUBLIC psprecomp_core)
                target_compile_options(hell2k_sdl3_gen PRIVATE -O2 -w)
                set(_hell2k_sdl3_aot ON)
            endif()
            set(_hell2k_ov_dir "${CMAKE_CURRENT_SOURCE_DIR}/work/generated/overlays")
            if(_hell2k_sdl3_aot AND EXISTS "${_hell2k_ov_dir}/overlay_table.cpp")
                file(GLOB_RECURSE _hell2k_sdl3_ov_cpp CONFIGURE_DEPENDS "${_hell2k_ov_dir}/*.cpp")
                add_library(hell2k_sdl3_ov_gen STATIC ${_hell2k_sdl3_ov_cpp})
                target_include_directories(hell2k_sdl3_ov_gen PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/host")
                target_link_libraries(hell2k_sdl3_ov_gen PUBLIC psprecomp_core)
                target_compile_options(hell2k_sdl3_ov_gen PRIVATE -O2 -w)
                set(_hell2k_sdl3_ov_aot ON)
            endif()
        endif()
        if(NOT _hell2k_sdl3_aot)
            list(APPEND _hell2k_sdl3_sources src/host/no_generated.cpp)
        endif()
        if(NOT _hell2k_sdl3_ov_aot)
            list(APPEND _hell2k_sdl3_sources src/host/no_overlay_aot.cpp)
        endif()

        if(ANDROID)
            add_library(hell2k_sdl3 SHARED ${_hell2k_sdl3_sources})
            # org.libsdl.app.SDLActivity loads "SDL3" and "main" by default.
            set_target_properties(hell2k_sdl3 PROPERTIES OUTPUT_NAME "main")
        else()
            if(WIN32)
                add_executable(hell2k_sdl3 WIN32 ${_hell2k_sdl3_sources} packaging/windows/hell2k.rc)
            else()
                add_executable(hell2k_sdl3 ${_hell2k_sdl3_sources})
            endif()
            set_target_properties(hell2k_sdl3 PROPERTIES OUTPUT_NAME "hell2k")
            if(WIN32)
                add_custom_command(TARGET hell2k_sdl3 POST_BUILD
                    COMMAND ${CMAKE_COMMAND} -E copy_if_different
                        "$<TARGET_FILE:SDL3::SDL3>"
                        "$<TARGET_FILE_DIR:hell2k_sdl3>"
                )
            endif()
        endif()
        if(_hell2k_sdl3_ov_aot)
            target_link_libraries(hell2k_sdl3 PRIVATE hell2k_host hell2k_sdl3_gen hell2k_sdl3_ov_gen SDL3::SDL3)
        elseif(_hell2k_sdl3_aot)
            target_link_libraries(hell2k_sdl3 PRIVATE hell2k_host hell2k_sdl3_gen SDL3::SDL3)
        else()
            target_link_libraries(hell2k_sdl3 PRIVATE hell2k_host SDL3::SDL3)
        endif()
        if(WIN32)
            target_link_libraries(hell2k_sdl3 PRIVATE winhttp bcrypt)
        endif()
    endif()

    if(HELL2K_BUILD_TESTS)
        enable_testing()
        add_executable(hell2k_tests tests/test_host.cpp src/host/no_overlay_aot.cpp src/platform/memory_card_sync.cpp)
        target_include_directories(hell2k_tests PRIVATE src/platform)
        target_link_libraries(hell2k_tests PRIVATE hell2k_host)
        if(WIN32)
            target_link_libraries(hell2k_tests PRIVATE winhttp bcrypt)
        endif()
        add_test(NAME hell2k_tests COMMAND hell2k_tests)
    endif()
endif()
