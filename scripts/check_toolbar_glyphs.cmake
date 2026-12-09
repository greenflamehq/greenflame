# Every embedded toolbar glyph mask has its SVG source and is exactly the size the
# toolbar draws it at, so it is drawn 1:1 with no resampling. Content (mask matches
# its SVG) is checked by scripts/generate_toolbar_glyphs.mjs --check.
if(NOT DEFINED GREENFLAME_RESOURCES_DIR)
    message(FATAL_ERROR "GREENFLAME_RESOURCES_DIR is required")
endif()

# kToolbarButtonSizePx (36, overlay_window.cpp) minus 2 x kButtonGlyphInsetD2D (8,
# overlay_button.cpp).
set(glyph_px 20)
set(dimension_hex "00000014") # glyph_px as the IHDR's 4-byte big-endian field
set(expected_count 14)

file(GLOB masks "${GREENFLAME_RESOURCES_DIR}/*-mask.png")
list(LENGTH masks count)
if(NOT count EQUAL expected_count)
    message(FATAL_ERROR "Expected ${expected_count} toolbar glyph masks, found ${count}")
endif()

foreach(mask IN LISTS masks)
    get_filename_component(file_name "${mask}" NAME)
    string(REGEX REPLACE "-mask\\.png$" "" name "${file_name}")
    set(svg "${GREENFLAME_RESOURCES_DIR}/${name}.svg")
    if(NOT EXISTS "${svg}")
        message(FATAL_ERROR "${file_name} has no SVG source ${name}.svg")
    endif()
    file(READ "${svg}" svg_text)
    string(FIND "${svg_text}" "viewBox=\"0 0 ${glyph_px} ${glyph_px}\"" view_box_at)
    if(view_box_at EQUAL -1)
        message(FATAL_ERROR "${name}.svg must use viewBox=\"0 0 ${glyph_px} ${glyph_px}\"")
    endif()

    # PNG signature (8 bytes), then the IHDR chunk: length, type, width, height,
    # bit depth, colour type.
    file(READ "${mask}" header OFFSET 0 LIMIT 26 HEX)
    string(LENGTH "${header}" header_length)
    if(header_length LESS 52)
        message(FATAL_ERROR "${file_name} is not a PNG")
    endif()
    string(SUBSTRING "${header}" 0 16 signature)
    string(SUBSTRING "${header}" 24 8 chunk_type)
    string(SUBSTRING "${header}" 32 8 width)
    string(SUBSTRING "${header}" 40 8 height)
    string(SUBSTRING "${header}" 48 2 bit_depth)
    string(SUBSTRING "${header}" 50 2 colour_type)
    if(NOT signature STREQUAL "89504e470d0a1a0a" OR NOT chunk_type STREQUAL "49484452")
        message(FATAL_ERROR "${file_name} is not a PNG")
    endif()
    if(NOT width STREQUAL dimension_hex OR NOT height STREQUAL dimension_hex)
        message(FATAL_ERROR
            "${file_name} must be ${glyph_px} x ${glyph_px} (IHDR width ${width}, height ${height})")
    endif()
    if(NOT bit_depth STREQUAL "08" OR NOT colour_type STREQUAL "04")
        message(FATAL_ERROR
            "${file_name} must be 8-bit gray+alpha (bit depth ${bit_depth}, colour type ${colour_type})")
    endif()
endforeach()
message(STATUS "Verified ${count} toolbar glyph masks: ${glyph_px} x ${glyph_px}, gray+alpha, SVG sources present")
