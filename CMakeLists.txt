cmake_minimum_required(VERSION 3.26)
project(greenflame VERSION 1.0.2 LANGUAGES C CXX)

# So the IDE (and clangd) can find includes for all targets, including tests.
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(GREENFLAME_ENABLE_TIME_TRACE
    "Emit Clang -ftime-trace JSON files during compilation"
    OFF
)
option(GREENFLAME_ENABLE_COVERAGE
    "Instrument greenflame_core and tests for LLVM source coverage (Clang only)"
    OFF
)
option(GREENFLAME_BUILD_BENCH
    "Build greenflame_render_bench (overlay render benchmark, see docs/testing.md)"
    ON
)
option(GREENFLAME_ENABLE_DEBUG_LOG
    "Write diagnostic logs to %TEMP%/greenflame-debug.log (defines GREENFLAME_LOG)"
    OFF
)
option(GREENFLAME_ENABLE_SUPERLUMINAL
    "Enable Superluminal Performance API instrumentation"
    OFF
)
set(GREENFLAME_SUPERLUMINAL_API_ROOT
    "C:/Program Files/Superluminal/Performance/API"
    CACHE PATH "Root directory of the Superluminal Performance API install"
)

if(GREENFLAME_ENABLE_SUPERLUMINAL)
    set(greenflame_superluminal_api_root "${GREENFLAME_SUPERLUMINAL_API_ROOT}")
    file(TO_CMAKE_PATH "${greenflame_superluminal_api_root}"
         greenflame_superluminal_api_root)
    list(PREPEND CMAKE_MODULE_PATH "${greenflame_superluminal_api_root}")
    set(SuperluminalAPI_ROOT "${greenflame_superluminal_api_root}")
    find_package(SuperluminalAPI REQUIRED)

    add_library(greenflame_superluminal INTERFACE)
    target_compile_definitions(greenflame_superluminal INTERFACE
        GREENFLAME_ENABLE_SUPERLUMINAL=1
    )
    target_link_libraries(greenflame_superluminal INTERFACE
        SuperluminalAPI
    )
endif()

# We control warnings per-target already, so keep the global flag disabled
# to avoid breaking builds on third-party code.
set(CMAKE_COMPILE_WARNING_AS_ERROR OFF)

if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    include(CheckCXXCompilerFlag)
    check_cxx_compiler_flag(-Wno-nrvo GREENFLAME_HAS_WNO_NRVO)
endif()

# Keep the app as a GUI subsystem executable on Windows.
set(CMAKE_WIN32_EXECUTABLE ON)

# -----------------------------
# Version and metadata (single source of truth)
# -----------------------------
set(GREENFLAME_VERSION_TWEAK 1 CACHE STRING "Fourth version component for Windows resources")
set(GREENFLAME_FILE_VERSION_COMMA
    "${PROJECT_VERSION_MAJOR},${PROJECT_VERSION_MINOR},${PROJECT_VERSION_PATCH},${GREENFLAME_VERSION_TWEAK}"
)
set(GREENFLAME_FILE_VERSION_DOTTED
    "${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}.${PROJECT_VERSION_PATCH}.${GREENFLAME_VERSION_TWEAK}"
)
if(DEFINED CACHE{GREENFLAME_PRODUCT_VERSION})
    message(WARNING
        "Ignoring stale GREENFLAME_PRODUCT_VERSION cache entry; use "
        "GREENFLAME_PRODUCT_VERSION_OVERRIDE for release builds."
    )
    unset(GREENFLAME_PRODUCT_VERSION CACHE)
endif()
set(greenflame_product_version_override "")
if(DEFINED CACHE{GREENFLAME_PRODUCT_VERSION_OVERRIDE})
    set(greenflame_product_version_override
        "${GREENFLAME_PRODUCT_VERSION_OVERRIDE}")
    unset(GREENFLAME_PRODUCT_VERSION_OVERRIDE CACHE)
endif()
if(greenflame_product_version_override STREQUAL "")
    set(GREENFLAME_PRODUCT_VERSION "${PROJECT_VERSION}")
else()
    set(GREENFLAME_PRODUCT_VERSION "${greenflame_product_version_override}")
endif()

