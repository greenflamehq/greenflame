cmake_minimum_required(VERSION 3.26)

# GoogleTest: fetch at configure time (requires network on first run or when cache is missing)
include(FetchContent)
FetchContent_Declare(
    googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG        v1.14.0
    GIT_SHALLOW    TRUE
)
# Windows: prevent overriding parent project's compiler/linker settings
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)
if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    foreach(greenflame_gtest_target gtest gtest_main gmock gmock_main)
        target_compile_options(${greenflame_gtest_target} PRIVATE /WX-)
    endforeach()
endif()

add_executable(greenflame_tests
    geometry_tests.cpp
    monitor_policy_tests.cpp
    overlay_surface_layout_tests.cpp
    rect_from_points_tests.cpp
    virtual_screen_rect_tests.cpp
    pixel_ops_tests.cpp
    bmp_tests.cpp
    dpi_scale_tests.cpp
    selection_handles_tests.cpp
    snap_to_edges_tests.cpp
    snap_edge_builder_tests.cpp
    save_image_policy_tests.cpp
    string_utils_tests.cpp
    window_filter_tests.cpp
    output_path_tests.cpp
    cli_options_tests.cpp
    cli_annotation_import_tests.cpp
    app_config_tests.cpp
    annotation_hit_test_tests.cpp
    obfuscate_raster_tests.cpp
    obfuscate_patch_cache_tests.cpp
    bubble_annotation_tests.cpp
    freehand_smoothing_tests.cpp
    mouse_move_history_tests.cpp
    annotation_tool_tests.cpp
    line_spline_tests.cpp
    annotation_edit_interaction_tests.cpp
    annotation_controller_tests.cpp
    annotation_style_edit_tests.cpp
    overlay_property_ui_tests.cpp
    selection_wheel_tests.cpp
    text_annotation_redit_tests.cpp
    text_draft_buffer_tests.cpp
    spell_check_tests.cpp
    text_html_tests.cpp
    text_rtf_tests.cpp
    color_picker_tests.cpp
    overlay_controller_tests.cpp
    app_controller_tests.cpp
    undo_stack_tests.cpp
    toolbar_placement_tests.cpp
    frame_stats_tests.cpp
    overlay_animation_tests.cpp
)
target_compile_definitions(greenflame_tests PRIVATE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    UNICODE
    _UNICODE
    $<$<CONFIG:Debug>:DEBUG>
)
set_target_properties(greenflame_tests PROPERTIES
    WIN32_EXECUTABLE FALSE  # console app (main), not GUI (WinMain)
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)
target_precompile_headers(greenflame_tests PRIVATE
    "$<$<COMPILE_LANGUAGE:CXX>:${CMAKE_CURRENT_SOURCE_DIR}/pch.h>"
)
greenflame_set_warnings(greenflame_tests)
if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    target_compile_options(greenflame_tests PRIVATE -Wno-global-constructors)
    if(GREENFLAME_ENABLE_COVERAGE)
        target_compile_options(greenflame_tests PRIVATE -fprofile-instr-generate -fcoverage-mapping)
        target_link_options(greenflame_tests PRIVATE -fprofile-instr-generate)
    endif()
endif()
target_link_libraries(greenflame_tests PRIVATE
    greenflame_core
    GTest::gtest_main
    GTest::gmock
)
# One ctest entry for the whole binary. Per-test discovery (gtest_discover_tests)
# started ~980 processes and took ~20 minutes; the binary runs in seconds.
# gtest names each failing test; a crash or hang shows as the last [ RUN ] line.
# ctest --output-on-failure shows it.
add_test(NAME greenflame_tests COMMAND greenflame_tests)
set_tests_properties(greenflame_tests PROPERTIES
    ENVIRONMENT_MODIFICATION "PATH=path_list_append:$<TARGET_RUNTIME_DLL_DIRS:greenflame_tests>"
)
