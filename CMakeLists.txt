cmake_minimum_required(VERSION 3.20)

# ============================================================================
# YOUR_GAME_NAME - Static Recompilation
#
# Copy this template to your game project root and customize:
#   1. Change the project name below
#   2. Set XBOXRECOMP_DIR to where you cloned xboxrecomp
#   3. Adjust source file lists as you add game-specific code
#   4. Add any game-specific compile definitions or link libraries
# ============================================================================

project(ssx3 C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Common definitions
add_compile_definitions(
    WIN32_LEAN_AND_MEAN
    NOMINMAX
)

# ── xboxrecomp toolkit ──────────────────────────────────────────
#
# Option A: xboxrecomp as a subdirectory (simplest)
#   Place xboxrecomp/ next to your game project and use a relative path.
#
# Option B: find_package (if you install xboxrecomp system-wide)
#   find_package(xboxrecomp REQUIRED)
#
# Adjust this path to point to your xboxrecomp clone:
set(XBOXRECOMP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/tools/xboxrecomp" CACHE PATH
    "Path to the xboxrecomp toolkit root directory")

# Add xboxrecomp as a subdirectory -- this builds all 6 runtime libraries
# and provides the 'xboxrecomp' umbrella target to link against.
# The Vulkan renderer (toolkit src/nv2a_vk): SDL3 for its window, glslang from
# the Vulkan SDK to compile its shaders at run time.
set(XBOXRECOMP_VULKAN ON CACHE BOOL "" FORCE)
if(WIN32)
    set(SSX3_SDL3_DIR "${CMAKE_CURRENT_SOURCE_DIR}/tools/deps/SDL3-3.4.20" CACHE PATH "SDL3 VC development package")
    list(APPEND CMAKE_PREFIX_PATH "${SSX3_SDL3_DIR}/cmake")
endif()   # Linux: SDL3, Vulkan and glslang from the system's packages

if(NOT WIN32)
    # Linux: no Direct3D 8 layer (its OpenGL back end is SDL 2; the Vulkan renderer draws);
    # its header stays on the include path for the toolkit's umbrella header
    set(XBOXRECOMP_BUILD_D3D8 OFF CACHE BOOL "" FORCE)
    include_directories("${XBOXRECOMP_DIR}/src/d3d")
endif()
add_subdirectory(${XBOXRECOMP_DIR} ${CMAKE_BINARY_DIR}/xboxrecomp)

# ── Recompiled game executable ──────────────────────────────────

# Collect generated recompiled code.
# The recomp pipeline outputs files into src/recomp/gen/.
# With --split 1000, you get gen_0000.c, gen_0001.c, etc.
# CONFIGURE_DEPENDS so re-running the recompiler picks up added/removed files
# without a manual re-configure. A plain GLOB is evaluated once at configure
# time, so a newly generated file (an extra chunk, recomp_stubs_unresolved.c)
# is silently left out of the build and shows up as unresolved externals.
file(GLOB RECOMP_GEN_SOURCES CONFIGURE_DEPENDS "src/recomp/gen/*.c")

# Core game sources
set(GAME_SOURCES
    src/main.c
    src/recomp_manual.c
    src/ssx3_settings.c
    src/ssx3_host.c
    src/ssx3_menu.cpp
    src/ssx3_hdtex.cpp
    src/ssx3_ps2save.cpp
    # Add game-specific sources here, e.g.:
    # src/asset_loader.c
    # src/custom_renderer.c
)

# The recomp pipeline also generates a dispatch header and function declarations.
# These are included by the generated .c files:
#   src/recomp/gen/recomp_funcs.h    - extern declarations for all recompiled functions
#   src/recomp/recomp_dispatch.h     - binary search dispatch table
#   src/recomp/recomp_types.h        - register model, ICALL macros, MEM helpers

add_executable(${PROJECT_NAME} WIN32
    ${GAME_SOURCES}
    ${RECOMP_GEN_SOURCES}
)

# Link against the xboxrecomp umbrella target (all 6 runtime libraries)
target_link_libraries(${PROJECT_NAME} PRIVATE xboxrecomp)

# The F1 settings menu (src/ssx3_menu.cpp): Dear ImGui (third_party/imgui, MIT)
# drawn on the renderer's own window and Vulkan device.
find_package(SDL3 CONFIG REQUIRED)
find_package(Vulkan REQUIRED)
set(IMGUI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui")
add_library(ssx3_imgui STATIC
    ${IMGUI_DIR}/imgui.cpp
    ${IMGUI_DIR}/imgui_draw.cpp
    ${IMGUI_DIR}/imgui_tables.cpp
    ${IMGUI_DIR}/imgui_widgets.cpp
    ${IMGUI_DIR}/backends/imgui_impl_sdl3.cpp
    ${IMGUI_DIR}/backends/imgui_impl_vulkan.cpp
)
target_include_directories(ssx3_imgui PUBLIC ${IMGUI_DIR} ${IMGUI_DIR}/backends)
target_link_libraries(ssx3_imgui PUBLIC SDL3::SDL3 Vulkan::Vulkan)
target_link_libraries(${PROJECT_NAME} PRIVATE ssx3_imgui)

# The menu's font, Nunito (third_party/fonts, SIL OFL 1.1), compiled in as byte
# arrays so ssx3.exe needs no file beside it.
set(SSX3_FONT_C "${CMAKE_CURRENT_BINARY_DIR}/ssx3_fonts.c")
file(WRITE "${SSX3_FONT_C}" "/* generated from third_party/fonts by CMakeLists.txt */\n")
foreach(_font SemiBold ExtraBold)
    set(_ttf "${CMAKE_CURRENT_SOURCE_DIR}/third_party/fonts/Nunito-${_font}.ttf")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_ttf}")
    file(READ "${_ttf}" _hex HEX)
    file(SIZE "${_ttf}" _size)
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," _bytes "${_hex}")
    file(APPEND "${SSX3_FONT_C}"
         "const unsigned char g_font_nunito_${_font}[] = {${_bytes}};\n"
         "const unsigned int g_font_nunito_${_font}_size = ${_size};\n")
endforeach()
target_sources(${PROJECT_NAME} PRIVATE "${SSX3_FONT_C}")

# Include paths for generated recomp headers
target_include_directories(${PROJECT_NAME} PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/src/recomp
    ${XBOXRECOMP_DIR}/include
)

# Windows SDK libraries needed at link time
if(WIN32)
target_link_libraries(${PROJECT_NAME} PRIVATE
    d3d11
    dxgi
    dxguid
    $<IF:$<BOOL:${MINGW}>,xinput1_4,xinput>   # see src/input/CMakeLists.txt
    winmm
    shell32   # SHGetFolderPathW (the save folder)
    windowscodecs ole32   # HD texture packs: PNG and the rest through WIC
    # Lets the fault handler resolve the host RIP back to the generated
    # function's symbol, i.e. to the guest function that faulted.
    dbghelp
)
endif()

if(NOT WIN32)
    # HD texture packs: PNG through libpng (Windows: WIC)
    find_package(PNG REQUIRED)
    target_link_libraries(${PROJECT_NAME} PRIVATE PNG::PNG)
    # the generated functions in the dynamic symbol table: a crash report names them (ssx3_host.c)
    set_target_properties(${PROJECT_NAME} PROPERTIES ENABLE_EXPORTS ON)
    target_link_libraries(${PROJECT_NAME} PRIVATE ${CMAKE_DL_LIBS})
endif()

# MSVC-specific: large address aware, increase section limit for big generated files
if(MSVC)
    target_link_options(${PROJECT_NAME} PRIVATE
        /LARGEADDRESSAWARE
        /DEBUG   # public symbols only: names generated functions in stack samples and crash reports
    )
    # The generated code files can be very large. Increase object file section limit.
    target_compile_options(${PROJECT_NAME} PRIVATE /bigobj)
    # SDL3.dll next to the exe (the renderer's window).
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${SSX3_SDL3_DIR}/lib/x64/SDL3.dll" "$<TARGET_FILE_DIR:${PROJECT_NAME}>")
endif()

# ── Game-specific additions ─────────────────────────────────────
#
# Add any game-specific libraries, loaders, or custom renderers below.
# Examples:
#
# # Custom texture loader for your game's format
# target_sources(${PROJECT_NAME} PRIVATE src/texture_loader.c)
#
# # If your game uses RenderWare, you may need a RW bridge layer
# target_sources(${PROJECT_NAME} PRIVATE src/rw_bridge.c)
#
# # Additional compile definitions for debugging
# target_compile_definitions(${PROJECT_NAME} PRIVATE
#     ENABLE_ICALL_TRACE=1
#     VERBOSE_KERNEL_LOG=1
# )