set(GREENFLAME_COMPANY_NAME "Jocelyn Legault" CACHE STRING "Company name in VERSIONINFO")
set(GREENFLAME_PRODUCT_NAME "Greenflame" CACHE STRING "Product name in VERSIONINFO")
set(GREENFLAME_FILE_DESCRIPTION "Greenflame Screenshot Tool" CACHE STRING "File description in VERSIONINFO")
set(GREENFLAME_COPYRIGHT "Copyright (C) 2026 Jocelyn Legault" CACHE STRING "Copyright in VERSIONINFO")
set(GREENFLAME_INTERNAL_NAME "greenflame.exe" CACHE STRING "InternalName in VERSIONINFO")
set(GREENFLAME_ORIGINAL_FILENAME "greenflame.exe" CACHE STRING "OriginalFilename in VERSIONINFO")
set(GREENFLAME_MANIFEST_NAME "greenflame" CACHE STRING "Manifest assemblyIdentity name")
set(GREENFLAME_ICON_PATH "${CMAKE_CURRENT_SOURCE_DIR}/resources/greenflame.ico")
file(TO_CMAKE_PATH "${GREENFLAME_ICON_PATH}" GREENFLAME_ICON_PATH)
set(GREENFLAME_FREEHAND_CURSOR_PATH
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/small-crosshair.cur"
)
file(TO_CMAKE_PATH "${GREENFLAME_FREEHAND_CURSOR_PATH}"
     GREENFLAME_FREEHAND_CURSOR_PATH)
set(GREENFLAME_BRUSH_TOOL_GLYPH_PATH
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/brush-mask.png"
)
file(TO_CMAKE_PATH "${GREENFLAME_BRUSH_TOOL_GLYPH_PATH}"
     GREENFLAME_BRUSH_TOOL_GLYPH_PATH)
set(GREENFLAME_HIGHLIGHTER_TOOL_GLYPH_PATH
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/highlighter-mask.png"
)
file(TO_CMAKE_PATH "${GREENFLAME_HIGHLIGHTER_TOOL_GLYPH_PATH}"
     GREENFLAME_HIGHLIGHTER_TOOL_GLYPH_PATH)
set(GREENFLAME_LINE_TOOL_GLYPH_PATH
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/line-mask.png"
)
file(TO_CMAKE_PATH "${GREENFLAME_LINE_TOOL_GLYPH_PATH}"
     GREENFLAME_LINE_TOOL_GLYPH_PATH)
set(GREENFLAME_ARROW_TOOL_GLYPH_PATH
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/arrow-mask.png"
)
file(TO_CMAKE_PATH "${GREENFLAME_ARROW_TOOL_GLYPH_PATH}"
     GREENFLAME_ARROW_TOOL_GLYPH_PATH)
set(GREENFLAME_RECTANGLE_TOOL_GLYPH_PATH
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/rectangle-mask.png"
)
file(TO_CMAKE_PATH "${GREENFLAME_RECTANGLE_TOOL_GLYPH_PATH}"
     GREENFLAME_RECTANGLE_TOOL_GLYPH_PATH)
set(GREENFLAME_FILLED_RECTANGLE_TOOL_GLYPH_PATH
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/filled_rectangle-mask.png"
)
file(TO_CMAKE_PATH "${GREENFLAME_FILLED_RECTANGLE_TOOL_GLYPH_PATH}"
     GREENFLAME_FILLED_RECTANGLE_TOOL_GLYPH_PATH)
set(GREENFLAME_ELLIPSE_TOOL_GLYPH_PATH
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/ellipse-mask.png"
)
file(TO_CMAKE_PATH "${GREENFLAME_ELLIPSE_TOOL_GLYPH_PATH}"
     GREENFLAME_ELLIPSE_TOOL_GLYPH_PATH)
set(GREENFLAME_FILLED_ELLIPSE_TOOL_GLYPH_PATH
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/filled_ellipse-mask.png"
)
file(TO_CMAKE_PATH "${GREENFLAME_FILLED_ELLIPSE_TOOL_GLYPH_PATH}"
     GREENFLAME_FILLED_ELLIPSE_TOOL_GLYPH_PATH)
set(GREENFLAME_OBFUSCATE_TOOL_GLYPH_PATH
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/obfuscate-mask.png"
)
file(TO_CMAKE_PATH "${GREENFLAME_OBFUSCATE_TOOL_GLYPH_PATH}"
     GREENFLAME_OBFUSCATE_TOOL_GLYPH_PATH)
