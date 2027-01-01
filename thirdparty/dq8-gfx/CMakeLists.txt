# Hardware GS backend (SDL3 GPU) from DQ8-Recompiled, see README.md.
# Built only when RG_GS_SDLGPU is on; the game then picks it at run time.

include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/Dq8HostSimd.cmake")
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/Dq8Shaders.cmake")

# SDL3, built from source and linked statically: nothing to install.
include(FetchContent)
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
# The backend uses SDL's GPU API, not SDL_render. Its Direct3D and Vulkan
# renderers bring SDL_d3dmath.c, whose global MatrixIdentity/MatrixMultiply
# clash with raylib's at link time.
set(SDL_RENDER_D3D OFF CACHE BOOL "" FORCE)
set(SDL_RENDER_D3D11 OFF CACHE BOOL "" FORCE)
set(SDL_RENDER_D3D12 OFF CACHE BOOL "" FORCE)
set(SDL_RENDER_VULKAN OFF CACHE BOOL "" FORCE)
# Patched (Rogue Galaxy: added): dual-source blend factors
# (SDL_GPU_BLENDFACTOR_SRC1_ALPHA), so a source-alpha blend stores its exact
# alpha in the same pass as its colour; and, with DQ8_GFX_GPU_TIMES=1, a GPU
# timestamp at each debug label, the GPU's time logged by label
# (cmake/patches). Its configure checks come answered ahead for the
# installer's toolchain (Rogue Galaxy: added; cmake/Dq8Sdl3Preseed.cmake):
# a new tag or patch needs them regenerated (tools/install/sdl3_preseed.py).
set(DQ8_SDL3_TAG release-3.2.24)
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/Dq8Sdl3Preseed.cmake")
dq8_sdl3_preseed("${DQ8_SDL3_TAG}")
FetchContent_Declare(SDL3
    GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
    GIT_TAG ${DQ8_SDL3_TAG}
    GIT_SHALLOW TRUE
    GIT_PROGRESS TRUE
    PATCH_COMMAND "${CMAKE_COMMAND}"
        -DPATCH=${CMAKE_CURRENT_SOURCE_DIR}/cmake/patches/sdl3-dual-source-blend.patch
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/Dq8ApplyPatch.cmake"
    COMMAND "${CMAKE_COMMAND}"
        -DPATCH=${CMAKE_CURRENT_SOURCE_DIR}/cmake/patches/sdl3-gpu-timestamps.patch
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/Dq8ApplyPatch.cmake")
get_cmake_property(DQ8_CACHE_BEFORE_SDL3 CACHE_VARIABLES)
FetchContent_MakeAvailable(SDL3)
dq8_sdl3_record_answers("${DQ8_CACHE_BEFORE_SDL3}")

# Backend-neutral GS support: local memory, swizzled access, transfers.
add_library(dq8_gfx_gs STATIC
    src/gfx/gs/gs_vram.cpp
    src/gfx/gs/gs_transfer.cpp
    src/gfx/gs/gs_state.cpp
)
target_include_directories(dq8_gfx_gs PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(dq8_gfx_gs PUBLIC dq8_host_simd ps2_runtime)

# The native pipeline (Rogue Galaxy: added; the game's docs/NATIVE-PIPELINE.md):
# records and the renderer that takes them. It links SDL3 alone, not the
# runtime, so nothing of the GS compiles here: the runtime's GS headers are
# not on its include path. Keep it that way; that is the guarantee.
add_library(dq8_gfx_native STATIC
    src/gfx/native/native_pipeline.cpp
    src/gfx/native/native_meshes.cpp
)
target_include_directories(dq8_gfx_native PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(dq8_gfx_native PUBLIC SDL3::SDL3-static)
foreach(shader IN ITEMS
        "native_view.vert;vert;kNativeViewVertSpirv"
        "native_view.frag;frag;kNativeViewFragSpirv"
        "native_mesh.vert;vert;kNativeMeshVertSpirv")
    list(GET shader 0 file)
    list(GET shader 1 stage)
    list(GET shader 2 symbol)
    dq8_add_shader(dq8_gfx_native
        SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/src/gfx/native/shaders/${file}"
        STAGE ${stage} SYMBOL ${symbol})
endforeach()
# The mesh's vertex shader for vertices the GPU moves by their bones, or whose
# uvs it makes from their normals.
foreach(moved IN ITEMS "BONES" "SPHERE" "BONES;SPHERE")
    string(REPLACE ";" "" name "${moved}")
    dq8_add_shader(dq8_gfx_native
        SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/src/gfx/native/shaders/native_mesh.vert"
        STAGE vert SYMBOL kNativeMesh${name}VertSpirv ${moved})
endforeach()
# The mesh's pixel shader, by what a draw needs: "Dual" gives the blend its
# source-alpha factor as a second output, so the target keeps the exact
# alpha; "Solid" has no discard, for a draw that loses no pixel; "Reads0" and
# "Reads3" are for one that reads nothing, or a target.
foreach(dual IN ITEMS "" "Dual")
    foreach(solid IN ITEMS "" "Solid")
        foreach(reads IN ITEMS "" "Reads0" "Reads3")
            set(options)
            if(dual)
                list(APPEND options DUAL_SOURCE)
            endif()
            if(solid)
                list(APPEND options SOLID)
            endif()
            if(reads)
                string(REPLACE "Reads" "" number "${reads}")
                list(APPEND options READS ${number})
            endif()
            dq8_add_shader(dq8_gfx_native
                SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/src/gfx/native/shaders/native_mesh.frag"
                STAGE frag SYMBOL kNativeMesh${dual}${solid}${reads}FragSpirv ${options})
        endforeach()
    endforeach()
endforeach()

add_library(dq8_gfx_sdlgpu STATIC
    src/gfx/backends/sdlgpu/sdlgpu_backend.cpp
    src/gfx/backends/sdlgpu/sdlgpu_device.cpp
    src/gfx/backends/sdlgpu/sdlgpu_display.cpp
    src/gfx/backends/sdlgpu/sdlgpu_input.cpp
    src/gfx/backends/sdlgpu/sdlgpu_targets.cpp
    src/gfx/backends/sdlgpu/sdlgpu_textures.cpp
    window_icon.cpp
)
target_link_libraries(dq8_gfx_sdlgpu PUBLIC dq8_gfx_gs dq8_gfx_native SDL3::SDL3-static)

foreach(shader IN ITEMS
        "gs_draw.vert;vert;kGsDrawVertSpirv"
        "gs_native.vert;vert;kGsNativeVertSpirv"
        "gs_draw.frag;frag;kGsDrawFragSpirv"
        "gs_reinterpret.vert;vert;kGsReinterpretVertSpirv"
        "gs_reinterpret.frag;frag;kGsReinterpretFragSpirv"
        "gs_display.frag;frag;kGsDisplayFragSpirv"
        "gs_index8.frag;frag;kGsIndex8FragSpirv"
        "gs_local_copy.frag;frag;kGsLocalCopyFragSpirv"
        "present_sides.frag;frag;kPresentSidesFragSpirv"
        "present_fsr.frag;frag;kPresentFsrFragSpirv")
    list(GET shader 0 file)
    list(GET shader 1 stage)
    list(GET shader 2 symbol)
    dq8_add_shader(dq8_gfx_sdlgpu
        SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/src/gfx/backends/sdlgpu/shaders/${file}"
        STAGE ${stage} SYMBOL ${symbol})
endforeach()
# The draw shader reading the destination from a snapshot, for the draws the
# fixed-function blend cannot express without framebuffer fetch (Rogue
# Galaxy: added).
dq8_add_shader(dq8_gfx_sdlgpu
    SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/src/gfx/backends/sdlgpu/shaders/gs_draw.frag"
    STAGE frag SYMBOL kGsDrawDstCopyFragSpirv DESTINATION_COPY)
# The draw shader giving the blend its source-alpha factor as a second
# output, so the first keeps the exact alpha (Rogue Galaxy: added).
dq8_add_shader(dq8_gfx_sdlgpu
    SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/src/gfx/backends/sdlgpu/shaders/gs_draw.frag"
    STAGE frag SYMBOL kGsDrawDualFragSpirv DUAL_SOURCE)

# The in-game menu (src/ui), drawn with Dear ImGui over the backend's window.
# Dear ImGui is the submodule at thirdparty/imgui, the commit DQ8 pins.
set(DQ8_IMGUI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../imgui")
if(NOT EXISTS "${DQ8_IMGUI_DIR}/imgui.cpp")
    message(FATAL_ERROR
        "Dear ImGui not found under ${DQ8_IMGUI_DIR}. "
        "Run: git submodule update --init thirdparty/imgui")
endif()

add_library(dq8_imgui STATIC
    "${DQ8_IMGUI_DIR}/imgui.cpp"
    "${DQ8_IMGUI_DIR}/imgui_draw.cpp"
    "${DQ8_IMGUI_DIR}/imgui_tables.cpp"
    "${DQ8_IMGUI_DIR}/imgui_widgets.cpp"
    "${DQ8_IMGUI_DIR}/backends/imgui_impl_sdl3.cpp"
    "${DQ8_IMGUI_DIR}/backends/imgui_impl_sdlgpu3.cpp"
)
target_include_directories(dq8_imgui SYSTEM PUBLIC "${DQ8_IMGUI_DIR}" "${DQ8_IMGUI_DIR}/backends")
target_compile_definitions(dq8_imgui PUBLIC IMGUI_DISABLE_OBSOLETE_FUNCTIONS)
target_link_libraries(dq8_imgui PUBLIC SDL3::SDL3-static)

# Roboto Medium from Dear ImGui's own fonts (Apache 2.0), compiled in so the
# menu needs no files beside the executable.
set(DQ8_UI_FONT "${DQ8_IMGUI_DIR}/misc/fonts/Roboto-Medium.ttf")
set(DQ8_UI_FONT_SOURCE "${CMAKE_CURRENT_BINARY_DIR}/generated/ui_font_data.cpp")
# Depending only on what it names, as the shaders do (cmake/Dq8Shaders.cmake).
add_custom_command(
    OUTPUT "${DQ8_UI_FONT_SOURCE}"
    COMMAND "${CMAKE_COMMAND}" "-DINPUT=${DQ8_UI_FONT}" "-DOUTPUT=${DQ8_UI_FONT_SOURCE}"
            -DSYMBOL=kUiFontData -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/Dq8EmbedBinary.cmake"
    DEPENDS "${DQ8_UI_FONT}" "${CMAKE_CURRENT_SOURCE_DIR}/cmake/Dq8EmbedBinary.cmake"
    ${DQ8_DEPENDS_EXPLICIT_ONLY}
    COMMENT "Embedding the menu font"
    VERBATIM)

# The titles' letters, drawn for Rogue Galaxy after the console's own (OFL;
# Rogue Galaxy: added).
set(DQ8_UI_TITLE_FONT "${CMAKE_CURRENT_SOURCE_DIR}/../fonts/rogue-letters/RogueLetters-Regular.ttf")
set(DQ8_UI_TITLE_FONT_SOURCE "${CMAKE_CURRENT_BINARY_DIR}/generated/ui_title_font_data.cpp")
add_custom_command(
    OUTPUT "${DQ8_UI_TITLE_FONT_SOURCE}"
    COMMAND "${CMAKE_COMMAND}" "-DINPUT=${DQ8_UI_TITLE_FONT}" "-DOUTPUT=${DQ8_UI_TITLE_FONT_SOURCE}"
            -DSYMBOL=kUiTitleFontData -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/Dq8EmbedBinary.cmake"
    DEPENDS "${DQ8_UI_TITLE_FONT}" "${CMAKE_CURRENT_SOURCE_DIR}/cmake/Dq8EmbedBinary.cmake"
    ${DQ8_DEPENDS_EXPLICIT_ONLY}
    COMMENT "Embedding the menu's title font"
    VERBATIM)

# The Controls page's controllers (Rogue Galaxy: added; pictures/README.md).
set(DQ8_UI_PAD_SOURCES)
foreach(DQ8_UI_PAD Ps2 Xbox Ps4 Ps5)
    string(TOLOWER "${DQ8_UI_PAD}" DQ8_UI_PAD_NAME)
    set(DQ8_UI_PAD_INPUT "${CMAKE_CURRENT_SOURCE_DIR}/pictures/pad_${DQ8_UI_PAD_NAME}.png")
    set(DQ8_UI_PAD_SOURCE "${CMAKE_CURRENT_BINARY_DIR}/generated/ui_pad_${DQ8_UI_PAD_NAME}_data.cpp")
    add_custom_command(
        OUTPUT "${DQ8_UI_PAD_SOURCE}"
        COMMAND "${CMAKE_COMMAND}" "-DINPUT=${DQ8_UI_PAD_INPUT}" "-DOUTPUT=${DQ8_UI_PAD_SOURCE}"
                "-DSYMBOL=kUiPad${DQ8_UI_PAD}Data" -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/Dq8EmbedBinary.cmake"
        DEPENDS "${DQ8_UI_PAD_INPUT}" "${CMAKE_CURRENT_SOURCE_DIR}/cmake/Dq8EmbedBinary.cmake"
        ${DQ8_DEPENDS_EXPLICIT_ONLY}
        COMMENT "Embedding the menu's controller (${DQ8_UI_PAD})"
        VERBATIM)
    list(APPEND DQ8_UI_PAD_SOURCES "${DQ8_UI_PAD_SOURCE}")
endforeach()

add_library(dq8_ui STATIC
    src/ui/ui_glyphs.cpp
    src/ui/ui_menu.cpp
    src/ui/ui_overlay.cpp
    src/ui/ui_pad_picture.cpp
    src/ui/ui_pages.cpp
    src/ui/ui_rows.cpp
    src/ui/ui_script.cpp
    src/ui/ui_settings.cpp
    src/ui/ui_style.cpp
    src/ui/ui_widgets.cpp
    "${DQ8_UI_FONT_SOURCE}"
    "${DQ8_UI_TITLE_FONT_SOURCE}"
    ${DQ8_UI_PAD_SOURCES}
)
target_link_libraries(dq8_ui PUBLIC dq8_gfx_sdlgpu dq8_imgui)
