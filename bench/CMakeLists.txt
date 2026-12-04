# greenflame_render_bench: offscreen overlay render benchmark and present-floor
# probe. See docs/testing.md "Overlay performance".
add_executable(greenflame_render_bench
    pch.h
    render_bench.cpp
)
set_target_properties(greenflame_render_bench PROPERTIES
    WIN32_EXECUTABLE FALSE  # console app (main), not GUI (WinMain)
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)
target_compile_definitions(greenflame_render_bench PRIVATE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    UNICODE
    _UNICODE
    $<$<CONFIG:Debug>:DEBUG>
)
target_precompile_headers(greenflame_render_bench PRIVATE
    "$<$<COMPILE_LANGUAGE:CXX>:${CMAKE_CURRENT_SOURCE_DIR}/pch.h>"
)
greenflame_set_warnings(greenflame_render_bench)
target_link_libraries(greenflame_render_bench PRIVATE
    greenflame_render
    user32
    gdi32
    winmm
)

if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    target_compile_options(greenflame_render_bench PRIVATE $<$<CONFIG:Release>:-flto=full>)
    target_link_options(greenflame_render_bench PRIVATE $<$<CONFIG:Release>:-flto=full>)
elseif(MSVC)
    set_property(TARGET greenflame_render_bench
                 PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)
endif()