set(GREENFLAME_TEXT_TOOL_GLYPH_PATH
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/text-mask.png"
)
file(TO_CMAKE_PATH "${GREENFLAME_TEXT_TOOL_GLYPH_PATH}"
     GREENFLAME_TEXT_TOOL_GLYPH_PATH)
set(GREENFLAME_HELP_TOOL_GLYPH_PATH
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/help-mask.png"
)
file(TO_CMAKE_PATH "${GREENFLAME_HELP_TOOL_GLYPH_PATH}"
     GREENFLAME_HELP_TOOL_GLYPH_PATH)
set(GREENFLAME_BUBBLE_TOOL_GLYPH_PATH
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/bubble-mask.png"
)
file(TO_CMAKE_PATH "${GREENFLAME_BUBBLE_TOOL_GLYPH_PATH}"
     GREENFLAME_BUBBLE_TOOL_GLYPH_PATH)
set(GREENFLAME_CURSOR_TOOL_GLYPH_PATH
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/cursor-mask.png"
)
file(TO_CMAKE_PATH "${GREENFLAME_CURSOR_TOOL_GLYPH_PATH}"
     GREENFLAME_CURSOR_TOOL_GLYPH_PATH)
set(GREENFLAME_PIN_TOOL_GLYPH_PATH
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/pin-mask.png"
)
file(TO_CMAKE_PATH "${GREENFLAME_PIN_TOOL_GLYPH_PATH}"
     GREENFLAME_PIN_TOOL_GLYPH_PATH)
set(GREENFLAME_LINE_ARROW_TOOL_GLYPH_PATH
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/line_arrow-mask.png"
)
file(TO_CMAKE_PATH "${GREENFLAME_LINE_ARROW_TOOL_GLYPH_PATH}"
     GREENFLAME_LINE_ARROW_TOOL_GLYPH_PATH)
set(GREENFLAME_LINE_START_TOOL_GLYPH_PATH
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/line_start-mask.png"
)
file(TO_CMAKE_PATH "${GREENFLAME_LINE_START_TOOL_GLYPH_PATH}"
     GREENFLAME_LINE_START_TOOL_GLYPH_PATH)
set(GREENFLAME_LINE_BOTH_TOOL_GLYPH_PATH
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/line_both-mask.png"
)
file(TO_CMAKE_PATH "${GREENFLAME_LINE_BOTH_TOOL_GLYPH_PATH}"
     GREENFLAME_LINE_BOTH_TOOL_GLYPH_PATH)
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/app.manifest.in"
    "${CMAKE_CURRENT_BINARY_DIR}/app.manifest"
    @ONLY
)
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/greenflame.rc.in"
    "${CMAKE_CURRENT_BINARY_DIR}/greenflame.rc"
    @ONLY
)
# Ninja's RC dependency scan sees #include only, not ICON/CURSOR/RCDATA files.
set_property(SOURCE "${CMAKE_CURRENT_BINARY_DIR}/greenflame.rc" APPEND PROPERTY
    OBJECT_DEPENDS
        "${GREENFLAME_ICON_PATH}"
        "${GREENFLAME_FREEHAND_CURSOR_PATH}"
        "${GREENFLAME_BRUSH_TOOL_GLYPH_PATH}"
        "${GREENFLAME_HIGHLIGHTER_TOOL_GLYPH_PATH}"
        "${GREENFLAME_LINE_TOOL_GLYPH_PATH}"
        "${GREENFLAME_ARROW_TOOL_GLYPH_PATH}"
        "${GREENFLAME_RECTANGLE_TOOL_GLYPH_PATH}"
        "${GREENFLAME_FILLED_RECTANGLE_TOOL_GLYPH_PATH}"
        "${GREENFLAME_ELLIPSE_TOOL_GLYPH_PATH}"
        "${GREENFLAME_FILLED_ELLIPSE_TOOL_GLYPH_PATH}"
        "${GREENFLAME_OBFUSCATE_TOOL_GLYPH_PATH}"
        "${GREENFLAME_TEXT_TOOL_GLYPH_PATH}"
        "${GREENFLAME_HELP_TOOL_GLYPH_PATH}"
        "${GREENFLAME_BUBBLE_TOOL_GLYPH_PATH}"
        "${GREENFLAME_CURSOR_TOOL_GLYPH_PATH}"
        "${GREENFLAME_PIN_TOOL_GLYPH_PATH}"
        "${GREENFLAME_LINE_ARROW_TOOL_GLYPH_PATH}"
        "${GREENFLAME_LINE_START_TOOL_GLYPH_PATH}"
        "${GREENFLAME_LINE_BOTH_TOOL_GLYPH_PATH}")
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/version_string.h.in"
    "${CMAKE_CURRENT_BINARY_DIR}/version_string.h"
    @ONLY
)