if(BUILD_TESTING)
    # WARP smoke run: every scenario renders, the readback path writes a BMP, and
    # --diff reads it back. No timing assertions; WARP runs headless on CI runners.
    set(greenflame_bench_smoke_bmp "${CMAKE_CURRENT_BINARY_DIR}/smoke_select.bmp")
    add_test(
        NAME greenflame_render_bench_smoke
        COMMAND greenflame_render_bench
            --adapter warp --layout single-1080 --scenario all --frames 10
            --dump-frame 5 "${greenflame_bench_smoke_bmp}"
    )
    set_tests_properties(greenflame_render_bench_smoke PROPERTIES
        FIXTURES_SETUP greenflame_bench_smoke
    )
    add_test(
        NAME greenflame_render_bench_diff_smoke
        COMMAND greenflame_render_bench
            --diff "${greenflame_bench_smoke_bmp}" "${greenflame_bench_smoke_bmp}"
    )
    set_tests_properties(greenflame_render_bench_diff_smoke PROPERTIES
        FIXTURES_REQUIRED greenflame_bench_smoke
    )

    # Regression: a short stroke drawn and committed first must leave nothing behind
    # in the next stroke's draft. The next stroke's frame must match the same frame
    # when the short stroke was committed without ever being drawn. The short strokes
    # are long enough to feed the smoother but too short for a final point, so no body
    # is drawn (a drawn body's commit reuse may round its own pixels differently).
    # The brush case runs with --annotated: a committed highlighter rebuilds the
    # annotations through the highlighter path.
    set(greenflame_dab_points_highlighter 7)
    set(greenflame_dab_points_brush 5)
    foreach(greenflame_dab_scenario highlighter brush)
        set(greenflame_dab_args
            --adapter warp --layout single-1080 --scenario ${greenflame_dab_scenario}
            --annotated --points-per-frame 16 --frames 10
            --dab ${greenflame_dab_points_${greenflame_dab_scenario}})
        set(greenflame_dab_bmp
            "${CMAKE_CURRENT_BINARY_DIR}/dab_${greenflame_dab_scenario}.bmp")
        set(greenflame_dab_fresh_bmp
            "${CMAKE_CURRENT_BINARY_DIR}/dab_${greenflame_dab_scenario}_fresh.bmp")
        add_test(
            NAME greenflame_render_bench_dab_${greenflame_dab_scenario}_drawn
            COMMAND greenflame_render_bench ${greenflame_dab_args}
                --dump-frame 3 "${greenflame_dab_bmp}"
        )
        add_test(
            NAME greenflame_render_bench_dab_${greenflame_dab_scenario}_fresh
            COMMAND greenflame_render_bench ${greenflame_dab_args} --dab-no-draft
                --dump-frame 3 "${greenflame_dab_fresh_bmp}"
        )
        set_tests_properties(
            greenflame_render_bench_dab_${greenflame_dab_scenario}_drawn
            greenflame_render_bench_dab_${greenflame_dab_scenario}_fresh
            PROPERTIES FIXTURES_SETUP greenflame_bench_dab_${greenflame_dab_scenario}
        )
        add_test(
            NAME greenflame_render_bench_dab_${greenflame_dab_scenario}_diff
            COMMAND greenflame_render_bench
                --diff "${greenflame_dab_bmp}" "${greenflame_dab_fresh_bmp}"
        )
        set_tests_properties(greenflame_render_bench_dab_${greenflame_dab_scenario}_diff
            PROPERTIES FIXTURES_REQUIRED greenflame_bench_dab_${greenflame_dab_scenario}
        )
    endforeach()

    # A committed highlighter rebuilt from scratch (undo, redo) draws its mask in
    # pieces, as the live draft does. Its frame must match the release frame, which
    # reuses the draft's body, but for a few edge pixels at piece joins (2-3 now). One
    # geometry for the whole stroke (the old way) differs on about 10,000 edge pixels.
    set(greenflame_rebuild_max_pixels 100)
    foreach(greenflame_rebuild_smooth on off)
        set(greenflame_rebuild_bmp
            "${CMAKE_CURRENT_BINARY_DIR}/rebuild_${greenflame_rebuild_smooth}.bmp")
        add_test(
            NAME greenflame_render_bench_rebuild_${greenflame_rebuild_smooth}
            COMMAND greenflame_render_bench
                --adapter warp --layout single-1080 --scenario highlighter --annotated
                --smooth ${greenflame_rebuild_smooth} --points-per-frame 16 --frames 10
                --dump-frame 10 "${greenflame_rebuild_bmp}"
        )
        set_tests_properties(greenflame_render_bench_rebuild_${greenflame_rebuild_smooth}
            PROPERTIES FIXTURES_SETUP greenflame_bench_rebuild_${greenflame_rebuild_smooth}
        )
        add_test(
            NAME greenflame_render_bench_rebuild_diff_${greenflame_rebuild_smooth}
            COMMAND greenflame_render_bench
                --diff "${greenflame_rebuild_bmp}" "${greenflame_rebuild_bmp}.rebuild.bmp"
                --max-pixels ${greenflame_rebuild_max_pixels}
        )
        set_tests_properties(
            greenflame_render_bench_rebuild_diff_${greenflame_rebuild_smooth}
            PROPERTIES
                FIXTURES_REQUIRED greenflame_bench_rebuild_${greenflame_rebuild_smooth}
        )
    endforeach()

    # Line, shape and obfuscate drafts draw over the frozen frame, and recomposite
    # where they lie under the dim. Every frame must take that path and match the same
    # frame drawn through the dynamic path. Shapes grow past the selection's and the
    # desktop's edges and shrink back, over the --annotated strokes and a committed
    # obfuscate. The flat arrow's head ends past the selection's edge, so a reach
    # that falls short shows. The obfuscate draft slides across the selection's edges
    # and over the committed one, its raster built from what is under it.
    set(greenflame_draft_args_line --scenario line --arrow)
    set(greenflame_draft_args_flat --scenario line --arrow --flat --past-selection)
    set(greenflame_draft_args_rect --scenario shape --edit-kind rect --past-selection)
    set(greenflame_draft_args_filled_rect
        --scenario shape --edit-kind filled-rect --opacity 50 --past-selection)
    set(greenflame_draft_args_ellipse
        --scenario shape --edit-kind ellipse --opacity 50 --past-selection)
    set(greenflame_draft_args_filled_ellipse
        --scenario shape --edit-kind filled-ellipse --past-selection)
    set(greenflame_draft_args_obfuscate --scenario obfuscate --draft-source)
    foreach(greenflame_draft_case line flat rect filled_rect ellipse filled_ellipse
            obfuscate)
        add_test(
            NAME greenflame_render_bench_draft_${greenflame_draft_case}
            COMMAND greenflame_render_bench --adapter warp --layout single-1080
                --annotated --obfuscations 1 --frames 7 --verify-draft
                ${greenflame_draft_args_${greenflame_draft_case}}
        )
    endforeach()
    # One target per monitor: each target draws only its part of the draft.
    foreach(greenflame_draft_case rect obfuscate)
        add_test(
            NAME greenflame_render_bench_draft_${greenflame_draft_case}_split
            COMMAND greenflame_render_bench --adapter warp --layout jocelyn-desk
                --split-monitors --annotated --obfuscations 1 --frames 7 --verify-draft
                ${greenflame_draft_args_${greenflame_draft_case}}
        )
    endforeach()

    # A highlighter over a lifted window capture tints the capture, not the screenshot
    # under it: frames must match those where the screenshot itself has the capture's
    # pixels. Frame 5 is the live stroke; frame 10 the committed one.
    foreach(greenflame_lifted_frame 5 10)
        set(greenflame_lifted_args
            --adapter warp --layout single-1080 --scenario highlighter --annotated
            --points-per-frame 16 --frames 10 --dump-frame ${greenflame_lifted_frame})
        set(greenflame_lifted_bmp
            "${CMAKE_CURRENT_BINARY_DIR}/lifted_${greenflame_lifted_frame}.bmp")
        set(greenflame_lifted_ref_bmp
            "${CMAKE_CURRENT_BINARY_DIR}/lifted_ref_${greenflame_lifted_frame}.bmp")
        add_test(
            NAME greenflame_render_bench_lifted_${greenflame_lifted_frame}
            COMMAND greenflame_render_bench ${greenflame_lifted_args}
                "${greenflame_lifted_bmp}"
                --lifted
        )
        add_test(
            NAME greenflame_render_bench_lifted_ref_${greenflame_lifted_frame}
            COMMAND greenflame_render_bench ${greenflame_lifted_args}
                "${greenflame_lifted_ref_bmp}" --lifted-as-screenshot
        )
        set_tests_properties(
            greenflame_render_bench_lifted_${greenflame_lifted_frame}
            greenflame_render_bench_lifted_ref_${greenflame_lifted_frame}
            PROPERTIES FIXTURES_SETUP greenflame_bench_lifted_${greenflame_lifted_frame}
        )
        add_test(
            NAME greenflame_render_bench_lifted_diff_${greenflame_lifted_frame}
            COMMAND greenflame_render_bench
                --diff "${greenflame_lifted_bmp}" "${greenflame_lifted_ref_bmp}"
        )
        set_tests_properties(greenflame_render_bench_lifted_diff_${greenflame_lifted_frame}
            PROPERTIES FIXTURES_REQUIRED greenflame_bench_lifted_${greenflame_lifted_frame}
        )
    endforeach()

    # A straightened highlighter bar recomposites in pieces along a long diagonal.
    # The last live frame must show the whole bar: it matches the release frame
    # (the bar committed and drawn as an annotation) up to rounding.
    set(greenflame_straight_args
        --adapter warp --layout single-1080 --scenario highlighter --annotated
        --diagonal --frames 10 --straighten-at 2)
    set(greenflame_straight_live_bmp "${CMAKE_CURRENT_BINARY_DIR}/straight_live.bmp")
    set(greenflame_straight_release_bmp
        "${CMAKE_CURRENT_BINARY_DIR}/straight_release.bmp")
    add_test(
        NAME greenflame_render_bench_straight_live
        COMMAND greenflame_render_bench ${greenflame_straight_args}
            --dump-frame 9 "${greenflame_straight_live_bmp}"
    )
    add_test(
        NAME greenflame_render_bench_straight_release
        COMMAND greenflame_render_bench ${greenflame_straight_args}
            --dump-frame 10 "${greenflame_straight_release_bmp}"
    )
    set_tests_properties(
        greenflame_render_bench_straight_live greenflame_render_bench_straight_release
        PROPERTIES FIXTURES_SETUP greenflame_bench_straight
    )
    add_test(
        NAME greenflame_render_bench_straight_diff
        COMMAND greenflame_render_bench
            --diff "${greenflame_straight_live_bmp}" "${greenflame_straight_release_bmp}"
            --tolerance 2
    )
    set_tests_properties(greenflame_render_bench_straight_diff
        PROPERTIES FIXTURES_REQUIRED greenflame_bench_straight
    )

    # The per-monitor overlay draws each frame into one target per monitor. On the
    # jocelyn-desk layout (laptop at negative x and y=137, two panels), those targets
    # stitched together must match the one-target frame on every monitor pixel, at
    # tolerance 0. The laptop leaves undrawn strips above and below it, so the diff
    # masks to monitor pixels. Frame 2 of 4 puts each draft across a boundary.
    set(greenflame_split_common --adapter warp --layout jocelyn-desk --frames 4)
    set(greenflame_split_freehand --points-per-frame 64 --step 24)
    set(greenflame_split_args_hover --scenario hover)
    set(greenflame_split_args_select --scenario select)
    set(greenflame_split_args_brush --scenario brush ${greenflame_split_freehand})
    set(greenflame_split_args_brush_reverse
        --scenario brush ${greenflame_split_freehand} --reverse)
    set(greenflame_split_args_highlighter
        --scenario highlighter ${greenflame_split_freehand})
    set(greenflame_split_args_highlighter_reverse
        --scenario highlighter ${greenflame_split_freehand} --reverse)
    set(greenflame_split_args_straight
        --scenario highlighter --annotated --diagonal --straighten-at 1)
    set(greenflame_split_args_line --scenario line --annotated --arrow)
    set(greenflame_split_args_obfuscate --scenario obfuscate)
    set(greenflame_split_args_lifted
        --scenario highlighter --annotated --lifted ${greenflame_split_freehand})
    set(greenflame_split_args_steady --scenario steady --annotated)
    set(greenflame_split_args_resize --scenario select --annotated --resize)
    set(greenflame_split_args_move
        --scenario move --annotated --obfuscations 1 --edit-kind highlighter)
    foreach(greenflame_split_case hover select brush brush_reverse highlighter
            highlighter_reverse straight line obfuscate lifted steady resize move)
        set(greenflame_split_name greenflame_render_bench_split_${greenflame_split_case})
        set(greenflame_split_span_bmp
            "${CMAKE_CURRENT_BINARY_DIR}/split_${greenflame_split_case}_span.bmp")
        set(greenflame_split_split_bmp
            "${CMAKE_CURRENT_BINARY_DIR}/split_${greenflame_split_case}_split.bmp")
        add_test(
            NAME ${greenflame_split_name}_span
            COMMAND greenflame_render_bench ${greenflame_split_common}
                ${greenflame_split_args_${greenflame_split_case}}
                --dump-frame 2 "${greenflame_split_span_bmp}"
        )
        add_test(
            NAME ${greenflame_split_name}_split
            COMMAND greenflame_render_bench ${greenflame_split_common}
                ${greenflame_split_args_${greenflame_split_case}} --split-monitors
                --dump-frame 2 "${greenflame_split_split_bmp}"
        )
        set_tests_properties(${greenflame_split_name}_span ${greenflame_split_name}_split
            PROPERTIES FIXTURES_SETUP greenflame_bench_split_${greenflame_split_case}
        )
        add_test(
            NAME ${greenflame_split_name}_diff
            COMMAND greenflame_render_bench --layout jocelyn-desk --mask-monitors
                --diff "${greenflame_split_span_bmp}" "${greenflame_split_split_bmp}"
        )
        set_tests_properties(${greenflame_split_name}_diff
            PROPERTIES FIXTURES_REQUIRED greenflame_bench_split_${greenflame_split_case}
        )
    endforeach()

    # A selection drag, resize or move draws the fully dimmed frozen frame outside the
    # selection and the screenshot and annotations inside it. Its frames must match
    # the same frames drawn through the dynamic path, in one target and in one per
    # monitor, at tolerance 0. Frame 2 of 4 puts the selection across a boundary.
    set(greenflame_gesture_common --adapter warp --layout jocelyn-desk --frames 4)
    set(greenflame_gesture_args_drag --scenario select)
    set(greenflame_gesture_args_annotated --scenario select --annotated)
    set(greenflame_gesture_args_resize --scenario select --annotated --resize)
    foreach(greenflame_gesture_case drag annotated resize)
        foreach(greenflame_gesture_targets span split)
            set(greenflame_gesture_id
                ${greenflame_gesture_case}_${greenflame_gesture_targets})
            set(greenflame_gesture_name
                greenflame_render_bench_gesture_${greenflame_gesture_id})
            set(greenflame_gesture_args ${greenflame_gesture_common}
                ${greenflame_gesture_args_${greenflame_gesture_case}})
            if(greenflame_gesture_targets STREQUAL "split")
                list(APPEND greenflame_gesture_args --split-monitors)
            endif()
            set(greenflame_gesture_fast_bmp
                "${CMAKE_CURRENT_BINARY_DIR}/gesture_${greenflame_gesture_id}_fast.bmp")
            set(greenflame_gesture_dynamic_bmp
                "${CMAKE_CURRENT_BINARY_DIR}/gesture_${greenflame_gesture_id}_dynamic.bmp")
            add_test(
                NAME ${greenflame_gesture_name}_fast
                COMMAND greenflame_render_bench ${greenflame_gesture_args}
                    --dump-frame 2 "${greenflame_gesture_fast_bmp}"
            )
            add_test(
                NAME ${greenflame_gesture_name}_dynamic
                COMMAND greenflame_render_bench ${greenflame_gesture_args}
                    --dump-frame 2 "${greenflame_gesture_dynamic_bmp}" --select-dynamic
            )
            set_tests_properties(
                ${greenflame_gesture_name}_fast ${greenflame_gesture_name}_dynamic
                PROPERTIES FIXTURES_SETUP greenflame_bench_gesture_${greenflame_gesture_id}
            )
            add_test(
                NAME ${greenflame_gesture_name}_diff
                COMMAND greenflame_render_bench --layout jocelyn-desk --mask-monitors
                    --diff "${greenflame_gesture_fast_bmp}"
                    "${greenflame_gesture_dynamic_bmp}"
            )
            set_tests_properties(${greenflame_gesture_name}_diff
                PROPERTIES
                    FIXTURES_REQUIRED greenflame_bench_gesture_${greenflame_gesture_id}
            )
        endforeach()
    endforeach()

    # After a selection drag the frozen frame is still built for no selection. A
    # steady frame must rebuild it for its own selection, not show it dimmed all over.
    set(greenflame_stale_args
        --adapter warp --layout single-1080 --scenario steady --annotated --frames 4
        --dump-frame 2)
    set(greenflame_stale_bmp "${CMAKE_CURRENT_BINARY_DIR}/stale_frozen.bmp")
    set(greenflame_stale_ref_bmp "${CMAKE_CURRENT_BINARY_DIR}/stale_frozen_ref.bmp")
    add_test(
        NAME greenflame_render_bench_stale_frozen
        COMMAND greenflame_render_bench ${greenflame_stale_args}
            "${greenflame_stale_bmp}" --stale-frozen
    )
    add_test(
        NAME greenflame_render_bench_stale_frozen_ref
        COMMAND greenflame_render_bench ${greenflame_stale_args}
            "${greenflame_stale_ref_bmp}"
    )
    set_tests_properties(
        greenflame_render_bench_stale_frozen greenflame_render_bench_stale_frozen_ref
        PROPERTIES FIXTURES_SETUP greenflame_bench_stale_frozen
    )
    add_test(
        NAME greenflame_render_bench_stale_frozen_diff
        COMMAND greenflame_render_bench
            --diff "${greenflame_stale_bmp}" "${greenflame_stale_ref_bmp}"
    )
    set_tests_properties(greenflame_render_bench_stale_frozen_diff
        PROPERTIES FIXTURES_REQUIRED greenflame_bench_stale_frozen
    )

    # An annotation edit (move, resize) redraws only the annotations above the lowest
    # one it changes, and recomposites only where it changed things over the frozen
    # frame of its start. --verify-edit draws every frame again through the full
    # rebuild and the dynamic path, and fails unless the two match at tolerance 0, in
    # one target and in one per monitor. --lifted takes the dynamic path; --stale-frozen
    # gives a frozen frame built mid-edit, which must not be taken for the start.
    # --verify-edit also fails unless the fast paths ran (the changed-area path not at
    # all with --lifted or --stale-frozen). --click-first replays a click that moves
    # nothing, then a selection drag and commit, before the drag.
    # Span runs use single-1080, split runs jocelyn-desk (they need several
    # monitors). Three measured frames each keep ctest fast and put the middle frame's
    # moved annotation under the obfuscate.
    set(greenflame_edit_common
        --adapter warp --scenario move --annotated --frames 3 --verify-edit)
    set(greenflame_edit_layout_span --layout single-1080)
    set(greenflame_edit_layout_split --layout jocelyn-desk --split-monitors)
    set(greenflame_edit_args_rect --obfuscations 1)
    set(greenflame_edit_args_below --obfuscations 1 --obfuscate-below)
    set(greenflame_edit_args_multi --obfuscations 1 --multi)
    set(greenflame_edit_args_resize --obfuscations 1 --resize)
    set(greenflame_edit_args_resize_obfuscate
        --obfuscations 1 --edit-kind obfuscate --resize)
    set(greenflame_edit_args_obfuscate --obfuscations 1 --edit-kind obfuscate)
    set(greenflame_edit_args_highlighter --obfuscations 1 --edit-kind highlighter)
    # Highlighters this long keep their mask: a moved one, and one above the edit, are
    # copied from it, not drawn from their points. --verify-edit fails unless that
    # happened, and unless each frame matches one with every mask drawn from points.
    set(greenflame_edit_args_highlighter_long
        --obfuscations 1 --edit-kind highlighter --stroke-points 256)
    set(greenflame_edit_args_strokes_above
        --obfuscations 1 --strokes-above --stroke-points 256)
    # Four highlighters above whose masks need more than the desktop's area: the two
    # that fit on single-1080 must both hit on every frame, not evict each other.
    set(greenflame_edit_args_highlighters_above
        --strokes-above --all-highlighters --stroke-points 256 --mask-hits-per-frame 2)
    # A moved mask is reused only when no part of it is off the desktop: dragged
    # off the left edge, and starting there and dragged fully back on.
    set(greenflame_edit_args_highlighter_off_edge
        --edit-kind highlighter --stroke-points 256 --off-edge left)
    set(greenflame_edit_args_highlighter_from_off_edge
        --edit-kind highlighter --stroke-points 256 --off-edge left --reverse-drag)
    set(greenflame_edit_args_lifted --obfuscations 1 --lifted)
    set(greenflame_edit_args_stale --stale-frozen)
    set(greenflame_edit_args_click --obfuscations 1 --click-first)
    # A click whose painted frame was moved and whose release does nothing: the
    # steady frame after a selection commit must match a fresh rebuild.
    set(greenflame_edit_args_click_moved --obfuscations 1 --click-first --click-moved)
    # No obfuscation: only the moved annotation can leave a stale frame.
    set(greenflame_edit_args_click_moved_plain --click-first --click-moved)
    set(greenflame_edit_args_click_moved_obfuscate
        --obfuscations 1 --click-first --click-moved --edit-kind obfuscate)
    # A second obfuscate over the first, off the move's path: its source holds the
    # first one's new raster, so it must get a patch too. --verify-edit checks every
    # obfuscate against a rebuild from scratch each frame.
    set(greenflame_edit_args_stacked --obfuscations 1 --stacked)
    # Every case runs in one target. The per-target paths (the clip cull, the frozen
    # blit per monitor) also run split for a moved rectangle, a moved obfuscate and
    # the click replay; the other cases do not depend on the targets.
    set(greenflame_edit_split_cases rect obfuscate click)
    foreach(greenflame_edit_case rect below multi resize resize_obfuscate obfuscate
            highlighter highlighter_long strokes_above highlighters_above
            highlighter_off_edge highlighter_from_off_edge lifted stale click
            click_moved click_moved_plain click_moved_obfuscate stacked)
        set(greenflame_edit_targets_list span)
        if(greenflame_edit_case IN_LIST greenflame_edit_split_cases)
            list(APPEND greenflame_edit_targets_list split)
        endif()
        foreach(greenflame_edit_targets ${greenflame_edit_targets_list})
            set(greenflame_edit_args ${greenflame_edit_common}
                ${greenflame_edit_layout_${greenflame_edit_targets}}
                ${greenflame_edit_args_${greenflame_edit_case}})
            add_test(
                NAME greenflame_render_bench_edit_${greenflame_edit_case}_${greenflame_edit_targets}
                COMMAND greenflame_render_bench ${greenflame_edit_args}
            )
        endforeach()
    endforeach()

    # A release rebuilds only the obfuscates the change can reach from below
    # (Obfuscates_to_rebuild). Its frame must match the release that rebuilds every
    # obfuscate (--full-rebuild) at tolerance 0, in scenes where it does reach some, so
    # a missed rebuild leaves a stale raster in the frame: a rectangle resized under an
    # obfuscate with a second one stacked on it, over three large obfuscates below it
    # (2 of 5 rebuilt), and a rectangle moved from under the first of three obfuscates
    # that overlap in a chain to under the third (3 of 3).
    set(greenflame_narrow_args_stacked --obfuscations 1 --stacked --resize --raster-load)
    set(greenflame_narrow_args_chain --obfuscations 3)
    foreach(greenflame_narrow_case stacked chain)
        set(greenflame_narrow_args
            --adapter warp --layout single-1080 --scenario move --annotated --frames 3
            ${greenflame_narrow_args_${greenflame_narrow_case}})
        set(greenflame_narrow_bmp
            "${CMAKE_CURRENT_BINARY_DIR}/narrow_${greenflame_narrow_case}.bmp")
        set(greenflame_narrow_full_bmp
            "${CMAKE_CURRENT_BINARY_DIR}/narrow_${greenflame_narrow_case}_full.bmp")
        add_test(
            NAME greenflame_render_bench_narrow_${greenflame_narrow_case}
            COMMAND greenflame_render_bench ${greenflame_narrow_args}
                --dump-frame 3 "${greenflame_narrow_bmp}"
        )
        add_test(
            NAME greenflame_render_bench_narrow_${greenflame_narrow_case}_full
            COMMAND greenflame_render_bench ${greenflame_narrow_args} --full-rebuild
                --dump-frame 3 "${greenflame_narrow_full_bmp}"
        )
        set_tests_properties(
            greenflame_render_bench_narrow_${greenflame_narrow_case}
            greenflame_render_bench_narrow_${greenflame_narrow_case}_full
            PROPERTIES FIXTURES_SETUP greenflame_bench_narrow_${greenflame_narrow_case}
        )
        add_test(
            NAME greenflame_render_bench_narrow_diff_${greenflame_narrow_case}
            COMMAND greenflame_render_bench
                --diff "${greenflame_narrow_bmp}" "${greenflame_narrow_full_bmp}"
        )
        set_tests_properties(greenflame_render_bench_narrow_diff_${greenflame_narrow_case}
            PROPERTIES FIXTURES_REQUIRED greenflame_bench_narrow_${greenflame_narrow_case}
        )
    endforeach()

    # Ctrl+K rebuilds the capture and every committed obfuscate from it. A scene whose
    # source changes after its commit must then show and save exactly what a scene
    # built on the new source from the start does, before any edit rebuilds an
    # obfuscate: the first frame (the obfuscate is off the box's path there), and the
    # Save and Copy output.
    set(greenflame_recapture_args
        --adapter warp --layout single-1080 --scenario move --annotated
        --obfuscations 1 --frames 3 --capture-before --dump-frame 0)
    foreach(greenflame_recapture_case recapture alt_source)
        string(REPLACE "_" "-" greenflame_recapture_flag ${greenflame_recapture_case})
        add_test(
            NAME greenflame_render_bench_${greenflame_recapture_case}
            COMMAND greenflame_render_bench ${greenflame_recapture_args}
                "${CMAKE_CURRENT_BINARY_DIR}/${greenflame_recapture_case}_frame.bmp"
                --${greenflame_recapture_flag} --capture-dump
                "${CMAKE_CURRENT_BINARY_DIR}/${greenflame_recapture_case}_save.bmp"
        )
        set_tests_properties(greenflame_render_bench_${greenflame_recapture_case}
            PROPERTIES FIXTURES_SETUP greenflame_bench_recapture
        )
    endforeach()
    foreach(greenflame_recapture_output frame save)
        add_test(
            NAME greenflame_render_bench_recapture_diff_${greenflame_recapture_output}
            COMMAND greenflame_render_bench --diff
                "${CMAKE_CURRENT_BINARY_DIR}/recapture_${greenflame_recapture_output}.bmp"
                "${CMAKE_CURRENT_BINARY_DIR}/alt_source_${greenflame_recapture_output}.bmp"
        )
        set_tests_properties(
            greenflame_render_bench_recapture_diff_${greenflame_recapture_output}
            PROPERTIES FIXTURES_REQUIRED greenflame_bench_recapture
        )
    endforeach()

    # An obfuscate dragged past the desktop's edges (and with --lifted past the window
    # capture's): every frame's patches match an uncached build, and nothing fails.
    foreach(greenflame_edge_side left bottom)
        add_test(
            NAME greenflame_render_bench_off_edge_${greenflame_edge_side}
            COMMAND greenflame_render_bench --adapter warp --layout single-1080
                --scenario move --annotated --obfuscations 1 --edit-kind obfuscate
                --frames 3 --verify-edit --off-edge ${greenflame_edge_side}
        )
    endforeach()

    # A window capture's edge is the selection's: half the obfuscate past it, over the
    # desktop. Then the window selection becomes a region (--reselect): Save must show
    # no pixel of the obfuscate clear (the clear-pixel count fails the run otherwise).
    add_test(
        NAME greenflame_render_bench_off_edge_lifted_selection
        COMMAND greenflame_render_bench --adapter warp --layout single-1080
            --scenario move --annotated --obfuscations 1 --edit-kind obfuscate
            --frames 3 --verify-edit --lifted --off-edge selection-right --reselect
            --capture-whole
            --capture-dump "${CMAKE_CURRENT_BINARY_DIR}/off_edge_reselect_save.bmp"
    )

    # An obfuscate too wide to upload makes the paint fail closed.
    add_test(
        NAME greenflame_render_bench_draw_failure
        COMMAND greenflame_render_bench --adapter warp --layout single-1080
            --expect-draw-failure
    )

    # An obfuscate draft built every frame from what is under it, as the overlay does.
    add_test(
        NAME greenflame_render_bench_draft_source_smoke
        COMMAND greenflame_render_bench --adapter warp --layout single-1080
            --scenario obfuscate --annotated --draft-source --frames 3
    )

    # A selection commit through the real overlay controller, with annotations.
    add_test(
        NAME greenflame_render_bench_commit_smoke
        COMMAND greenflame_render_bench --adapter warp --layout single-1080
            --scenario commit --annotated --obfuscations 1 --frames 4
    )
endif()