# Shared warning set for every greenflame target. Per-target extras (coverage,
# -Wno-global-constructors on tests) stay at the call site.
function(greenflame_set_warnings target)
    if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
        target_compile_options(${target} PRIVATE
            -Wall
            -Wextra
            -Wpedantic
            -Werror
            -Wno-c++98-compat
            -Wno-c++98-compat-pedantic
            -Wno-pre-c++14-compat
            -Wno-pre-c++17-compat
            -Wno-pre-c++20-compat
            -Wno-implicit-int-float-conversion
            -Wno-switch-default
            -Wno-language-extension-token
            -Wno-padded
        )
        if(GREENFLAME_HAS_WNO_NRVO)
            target_compile_options(${target} PRIVATE -Wno-nrvo)
        endif()
        if(GREENFLAME_ENABLE_TIME_TRACE)
            target_compile_options(${target} PRIVATE -ftime-trace)
        endif()
    elseif(MSVC)
        target_compile_options(${target} PRIVATE
            /Wall
            /WX
            /wd4355 # 'this': used in base member initializer list
            /wd4514 # 'function' : unreferenced inline function has been removed
            /wd4710 # 'function' : function not inlined
            /wd4711 # 'function' : function selected for automatic inline expansion
            /wd4820 # 'bytes' bytes padding added after construct 'member_name'
            /wd5045 # Compiler will insert Spectre mitigation for memory load if /Qspectre switch specified
            /external:W0
            /external:anglebrackets
            /permissive-
            /Zc:__cplusplus
        )
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Werror)
    endif()
endfunction()

# -----------------------------
# greenflame_core (testable library)
# -----------------------------
add_library(greenflame_core STATIC
    src/greenflame_core/rect_px.cpp
    src/greenflame_core/rect_px.h
    src/greenflame_core/cli_options.cpp
    src/greenflame_core/cli_options.h
    src/greenflame_core/cli_annotation_import.cpp
    src/greenflame_core/cli_annotation_import.h
    src/greenflame_core/app_controller.cpp
    src/greenflame_core/app_controller.h
    src/greenflame_core/app_config.cpp
    src/greenflame_core/app_config.h
    src/greenflame_core/app_config_json.cpp
    src/greenflame_core/app_config_json.h
    src/greenflame_core/app_services.h
    src/greenflame_core/process_exit_code.h
    src/greenflame_core/window_capture_backend.h
    src/greenflame_core/monitor_rules.cpp
    src/greenflame_core/monitor_rules.h
    src/greenflame_core/overlay_surface_layout.cpp
    src/greenflame_core/overlay_surface_layout.h
    src/greenflame_core/pixel_ops.cpp
    src/greenflame_core/pixel_ops.h
    src/greenflame_core/bmp.cpp
    src/greenflame_core/bmp.h
    src/greenflame_core/frame_stats.cpp
    src/greenflame_core/frame_stats.h
    src/greenflame_core/overlay_animation.h
    src/greenflame_core/selection_handles.cpp
    src/greenflame_core/selection_handles.h
    src/greenflame_core/snap_to_edges.cpp
    src/greenflame_core/snap_to_edges.h
    src/greenflame_core/snap_edge_builder.cpp
    src/greenflame_core/snap_edge_builder.h
    src/greenflame_core/save_image_policy.cpp
    src/greenflame_core/save_image_policy.h
    src/greenflame_core/string_utils.cpp
    src/greenflame_core/string_utils.h
    src/greenflame_core/window_filter.cpp
    src/greenflame_core/window_filter.h
    src/greenflame_core/window_query.h
    src/greenflame_core/output_path.cpp
    src/greenflame_core/output_path.h
    src/greenflame_core/annotation_commands.cpp
    src/greenflame_core/annotation_commands.h
    src/greenflame_core/annotation_controller.cpp
    src/greenflame_core/annotation_controller.h
    src/greenflame_core/annotation_edit_interaction.cpp
    src/greenflame_core/annotation_edit_interaction.h
    src/greenflame_core/annotation_hit_test.cpp
    src/greenflame_core/annotation_hit_test.h
    src/greenflame_core/annotation_types.h
    src/greenflame_core/annotation_tool.h
    src/greenflame_core/obfuscate_annotation_types.h
    src/greenflame_core/obfuscate_patch_cache.cpp
    src/greenflame_core/obfuscate_patch_cache.h
    src/greenflame_core/obfuscate_raster.cpp
    src/greenflame_core/obfuscate_raster.h
    src/greenflame_core/text_annotation_types.h
    src/greenflame_core/text_layout_engine.h
    src/greenflame_core/text_edit_controller.cpp
    src/greenflame_core/text_edit_controller.h
    src/greenflame_core/spell_check_service.h
    src/greenflame_core/text_html.cpp
    src/greenflame_core/text_html.h
    src/greenflame_core/text_rtf.cpp
    src/greenflame_core/text_rtf.h
    src/greenflame_core/text_annotation_tool.cpp
    src/greenflame_core/text_annotation_tool.h
    src/greenflame_core/bubble_annotation_types.cpp
    src/greenflame_core/bubble_annotation_types.h
    src/greenflame_core/bubble_annotation_tool.cpp
    src/greenflame_core/bubble_annotation_tool.h
    src/greenflame_core/freehand_annotation_tool.cpp
    src/greenflame_core/freehand_annotation_tool.h
    src/greenflame_core/freehand_smoothing.cpp
    src/greenflame_core/freehand_smoothing.h
    src/greenflame_core/mouse_move_history.cpp
    src/greenflame_core/mouse_move_history.h
    src/greenflame_core/line_annotation_tool.cpp
    src/greenflame_core/line_annotation_tool.h
    src/greenflame_core/line_spline.cpp
    src/greenflame_core/line_spline.h
    src/greenflame_core/obfuscate_annotation_tool.cpp
    src/greenflame_core/obfuscate_annotation_tool.h
    src/greenflame_core/ellipse_annotation_tool.cpp
    src/greenflame_core/ellipse_annotation_tool.h
    src/greenflame_core/rectangle_annotation_tool.cpp
    src/greenflame_core/rectangle_annotation_tool.h
    src/greenflame_core/annotation_tool_registry.cpp
    src/greenflame_core/annotation_tool_registry.h
    src/greenflame_core/annotation_palette.h
    src/greenflame_core/selection_wheel.cpp
    src/greenflame_core/selection_wheel.h
    src/greenflame_core/overlay_property_ui.cpp
    src/greenflame_core/overlay_property_ui.h
    src/greenflame_core/color_picker.cpp
    src/greenflame_core/color_picker.h
    src/greenflame_core/overlay_controller.cpp
    src/greenflame_core/overlay_controller.h
    src/greenflame_core/overlay_help_content.h
    src/greenflame_core/obfuscate_risk_warning.h
    src/greenflame_core/command.h
    src/greenflame_core/undo_stack.cpp
    src/greenflame_core/undo_stack.h
    src/greenflame_core/modification_command.h
    src/greenflame_core/toolbar_placement.h
    src/greenflame_core/toolbar_placement.cpp
)

# Allow includes like: #include "greenflame_core/rect_px.h"
target_include_directories(greenflame_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_compile_definitions(greenflame_core PRIVATE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    UNICODE
    _UNICODE
    $<$<CONFIG:Debug>:DEBUG>
)

target_precompile_headers(greenflame_core PRIVATE
    "$<$<COMPILE_LANGUAGE:CXX>:${CMAKE_CURRENT_SOURCE_DIR}/src/greenflame_core/pch.h>"
)

target_link_libraries(greenflame_core PRIVATE
    yyjson
)

if(GREENFLAME_ENABLE_SUPERLUMINAL)
    target_link_libraries(greenflame_core PUBLIC
        greenflame_superluminal
    )
endif()

greenflame_set_warnings(greenflame_core)
if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang" AND GREENFLAME_ENABLE_COVERAGE)
    target_compile_options(greenflame_core PRIVATE -fprofile-instr-generate -fcoverage-mapping)
endif()

# -----------------------------
# Tests
# -----------------------------
include(CTest)
if(BUILD_TESTING)
    set(greenflame_expected_product_version "${PROJECT_VERSION}")
    if(NOT greenflame_product_version_override STREQUAL "")
        set(greenflame_expected_product_version
            "${greenflame_product_version_override}")
    endif()
    add_test(
        NAME greenflame_version_metadata_matches_project
        COMMAND
            "${CMAKE_COMMAND}"
            "-DGREENFLAME_EXPECTED_PRODUCT_VERSION=${greenflame_expected_product_version}"
            "-DGREENFLAME_VERSION_HEADER=${CMAKE_CURRENT_BINARY_DIR}/version_string.h"
            "-DGREENFLAME_RC_FILE=${CMAKE_CURRENT_BINARY_DIR}/greenflame.rc"
            -P
            "${CMAKE_CURRENT_SOURCE_DIR}/scripts/check_version_metadata.cmake"
    )
    add_test(
        NAME greenflame_installer_contract
        COMMAND
            "${CMAKE_COMMAND}"
            "-DGREENFLAME_CMAKELISTS=${CMAKE_CURRENT_SOURCE_DIR}/CMakeLists.txt"
            "-DGREENFLAME_INSTALLER_SCRIPT=${CMAKE_CURRENT_SOURCE_DIR}/installer/greenflame.nsi.in"
            "-DGREENFLAME_PATH_HELPER_SCRIPT=${CMAKE_CURRENT_SOURCE_DIR}/installer/update_path.ps1"
            -P
            "${CMAKE_CURRENT_SOURCE_DIR}/scripts/check_installer_contract.cmake"
    )
    add_test(
        NAME greenflame_toolbar_glyph_assets
        COMMAND
            "${CMAKE_COMMAND}"
            "-DGREENFLAME_RESOURCES_DIR=${CMAKE_CURRENT_SOURCE_DIR}/resources"
            -P
            "${CMAKE_CURRENT_SOURCE_DIR}/scripts/check_toolbar_glyphs.cmake"
    )
    add_subdirectory(tests)
endif()

# -----------------------------
# yyjson (strict RFC-8259 JSON)
# -----------------------------
include(FetchContent)
set(YYJSON_INSTALL OFF CACHE BOOL "" FORCE)
set(YYJSON_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(YYJSON_DISABLE_NON_STANDARD OFF CACHE BOOL "" FORCE)
set(YYJSON_DISABLE_UTILS ON CACHE BOOL "" FORCE)
set(YYJSON_DISABLE_FILE ON CACHE BOOL "" FORCE)
FetchContent_Declare(
    yyjson
    GIT_REPOSITORY https://github.com/ibireme/yyjson.git
    GIT_TAG        6447536015f3d600f3d65323b10976103b337ca7 # 0.13.0
    SYSTEM
)
FetchContent_MakeAvailable(yyjson)
target_compile_definitions(yyjson PRIVATE
    YYJSON_READER_DEPTH_LIMIT=64
    YYJSON_WRITER_DEPTH_LIMIT=64
)

# -----------------------------
# greenflame_render (Direct2D overlay paint; linked by the app and the bench)
# -----------------------------
add_library(greenflame_render STATIC
    src/greenflame/win/overlay_button.h
    src/greenflame/win/overlay_button.cpp
    src/greenflame/win/overlay_panel_chrome.h
    src/greenflame/win/overlay_top_layer.h
    src/greenflame/win/ui_palette.h
    src/greenflame/win/d2d_overlay_resources.h
    src/greenflame/win/d2d_overlay_resources.cpp
    src/greenflame/win/d2d_annotation_draw.h
    src/greenflame/win/d2d_annotation_draw.cpp
    src/greenflame/win/d2d_draw_helpers.h
    src/greenflame/win/d2d_paint.h
    src/greenflame/win/d2d_paint.cpp
    src/greenflame/win/debug_log.cpp
    src/greenflame/win/debug_log.h
    src/greenflame/win/display_queries.cpp
    src/greenflame/win/display_queries.h
    src/greenflame/win/gdi_capture.cpp
    src/greenflame/win/gdi_capture.h
    src/greenflame/win/annotation_capture_renderer.h
    src/greenflame/win/annotation_capture_renderer.cpp
    src/greenflame/win/obfuscate_preview.h
    src/greenflame/win/obfuscate_preview.cpp
)

target_include_directories(greenflame_render PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/src/greenflame
)

# The debug log lives in this library; every target that links it must agree on
# GREENFLAME_LOG, so it is public.
if(GREENFLAME_ENABLE_DEBUG_LOG)
    target_compile_definitions(greenflame_render PUBLIC GREENFLAME_LOG)
endif()
target_compile_definitions(greenflame_render PRIVATE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    UNICODE
    _UNICODE
    $<$<CONFIG:Debug>:DEBUG>
)

target_precompile_headers(greenflame_render PRIVATE
    "$<$<COMPILE_LANGUAGE:CXX>:${CMAKE_CURRENT_SOURCE_DIR}/src/greenflame/pch.h>"
)

greenflame_set_warnings(greenflame_render)

target_link_libraries(greenflame_render PUBLIC
    greenflame_core
    d2d1
    dwrite
    d3d11
    dxgi
    dxguid  # CLSID_D2D1ArithmeticComposite and other D2D effect GUIDs
    windowsapp
    # GDI capture and the software annotation renderer (Save, Copy, obfuscate
    # sources)
    user32
    gdi32
    shcore
    Windowscodecs
    ole32
)

# -----------------------------
# greenflame (Win32 GUI app)
# -----------------------------
add_executable(greenflame WIN32
    src/greenflame/main.cpp
    src/greenflame/console_output.cpp
    src/greenflame/console_output.h
    src/greenflame/greenflame_app.cpp
    src/greenflame/greenflame_app.h
    src/greenflame/app_config_store.cpp
    src/greenflame/app_config_store.h
    src/greenflame/win/save_image.cpp
    src/greenflame/win/wgc_window_capture.cpp
    src/greenflame/win/wgc_window_capture.h
    src/greenflame/win/overlay_color_picker_dialog.cpp
    src/greenflame/win/overlay_color_picker_dialog.h
    src/greenflame/win/overlay_help_overlay.cpp
    src/greenflame/win/overlay_help_overlay.h
    src/greenflame/win/overlay_panel_chrome.cpp
    src/greenflame/win/overlay_warning_dialog.cpp
    src/greenflame/win/overlay_warning_dialog.h
    src/greenflame/win/overlay_window.cpp
    src/greenflame/win/overlay_window.h
    src/greenflame/win/pinned_image_window.cpp
    src/greenflame/win/pinned_image_window.h
    src/greenflame/win/pinned_image_manager.cpp
    src/greenflame/win/pinned_image_manager.h
    src/greenflame/win/about_dialog.cpp
    src/greenflame/win/about_dialog.h
    src/greenflame/win/startup_launch.cpp
    src/greenflame/win/startup_launch.h
    src/greenflame/win/tray_window.cpp
    src/greenflame/win/tray_window.h
    src/greenflame/win/window_query.cpp
    src/greenflame/win/window_query.h
    src/greenflame/win/win32_services.cpp
    src/greenflame/win/win32_services.h
    src/greenflame/win/win32_spell_check_service.cpp
    src/greenflame/win/d2d_text_layout_engine.h
    src/greenflame/win/d2d_text_layout_engine.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/app.manifest
    ${CMAKE_CURRENT_BINARY_DIR}/greenflame.rc
)

target_include_directories(greenflame PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/src/greenflame
    ${CMAKE_CURRENT_BINARY_DIR}
)

# Optional temp-file debug/crash logging for local investigation
# (-DGREENFLAME_ENABLE_DEBUG_LOG=ON; see docs/testing.md).
if(GREENFLAME_ENABLE_DEBUG_LOG)
    target_compile_definitions(greenflame PRIVATE GREENFLAME_LOG)
endif()
target_compile_definitions(greenflame PRIVATE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    UNICODE
    _UNICODE
    $<$<CONFIG:Debug>:DEBUG>
)

target_precompile_headers(greenflame PRIVATE
    "$<$<COMPILE_LANGUAGE:CXX>:${CMAKE_CURRENT_SOURCE_DIR}/src/greenflame/pch.h>"
)

greenflame_set_warnings(greenflame)

target_link_libraries(greenflame PRIVATE
    greenflame_render
    greenflame_core

    # Win32 basics
    user32
    gdi32
    shcore
    shell32
    advapi32
    dwmapi
    wtsapi32
    comdlg32
    Windowscodecs
    ole32
    gdiplus
    d2d1
    dwrite
    d3d11
    dxgi
    dxguid  # CLSID_D2D1ArithmeticComposite and other D2D effect GUIDs
    windowsapp
)

target_link_options(greenflame PRIVATE
    /DEPENDENTLOADFLAG:0x800
    /DYNAMICBASE
    /NXCOMPAT
    /HIGHENTROPYVA
)

if(GREENFLAME_ENABLE_SUPERLUMINAL)
    target_link_libraries(greenflame PRIVATE
        greenflame_superluminal
    )
endif()

# -----------------------------
# Link-Time Optimization (release builds only)
# -----------------------------
if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    # Full LTO: TUs emit LLVM bitcode; lld-link merges and optimizes at link time.
    foreach(_lto_tgt greenflame_core greenflame_render greenflame)
        target_compile_options(${_lto_tgt} PRIVATE $<$<CONFIG:Release>:-flto=full>)
    endforeach()
    target_link_options(greenflame PRIVATE $<$<CONFIG:Release>:-flto=full>)
elseif(MSVC)
    # Whole Program Optimisation: /GL at compile time, /LTCG at link time.
    set_property(TARGET greenflame_core PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)
    set_property(TARGET greenflame_render PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)
    set_property(TARGET greenflame      PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)
endif()

if(GREENFLAME_BUILD_BENCH)
    add_subdirectory(bench)
endif()

# -----------------------------
# Installer
# -----------------------------
find_program(MAKENSIS_EXECUTABLE
    NAMES makensis makensis.exe
    HINTS
        "C:/Program Files (x86)/NSIS"
        "C:/Program Files (x86)/NSIS/Bin"
        "C:/Program Files/NSIS"
        "C:/Program Files/NSIS/Bin"
)

set(greenflame_installer_name
    "greenflame-${GREENFLAME_PRODUCT_VERSION}-win-x64.exe"
)
set(greenflame_installer_path
    "${CMAKE_CURRENT_BINARY_DIR}/${greenflame_installer_name}"
)
file(TO_CMAKE_PATH "${GREENFLAME_ICON_PATH}" GREENFLAME_INSTALLER_ICON_PATH)
file(TO_CMAKE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE" GREENFLAME_LICENSE_PATH)
file(TO_NATIVE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/installer/update_path.ps1"
     GREENFLAME_PATH_HELPER_PATH)
file(TO_CMAKE_PATH "${greenflame_installer_path}" GREENFLAME_INSTALLER_PATH)

configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/installer/greenflame.nsi.in"
    "${CMAKE_CURRENT_BINARY_DIR}/greenflame.nsi"
    @ONLY
)

if(MAKENSIS_EXECUTABLE)
    add_custom_command(
        OUTPUT "${greenflame_installer_path}"
        COMMAND
            "${MAKENSIS_EXECUTABLE}"
            "/V2"
            "/DGREENFLAME_EXE_PATH=$<SHELL_PATH:$<TARGET_FILE:greenflame>>"
            "${CMAKE_CURRENT_BINARY_DIR}/greenflame.nsi"
        DEPENDS
            greenflame
            "${CMAKE_CURRENT_SOURCE_DIR}/installer/greenflame.nsi.in"
            "${CMAKE_CURRENT_SOURCE_DIR}/installer/update_path.ps1"
            "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE"
            "${GREENFLAME_ICON_PATH}"
        VERBATIM
        COMMENT "Building ${greenflame_installer_name}"
    )

    add_custom_target(greenflame_installer DEPENDS "${greenflame_installer_path}")
else()
    add_custom_target(greenflame_installer
        COMMAND
            "${CMAKE_COMMAND}" -E echo
            "NSIS makensis.exe is required to build the installer target."
        COMMAND "${CMAKE_COMMAND}" -E false
    )
endif()
add_custom_target(installer DEPENDS greenflame_installer)
