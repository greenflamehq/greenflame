#include "greenflame_core/app_config.h"
#include "greenflame_core/app_config_json.h"

using namespace greenflame::core;

TEST(app_config, Normalize_ClampsToolSizesToMinimum) {
    AppConfig config{};
    config.brush_size = 0;
    config.line_size = 0;
    config.rect_size = 0;
    config.highlighter_size = 0;
    config.bubble_size = 0;
    config.obfuscate_block_size = 0;
    config.text_size = 0;
    config.current_annotation_color_index = -4;
    config.current_highlighter_color_index = -3;
    config.highlighter_opacity_percent = -10;

    config.Normalize();

    EXPECT_EQ(config.brush_size, 1);
    EXPECT_EQ(config.line_size, 1);
    EXPECT_EQ(config.rect_size, 1);
    EXPECT_EQ(config.highlighter_size, 1);
    EXPECT_EQ(config.bubble_size, 1);
    EXPECT_EQ(config.obfuscate_block_size, 1);
    EXPECT_EQ(config.text_size, 1);
    EXPECT_EQ(config.current_annotation_color_index, 0);
    EXPECT_EQ(config.current_highlighter_color_index, 0);
    EXPECT_EQ(config.highlighter_opacity_percent, 0);
}

TEST(app_config, Normalize_ClampsToolSizesToMaximum) {
    AppConfig config{};
    config.brush_size = 500;
    config.line_size = 500;
    config.rect_size = 500;
    config.highlighter_size = 500;
    config.bubble_size = 500;
    config.obfuscate_block_size = 500;
    config.text_size = 500;
    config.current_annotation_color_index = 400;
    config.current_highlighter_color_index = 400;
    config.highlighter_opacity_percent = 400;

    config.Normalize();

    EXPECT_EQ(config.brush_size, 50);
    EXPECT_EQ(config.line_size, 50);
    EXPECT_EQ(config.rect_size, 50);
    EXPECT_EQ(config.highlighter_size, 50);
    EXPECT_EQ(config.bubble_size, 50);
    EXPECT_EQ(config.obfuscate_block_size, 50);
    EXPECT_EQ(config.text_size, 50);
    EXPECT_EQ(config.current_annotation_color_index, 7);
    EXPECT_EQ(config.current_highlighter_color_index, 5);
    EXPECT_EQ(config.highlighter_opacity_percent, 100);
}

TEST(app_config, Defaults_LineArrowModeDefaultsToEnd) {
    AppConfig const config{};

    EXPECT_FALSE(config.line_arrow_start);
    EXPECT_TRUE(config.line_arrow_end);
}

TEST(app_config, Defaults_UseBlackFirstPaletteEntryAndCurrentSlotZero) {
    AppConfig const config{};

    EXPECT_EQ(config.annotation_colors, kDefaultAnnotationColorPalette);
    EXPECT_EQ(config.current_annotation_color_index, 0);
    EXPECT_EQ(config.highlighter_colors, kDefaultHighlighterColorPalette);
    EXPECT_EQ(config.current_highlighter_color_index, 0);
    EXPECT_EQ(config.highlighter_opacity_percent, kDefaultHighlighterOpacityPercent);
    EXPECT_EQ(config.padding_color, Make_colorref(0x00, 0x00, 0x00));
}

TEST(app_config, Defaults_UseFreehandSmoothingSmooth) {
    AppConfig const config{};

    EXPECT_EQ(config.brush_smoothing_mode, FreehandSmoothingMode::Smooth);
    EXPECT_EQ(config.highlighter_smoothing_mode, FreehandSmoothingMode::Smooth);
}

TEST(app_config, Normalize_ClampsTextSizeStep) {
    AppConfig config{};
    config.text_size = 0;
    config.Normalize();
    EXPECT_EQ(config.text_size, 1);

    config.text_size = 51;
    config.Normalize();
    EXPECT_EQ(config.text_size, 50);
}

TEST(app_config, Normalize_ClampsObfuscateBlockSize) {
    AppConfig config{};
    config.obfuscate_block_size = 0;
    config.Normalize();
    EXPECT_EQ(config.obfuscate_block_size, 1);

    config.obfuscate_block_size = 51;
    config.Normalize();
    EXPECT_EQ(config.obfuscate_block_size, 50);
}

TEST(app_config, Defaults_DoNotAcknowledgeObfuscateRisk) {
    AppConfig const config{};

    EXPECT_FALSE(config.obfuscate_risk_acknowledged);
}

TEST(app_config, Defaults_DoNotIncludeCapturedCursor) {
    AppConfig const config{};

    EXPECT_FALSE(config.include_cursor);
}

TEST(app_config, Normalize_ResetsInvalidCurrentTextFontChoice) {
    AppConfig config{};
    config.text_current_font = static_cast<TextFontChoice>(99);

    config.Normalize();

    EXPECT_EQ(config.text_current_font, TextFontChoice::Sans);
}

TEST(app_config, Normalize_UsesDefaultFontFamiliesWhenTrimmedValueIsEmpty) {
    AppConfig config{};
    config.text_font_sans = L"   ";
    config.text_font_serif = L"\t";
    config.text_font_mono = L"\r\n";
    config.text_font_art = L"  \t  ";

    config.Normalize();

    EXPECT_EQ(config.text_font_sans, L"Arial");
    EXPECT_EQ(config.text_font_serif, L"Times New Roman");
    EXPECT_EQ(config.text_font_mono, L"Courier New");
    EXPECT_EQ(config.text_font_art, L"Comic Sans MS");
}

TEST(app_config, Normalize_TruncatesTextFontFamiliesTo128CodeUnits) {
    AppConfig config{};
    config.text_font_sans.assign(140, L'a');

    config.Normalize();

    EXPECT_EQ(config.text_font_sans.size(), 128u);
}

TEST(app_config, Normalize_PreservesValidBubbleFontChoices) {
    for (TextFontChoice const choice : {TextFontChoice::Sans, TextFontChoice::Serif,
                                        TextFontChoice::Mono, TextFontChoice::Art}) {
        AppConfig config{};
        config.bubble_current_font = choice;
        config.Normalize();
        EXPECT_EQ(config.bubble_current_font, choice);
    }
}

TEST(app_config, Normalize_ResetsInvalidBubbleFontChoiceToSans) {
    AppConfig config{};
    config.bubble_current_font = static_cast<TextFontChoice>(99);

    config.Normalize();

    EXPECT_EQ(config.bubble_current_font, TextFontChoice::Sans);
}

TEST(app_config, Normalize_ClampsHighlighterStraightenFieldsToNonNegative) {
    AppConfig config{};
    config.highlighter_pause_straighten_ms = -100;
    config.highlighter_pause_straighten_deadzone_px = -5;

    config.Normalize();

    EXPECT_EQ(config.highlighter_pause_straighten_ms, 0);
    EXPECT_EQ(config.highlighter_pause_straighten_deadzone_px, 0);
}

TEST(app_config, Normalize_PreservesDefaultPaddingColor) {
    AppConfig config{};

    config.Normalize();

    EXPECT_EQ(config.padding_color, Make_colorref(0x00, 0x00, 0x00));
}

TEST(app_config_json, Parse_AcceptsSparseEmptyRoot) {
    std::optional<AppConfig> const config = Parse_app_config_json("{}");

    ASSERT_TRUE(config.has_value());
    if (!config.has_value()) {
        return;
    }
    AppConfig const &config_value = config.value();
    EXPECT_EQ(config_value.brush_size, AppConfig::kDefaultBrushSize);
    EXPECT_EQ(config_value.default_save_format, L"");
    EXPECT_EQ(config_value.highlighter_opacity_percent,
              kDefaultHighlighterOpacityPercent);
}

TEST(app_config_json, Parse_AcceptsSchemaPropertyAndValidValues) {
    std::optional<AppConfig> const config = Parse_app_config_json(R"json(
{
  "$schema": "https://example.com/greenflame.config.schema.json",
  "capture": { "include_cursor": true },
  "tools": {
    "brush": { "size": 5, "smoothing_mode": "off" },
    "colors": { "4": "#ff00ff" },
    "font": { "sans": "Arial" },
    "highlighter": {
      "current_color": 5,
      "opacity_percent": 90,
      "smoothing_mode": "smooth"
    },
    "obfuscate": { "block_size": 13, "risk_acknowledged": true },
    "text": { "current_font": "mono" }
  },
  "save": {
    "default_save_format": "jpg",
    "padding_color": "#112233"
  }
}
)json");

    ASSERT_TRUE(config.has_value());
    if (!config.has_value()) {
        return;
    }
    AppConfig const &config_value = config.value();
    EXPECT_TRUE(config_value.include_cursor);
    EXPECT_EQ(config_value.brush_size, 5);
    EXPECT_EQ(config_value.brush_smoothing_mode, FreehandSmoothingMode::Off);
    EXPECT_EQ(config_value.annotation_colors[4], Make_colorref(0xFF, 0x00, 0xFF));
    EXPECT_EQ(config_value.text_font_sans, L"Arial");
    EXPECT_EQ(config_value.current_highlighter_color_index, 5);
    EXPECT_EQ(config_value.highlighter_opacity_percent, 90);
    EXPECT_EQ(config_value.highlighter_smoothing_mode, FreehandSmoothingMode::Smooth);
    EXPECT_EQ(config_value.obfuscate_block_size, 13);
    EXPECT_TRUE(config_value.obfuscate_risk_acknowledged);
    EXPECT_EQ(config_value.text_current_font, TextFontChoice::Mono);
    EXPECT_EQ(config_value.default_save_format, L"jpg");
    EXPECT_EQ(config_value.padding_color, Make_colorref(0x11, 0x22, 0x33));
}

TEST(app_config_json, Parse_DecodesEscapedBackslashesInJsonStrings) {
    std::optional<AppConfig> const config = Parse_app_config_json(R"json(
{
  "save": {
    "default_save_dir": "C:\\captures\\greenflame"
  }
}
)json");

    ASSERT_TRUE(config.has_value());
    if (!config.has_value()) {
        return;
    }
    EXPECT_EQ(config.value().default_save_dir, L"C:\\captures\\greenflame");
}

TEST(app_config_json, Parse_DecodesUnicodeEscapesInStrings) {
    std::optional<AppConfig> const config = Parse_app_config_json(R"json(
{
  "tools": {
    "font": {
      "sans": "Arial\u0020Bold"
    }
  }
}
)json");

    ASSERT_TRUE(config.has_value());
    if (!config.has_value()) {
        return;
    }
    EXPECT_EQ(config.value().text_font_sans, L"Arial Bold");
}

TEST(app_config_json, Serialize_RoundTripsCanonicalSaveDirectoryStably) {
    std::string json = R"json(
{
  "save": {
    "default_save_dir": "C:\\captures\\greenflame"
  }
}
)json";
    std::string const expected = R"json({
  "save": {
    "default_save_dir": "C:\\captures\\greenflame"
  }
})json";

    std::string serialized = {};
    for (int iteration = 0; iteration < 5; ++iteration) {
        AppConfigParseResult const parsed =
            Parse_app_config_json_with_diagnostics(json);

        ASSERT_FALSE(parsed.Has_error());
        ASSERT_EQ(parsed.config.default_save_dir, L"C:\\captures\\greenflame");

        std::string const next = Serialize_app_config_json(parsed.config);
        if (iteration == 0) {
            EXPECT_EQ(next, expected);
        } else {
            EXPECT_EQ(next, serialized);
        }

        serialized = next;
        json = serialized;
    }
}

TEST(app_config_json, Serialize_WritesObfuscateBlockSizeWhenNonDefault) {
    AppConfig config{};
    config.obfuscate_block_size = 17;

    std::string const serialized = Serialize_app_config_json(config);
    std::optional<AppConfig> const round_tripped = Parse_app_config_json(serialized);

    EXPECT_NE(serialized.find(R"json("obfuscate")json"), std::string::npos);
    EXPECT_NE(serialized.find(R"json("block_size")json"), std::string::npos);
    ASSERT_TRUE(round_tripped.has_value());
    if (!round_tripped.has_value()) {
        return;
    }
    EXPECT_EQ(round_tripped.value().obfuscate_block_size, 17);
}

TEST(app_config_json, Serialize_WritesFreehandSmoothingModesWhenNonDefault) {
    AppConfig config{};
    config.brush_smoothing_mode = FreehandSmoothingMode::Off;
    config.highlighter_smoothing_mode = FreehandSmoothingMode::Off;

    std::string const serialized = Serialize_app_config_json(config);
    std::optional<AppConfig> const round_tripped = Parse_app_config_json(serialized);

    EXPECT_NE(serialized.find(R"json("smoothing_mode")json"), std::string::npos);
    ASSERT_TRUE(round_tripped.has_value());
    if (!round_tripped.has_value()) {
        return;
    }
    AppConfig const &round_tripped_value = round_tripped.value();
    EXPECT_EQ(round_tripped_value.brush_smoothing_mode, FreehandSmoothingMode::Off);
    EXPECT_EQ(round_tripped_value.highlighter_smoothing_mode,
              FreehandSmoothingMode::Off);
}

TEST(app_config_json, Serialize_WritesObfuscateRiskAcknowledgedWhenTrue) {
    AppConfig config{};
    config.obfuscate_risk_acknowledged = true;

    std::string const serialized = Serialize_app_config_json(config);
    std::optional<AppConfig> const round_tripped = Parse_app_config_json(serialized);

    EXPECT_NE(serialized.find(R"json("obfuscate")json"), std::string::npos);
    EXPECT_NE(serialized.find(R"json("risk_acknowledged")json"), std::string::npos);
    ASSERT_TRUE(round_tripped.has_value());
    if (!round_tripped.has_value()) {
        return;
    }
    EXPECT_TRUE(round_tripped.value().obfuscate_risk_acknowledged);
}

TEST(app_config_json, Serialize_WritesIncludeCursorWhenTrue) {
    AppConfig config{};
    config.include_cursor = true;

    std::string const serialized = Serialize_app_config_json(config);
    std::optional<AppConfig> const round_tripped = Parse_app_config_json(serialized);

    EXPECT_NE(serialized.find(R"json("capture")json"), std::string::npos);
    EXPECT_NE(serialized.find(R"json("include_cursor")json"), std::string::npos);
    ASSERT_TRUE(round_tripped.has_value());
    if (!round_tripped.has_value()) {
        return;
    }
    EXPECT_TRUE(round_tripped.value().include_cursor);
}

TEST(app_config_json, Serialize_OmitsIncludeCursorWhenFalse) {
    AppConfig config{};

    std::string const serialized = Serialize_app_config_json(config);

    EXPECT_EQ(serialized.find(R"json("include_cursor")json"), std::string::npos);
}

TEST(app_config_json, Parse_RejectsUnknownTopLevelKey) {
    EXPECT_FALSE(Parse_app_config_json(R"json({"extra":true})json").has_value());
}

TEST(app_config_json, Parse_RejectsStringToolSize) {
    EXPECT_FALSE(Parse_app_config_json(R"json({"tools":{"brush":{"size":"5"}}})json")
                     .has_value());
}

TEST(app_config_json, Parse_RejectsFloatingToolSize) {
    EXPECT_FALSE(Parse_app_config_json(R"json({"tools":{"brush":{"size":5.0}}})json")
                     .has_value());
}

TEST(app_config_json, Parse_RejectsUnknownFreehandSmoothingMode) {
    EXPECT_FALSE(Parse_app_config_json(
                     R"json({"tools":{"brush":{"smoothing_mode":"arcane"}}})json")
                     .has_value());
}

TEST(app_config_json, Parse_RejectsObfuscateSizeAlias) {
    EXPECT_FALSE(Parse_app_config_json(R"json({"tools":{"obfuscate":{"size":5}}})json")
                     .has_value());
}

TEST(app_config_json, Parse_RejectsNonBooleanObfuscateRiskAcknowledged) {
    EXPECT_FALSE(Parse_app_config_json(
                     R"json({"tools":{"obfuscate":{"risk_acknowledged":"yes"}}})json")
                     .has_value());
}

TEST(app_config_json, Parse_RejectsNonBooleanCaptureIncludeCursor) {
    EXPECT_FALSE(
        Parse_app_config_json(R"json({"capture":{"include_cursor":"yes"}})json")
            .has_value());
}

TEST(app_config_json, Parse_RejectsColorArrays) {
    EXPECT_FALSE(Parse_app_config_json(R"json({"tools":{"colors":["#ff00ff"]}})json")
                     .has_value());
}

TEST(app_config_json, Parse_RejectsWhitespaceOnlyFontFamily) {
    EXPECT_FALSE(Parse_app_config_json(R"json({"tools":{"font":{"sans":"   "}}})json")
                     .has_value());
}

TEST(app_config_json, Parse_RejectsJpegAliasInSaveFormat) {
    EXPECT_FALSE(
        Parse_app_config_json(R"json({"save":{"default_save_format":"jpeg"}})json")
            .has_value());
}

TEST(app_config_json, ParseWithDiagnostics_ParseErrorReportsLocationAndUsesDefaults) {
    AppConfigParseResult const result = Parse_app_config_json_with_diagnostics(R"json(
{
  "ui": { "show_balloons": false }
  "tools": { "brush": { "size": 7 } }
}
)json");

    ASSERT_TRUE(result.Has_error());
    ASSERT_TRUE(result.diagnostic.has_value());
    if (!result.diagnostic.has_value()) {
        return;
    }
    AppConfigDiagnostic const &diagnostic = result.diagnostic.value();
    EXPECT_EQ(diagnostic.kind, AppConfigDiagnosticKind::Parse);
    EXPECT_TRUE(diagnostic.line.has_value());
    EXPECT_TRUE(diagnostic.column.has_value());
    EXPECT_THAT(diagnostic.message,
                testing::HasSubstr(L"Expected ',' or '}' after an object member."));
    EXPECT_TRUE(result.config.show_balloons);
    EXPECT_EQ(result.config.brush_size, AppConfig::kDefaultBrushSize);
}

TEST(app_config_json, ParseWithDiagnostics_SchemaErrorLoadsOtherValidValues) {
    AppConfigParseResult const result = Parse_app_config_json_with_diagnostics(
        R"json({"ui":{"show_balloons":false},"tools":{"brush":{"size":"5"}},"save":{"default_save_format":"png"}})json");

    ASSERT_TRUE(result.Has_error());
    ASSERT_TRUE(result.diagnostic.has_value());
    if (!result.diagnostic.has_value()) {
        return;
    }
    AppConfigDiagnostic const &diagnostic = result.diagnostic.value();
    EXPECT_EQ(diagnostic.kind, AppConfigDiagnosticKind::Schema);
    EXPECT_THAT(diagnostic.message, testing::HasSubstr(L"tools.brush.size"));
    EXPECT_FALSE(result.config.show_balloons);
    EXPECT_EQ(result.config.brush_size, AppConfig::kDefaultBrushSize);
    EXPECT_EQ(result.config.default_save_format, L"png");
}

TEST(app_config_json, Parse_SpellCheckLanguages_SingleLanguage) {
    std::optional<AppConfig> const config = Parse_app_config_json(
        R"json({"tools":{"text":{"spell_check_languages":["en-US"]}}})json");

    ASSERT_TRUE(config.has_value());
    if (!config.has_value()) {
        return;
    }
    AppConfig const &config_value = config.value();
    ASSERT_EQ(config_value.spell_check_languages.size(), 1u);
    EXPECT_EQ(config_value.spell_check_languages[0], L"en-US");
}

TEST(app_config_json, Parse_SpellCheckLanguages_MultipleLanguages) {
    std::optional<AppConfig> const config = Parse_app_config_json(
        R"json({"tools":{"text":{"spell_check_languages":["en-US","fr-CA"]}}})json");

    ASSERT_TRUE(config.has_value());
    if (!config.has_value()) {
        return;
    }
    AppConfig const &config_value = config.value();
    ASSERT_EQ(config_value.spell_check_languages.size(), 2u);
    EXPECT_EQ(config_value.spell_check_languages[0], L"en-US");
    EXPECT_EQ(config_value.spell_check_languages[1], L"fr-CA");
}

TEST(app_config_json, Parse_SpellCheckLanguages_EmptyArray_YieldsEmptyVector) {
    std::optional<AppConfig> const config = Parse_app_config_json(
        R"json({"tools":{"text":{"spell_check_languages":[]}}})json");

    ASSERT_TRUE(config.has_value());
    if (!config.has_value()) {
        return;
    }
    EXPECT_TRUE(config.value().spell_check_languages.empty());
}

TEST(app_config_json, Parse_SpellCheckLanguages_NonArray_ReportsSchemaError) {
    AppConfigParseResult const result = Parse_app_config_json_with_diagnostics(
        R"json({"tools":{"text":{"spell_check_languages":"en-US"}}})json");

    EXPECT_TRUE(result.Has_error());
    ASSERT_TRUE(result.diagnostic.has_value());
    if (!result.diagnostic.has_value()) {
        return;
    }
    EXPECT_THAT(result.diagnostic.value().message,
                testing::HasSubstr(L"spell_check_languages"));
}

TEST(app_config_json, Parse_SpellCheckLanguages_NonStringElement_ReportsSchemaError) {
    AppConfigParseResult const result = Parse_app_config_json_with_diagnostics(
        R"json({"tools":{"text":{"spell_check_languages":[42]}}})json");

    EXPECT_TRUE(result.Has_error());
    ASSERT_TRUE(result.diagnostic.has_value());
    if (!result.diagnostic.has_value()) {
        return;
    }
    EXPECT_THAT(result.diagnostic.value().message,
                testing::HasSubstr(L"spell_check_languages"));
}

TEST(app_config_json, Parse_SpellCheckLanguages_TooManyEntries_ReportsSchemaError) {
    // 9 entries exceeds the max of 8.
    AppConfigParseResult const result = Parse_app_config_json_with_diagnostics(
        R"json({"tools":{"text":{"spell_check_languages":["a","b","c","d","e","f","g","h","i"]}}})json");

    EXPECT_TRUE(result.Has_error());
    ASSERT_TRUE(result.diagnostic.has_value());
    if (!result.diagnostic.has_value()) {
        return;
    }
    EXPECT_THAT(result.diagnostic.value().message,
                testing::HasSubstr(L"spell_check_languages"));
}

TEST(app_config_json, Serialize_SpellCheckLanguages_RoundTrip) {
    AppConfig config;
    config.spell_check_languages = {L"en-US", L"fr-CA"};
    std::string const json = Serialize_app_config_json(config);
    std::optional<AppConfig> const parsed = Parse_app_config_json(json);

    ASSERT_TRUE(parsed.has_value());
    if (!parsed.has_value()) {
        return;
    }
    AppConfig const &parsed_value = parsed.value();
    ASSERT_EQ(parsed_value.spell_check_languages.size(), 2u);
    EXPECT_EQ(parsed_value.spell_check_languages[0], L"en-US");
    EXPECT_EQ(parsed_value.spell_check_languages[1], L"fr-CA");
}

TEST(app_config_json, Serialize_SpellCheckLanguages_EmptyVector_NotWritten) {
    AppConfig config;
    // Default: empty — key must not appear in output.
    std::string const json = Serialize_app_config_json(config);
    EXPECT_EQ(json.find("spell_check_languages"), std::string::npos);
}

TEST(app_config, Normalize_TruncatesPathsAndPatternsAndMasksPaddingColor) {
    AppConfig config{};
    config.default_save_dir.assign(300, L'a');
    config.last_save_as_dir.assign(300, L'b');
    config.filename_pattern_region.assign(300, L'c');
    config.filename_pattern_desktop.assign(300, L'd');
    config.filename_pattern_monitor.assign(300, L'e');
    config.filename_pattern_window.assign(300, L'f');
    config.padding_color = static_cast<COLORREF>(0xFF123456u);

    config.Normalize();

    EXPECT_EQ(config.default_save_dir.size(), 259u);
    EXPECT_EQ(config.last_save_as_dir.size(), 259u);
    EXPECT_EQ(config.filename_pattern_region.size(), 256u);
    EXPECT_EQ(config.filename_pattern_desktop.size(), 256u);
    EXPECT_EQ(config.filename_pattern_monitor.size(), 256u);
    EXPECT_EQ(config.filename_pattern_window.size(), 256u);
    EXPECT_EQ(config.padding_color, Make_colorref(0x56, 0x34, 0x12));
}

TEST(app_config, Normalize_NormalizesDefaultSaveFormatCaseWhitespaceAndJpegAlias) {
    AppConfig config{};

    config.default_save_format = L"  JpEg  ";
    config.Normalize();
    EXPECT_EQ(config.default_save_format, L"jpg");

    config.default_save_format = L"  PnG ";
    config.Normalize();
    EXPECT_EQ(config.default_save_format, L"png");

    config.default_save_format = L" BMP\t";
    config.Normalize();
    EXPECT_EQ(config.default_save_format, L"bmp");
}

TEST(app_config, Normalize_ClearsUnsupportedDefaultSaveFormat) {
    AppConfig config{};
    config.default_save_format = L" gif ";

    config.Normalize();

    EXPECT_TRUE(config.default_save_format.empty());
}

TEST(app_config_json, Parse_RejectsLineToolWhenNotObject) {
    EXPECT_FALSE(Parse_app_config_json(R"json({"tools":{"line":5}})json").has_value());
}

TEST(app_config_json, Parse_RejectsUnknownAnnotationColorSlot) {
    AppConfigParseResult const result = Parse_app_config_json_with_diagnostics(
        R"json({"tools":{"colors":{"8":"#112233"}}})json");

    EXPECT_TRUE(result.Has_error());
    ASSERT_TRUE(result.diagnostic.has_value());
    if (!result.diagnostic.has_value()) {
        return;
    }
    AppConfigDiagnostic const &diagnostic = result.diagnostic.value();
    EXPECT_THAT(diagnostic.message, testing::HasSubstr(L"tools.colors.8"));
}

TEST(app_config_json, Parse_RejectsUnknownHighlighterColorSlot) {
    AppConfigParseResult const result = Parse_app_config_json_with_diagnostics(
        R"json({"tools":{"highlighter":{"colors":{"6":"#112233"}}}})json");

    EXPECT_TRUE(result.Has_error());
    ASSERT_TRUE(result.diagnostic.has_value());
    if (!result.diagnostic.has_value()) {
        return;
    }
    AppConfigDiagnostic const &diagnostic = result.diagnostic.value();
    EXPECT_THAT(diagnostic.message, testing::HasSubstr(L"tools.highlighter.colors.6"));
}

TEST(app_config_json, Parse_RejectsInvalidTextCurrentFontToken) {
    AppConfigParseResult const result = Parse_app_config_json_with_diagnostics(
        R"json({"tools":{"text":{"current_font":"script"}}})json");

    EXPECT_TRUE(result.Has_error());
    ASSERT_TRUE(result.diagnostic.has_value());
    if (!result.diagnostic.has_value()) {
        return;
    }
    AppConfigDiagnostic const &diagnostic = result.diagnostic.value();
    EXPECT_THAT(diagnostic.message, testing::HasSubstr(L"current_font"));
}

TEST(app_config_json, Serialize_WritesSizeOnlyToolsAndFontTokensWhenNonDefault) {
    AppConfig config{};
    config.line_size = 7;
    config.line_arrow_start = true;
    config.line_arrow_end = false;
    config.rect_size = 9;
    config.ellipse_size = 10;
    config.text_current_font = TextFontChoice::Mono;
    config.bubble_current_font = TextFontChoice::Art;

    std::string const json = Serialize_app_config_json(config);
    std::optional<AppConfig> const parsed = Parse_app_config_json(json);

    EXPECT_NE(json.find(R"json("line")json"), std::string::npos);
    EXPECT_NE(json.find(R"json("arrow_start")json"), std::string::npos);
    EXPECT_NE(json.find(R"json("arrow_end")json"), std::string::npos);
    EXPECT_EQ(json.find(R"json("arrow":)json"), std::string::npos);
    EXPECT_NE(json.find(R"json("rect")json"), std::string::npos);
    EXPECT_NE(json.find(R"json("ellipse")json"), std::string::npos);
    EXPECT_NE(json.find(R"json("current_font")json"), std::string::npos);
    EXPECT_NE(json.find(R"json("mono")json"), std::string::npos);
    EXPECT_NE(json.find(R"json("art")json"), std::string::npos);
    ASSERT_TRUE(parsed.has_value());
    if (!parsed.has_value()) {
        return;
    }
    AppConfig const &parsed_value = parsed.value();
    EXPECT_EQ(parsed_value.line_size, 7);
    EXPECT_TRUE(parsed_value.line_arrow_start);
    EXPECT_FALSE(parsed_value.line_arrow_end);
    EXPECT_EQ(parsed_value.rect_size, 9);
    EXPECT_EQ(parsed_value.ellipse_size, 10);
    EXPECT_EQ(parsed_value.text_current_font, TextFontChoice::Mono);
    EXPECT_EQ(parsed_value.bubble_current_font, TextFontChoice::Art);
}

TEST(app_config_json,
     Parse_AcceptsLegacyToolsArrowSizeAsFallbackAndPrefersExplicitLineSize) {
    {
        AppConfigParseResult const fallback_result =
            Parse_app_config_json_with_diagnostics(
                R"json({"tools":{"arrow":{"size":9}}})json");
        EXPECT_FALSE(fallback_result.Has_error());
        EXPECT_EQ(fallback_result.config.line_size, 9);
    }

    {
        AppConfigParseResult const explicit_result =
            Parse_app_config_json_with_diagnostics(
                R"json({"tools":{"line":{"size":6},"arrow":{"size":9}}})json");
        EXPECT_FALSE(explicit_result.Has_error());
        EXPECT_EQ(explicit_result.config.line_size, 6);
    }

    {
        AppConfigParseResult const invalid_bool =
            Parse_app_config_json_with_diagnostics(
                R"json({"tools":{"line":{"arrow_start":"true"}}})json");
        EXPECT_TRUE(invalid_bool.Has_error());
        ASSERT_TRUE(invalid_bool.diagnostic.has_value());
        if (invalid_bool.diagnostic.has_value()) {
            EXPECT_THAT(invalid_bool.diagnostic->message,
                        testing::HasSubstr(L"tools.line.arrow_start"));
        }
    }
}

TEST(app_config_json, Serialize_WritesFontFamiliesAndSaveFieldsWhenNonDefault) {
    AppConfig config{};
    config.text_font_sans = L"Aptos";
    config.text_font_serif = L"Georgia";
    config.text_font_mono = L"Consolas";
    config.text_font_art = L"Impact";
    config.default_save_dir = L"C:\\captures";
    config.last_save_as_dir = L"C:\\exports";
    config.filename_pattern_region = L"region_%Y%m%d";
    config.filename_pattern_desktop = L"desktop_%H%M";
    config.filename_pattern_monitor = L"monitor_%N";
    config.filename_pattern_window = L"window_%T";
    config.default_save_format = L"png";

    std::string const json = Serialize_app_config_json(config);
    std::optional<AppConfig> const parsed = Parse_app_config_json(json);

    EXPECT_NE(json.find(R"json("font")json"), std::string::npos);
    EXPECT_NE(json.find(R"json("default_save_dir")json"), std::string::npos);
    EXPECT_NE(json.find(R"json("last_save_as_dir")json"), std::string::npos);
    EXPECT_NE(json.find(R"json("filename_pattern_window")json"), std::string::npos);
    ASSERT_TRUE(parsed.has_value());
    if (!parsed.has_value()) {
        return;
    }
    AppConfig const &parsed_value = parsed.value();
    EXPECT_EQ(parsed_value.text_font_sans, L"Aptos");
    EXPECT_EQ(parsed_value.text_font_serif, L"Georgia");
    EXPECT_EQ(parsed_value.text_font_mono, L"Consolas");
    EXPECT_EQ(parsed_value.text_font_art, L"Impact");
    EXPECT_EQ(parsed_value.default_save_dir, L"C:\\captures");
    EXPECT_EQ(parsed_value.last_save_as_dir, L"C:\\exports");
    EXPECT_EQ(parsed_value.filename_pattern_region, L"region_%Y%m%d");
    EXPECT_EQ(parsed_value.filename_pattern_desktop, L"desktop_%H%M");
    EXPECT_EQ(parsed_value.filename_pattern_monitor, L"monitor_%N");
    EXPECT_EQ(parsed_value.filename_pattern_window, L"window_%T");
    EXPECT_EQ(parsed_value.default_save_format, L"png");
}

TEST(app_config_json, Serialize_WritesColorMapsAndPaddingColorAsHex) {
    AppConfig config{};
    config.annotation_colors[1] = Make_colorref(0x12, 0x34, 0x56);
    config.highlighter_colors[2] = Make_colorref(0x89, 0xab, 0xcd);
    config.current_annotation_color_index = 1;
    config.current_highlighter_color_index = 2;
    config.padding_color = Make_colorref(0x44, 0x55, 0x66);

    std::string const json = Serialize_app_config_json(config);
    std::optional<AppConfig> const parsed = Parse_app_config_json(json);

    EXPECT_NE(json.find(R"json("#123456")json"), std::string::npos);
    EXPECT_NE(json.find(R"json("#89abcd")json"), std::string::npos);
    EXPECT_NE(json.find(R"json("#445566")json"), std::string::npos);
    ASSERT_TRUE(parsed.has_value());
    if (!parsed.has_value()) {
        return;
    }
    AppConfig const &parsed_value = parsed.value();
    EXPECT_EQ(parsed_value.annotation_colors[1], Make_colorref(0x12, 0x34, 0x56));
    EXPECT_EQ(parsed_value.highlighter_colors[2], Make_colorref(0x89, 0xab, 0xcd));
    EXPECT_EQ(parsed_value.current_annotation_color_index, 1);
    EXPECT_EQ(parsed_value.current_highlighter_color_index, 2);
    EXPECT_EQ(parsed_value.padding_color, Make_colorref(0x44, 0x55, 0x66));
}

TEST(app_config_json, Parse_AcceptsUppercaseHexColors) {
    std::optional<AppConfig> const config = Parse_app_config_json(R"json(
{
  "tools": {
    "colors": { "1": "#AaBbCc" },
    "highlighter": { "colors": { "2": "#DDEEFF" } }
  },
  "save": { "padding_color": "#0A0B0C" }
}
)json");

    ASSERT_TRUE(config.has_value());
    if (!config.has_value()) {
        return;
    }
    AppConfig const &config_value = config.value();
    EXPECT_EQ(config_value.annotation_colors[1], Make_colorref(0xAA, 0xBB, 0xCC));
    EXPECT_EQ(config_value.highlighter_colors[2], Make_colorref(0xDD, 0xEE, 0xFF));
    EXPECT_EQ(config_value.padding_color, Make_colorref(0x0A, 0x0B, 0x0C));
}

TEST(app_config_json, ParseWithDiagnostics_TopLevelNullAndSchemaTypeReportErrors) {
    {
        AppConfigParseResult const result =
            Parse_app_config_json_with_diagnostics("null");

        EXPECT_TRUE(result.Has_error());
        ASSERT_TRUE(result.diagnostic.has_value());
        if (!result.diagnostic.has_value()) {
            return;
        }
        AppConfigDiagnostic const &diagnostic = result.diagnostic.value();
        EXPECT_THAT(diagnostic.message,
                    testing::HasSubstr(L"Top-level JSON value must be an object."));
    }

    {
        AppConfigParseResult const result =
            Parse_app_config_json_with_diagnostics(R"json({"$schema":1})json");

        EXPECT_TRUE(result.Has_error());
        ASSERT_TRUE(result.diagnostic.has_value());
        if (!result.diagnostic.has_value()) {
            return;
        }
        AppConfigDiagnostic const &diagnostic = result.diagnostic.value();
        EXPECT_THAT(diagnostic.message, testing::HasSubstr(L"$schema"));
    }
}

TEST(app_config_json, ParseWithDiagnostics_RejectsMalformedSectionObjectTypes) {
    AppConfigParseResult const result = Parse_app_config_json_with_diagnostics(R"json(
{
  "capture": 0,
  "ui": 0,
  "tools": {
    "brush": 0,
    "line": 0,
    "font": 0,
    "highlighter": 0,
    "text": 0,
    "bubble": 0,
    "obfuscate": 0,
    "colors": []
  },
  "save": 0
}
)json");

    EXPECT_TRUE(result.Has_error());
    ASSERT_TRUE(result.diagnostic.has_value());
}

TEST(app_config_json,
     ParseWithDiagnostics_RejectsColorSlotValueTypesAndSpellCheckUtf8Issues) {
    {
        AppConfigParseResult const result = Parse_app_config_json_with_diagnostics(
            R"json({"tools":{"colors":{"0":7},"highlighter":{"colors":{"0":"#12zz34"}}}})json");

        EXPECT_TRUE(result.Has_error());
        ASSERT_TRUE(result.diagnostic.has_value());
        if (!result.diagnostic.has_value()) {
            return;
        }
        AppConfigDiagnostic const &diagnostic = result.diagnostic.value();
        EXPECT_THAT(diagnostic.message, testing::HasSubstr(L"tools.colors.0"));
    }

    {
        std::string const long_tag(65u, 'a');
        std::string const json =
            "{\"tools\":{\"text\":{\"spell_check_languages\":[\"" + long_tag + "\"]}}}";

        AppConfigParseResult const result =
            Parse_app_config_json_with_diagnostics(json);

        EXPECT_TRUE(result.Has_error());
        ASSERT_TRUE(result.diagnostic.has_value());
        if (!result.diagnostic.has_value()) {
            return;
        }
        AppConfigDiagnostic const &diagnostic = result.diagnostic.value();
        EXPECT_THAT(diagnostic.message, testing::HasSubstr(L"spell_check_languages"));
    }

    {
        std::string json = "{\"tools\":{\"text\":{\"spell_check_languages\":[\"";
        json.push_back(static_cast<char>(0x80));
        json += "\"]}}}";

        AppConfigParseResult const result =
            Parse_app_config_json_with_diagnostics(json);

        EXPECT_TRUE(result.Has_error());
        ASSERT_TRUE(result.diagnostic.has_value());
        if (!result.diagnostic.has_value()) {
            return;
        }
        AppConfigDiagnostic const &diagnostic = result.diagnostic.value();
        EXPECT_THAT(diagnostic.message, testing::HasSubstr(L"spell_check_languages"));
    }
}

TEST(app_config_json, ParseWithDiagnostics_RejectsNonStringSaveFields) {
    AppConfigParseResult const result = Parse_app_config_json_with_diagnostics(
        R"json({"save":{"default_save_format":5,"padding_color":5}})json");

    EXPECT_TRUE(result.Has_error());
    ASSERT_TRUE(result.diagnostic.has_value());
    if (!result.diagnostic.has_value()) {
        return;
    }
    AppConfigDiagnostic const &diagnostic = result.diagnostic.value();
    EXPECT_THAT(diagnostic.message, testing::HasSubstr(L"default_save_format"));
}

TEST(app_config_json, Serialize_WritesUiAndToolSizeOverridesWhenNonDefault) {
    AppConfig config{};
    config.show_balloons = false;
    config.show_selection_size_side_labels = false;
    config.show_selection_size_center_label = false;
    config.brush_size = 7;
    config.highlighter_size = 8;
    config.highlighter_opacity_percent = 91;
    config.highlighter_pause_straighten_ms = 500;
    config.highlighter_pause_straighten_deadzone_px = 11;
    config.text_size = 9;
    config.bubble_size = 11;

    std::string const json = Serialize_app_config_json(config);
    std::optional<AppConfig> const parsed = Parse_app_config_json(json);

    EXPECT_NE(json.find(R"json("ui")json"), std::string::npos);
    EXPECT_NE(json.find(R"json("show_balloons")json"), std::string::npos);
    EXPECT_NE(json.find(R"json("brush")json"), std::string::npos);
    EXPECT_NE(json.find(R"json("highlighter")json"), std::string::npos);
    EXPECT_NE(json.find(R"json("text")json"), std::string::npos);
    EXPECT_NE(json.find(R"json("bubble")json"), std::string::npos);
    ASSERT_TRUE(parsed.has_value());
    if (!parsed.has_value()) {
        return;
    }
    AppConfig const &parsed_value = parsed.value();
    EXPECT_FALSE(parsed_value.show_balloons);
    EXPECT_FALSE(parsed_value.show_selection_size_side_labels);
    EXPECT_FALSE(parsed_value.show_selection_size_center_label);
    EXPECT_EQ(parsed_value.brush_size, 7);
    EXPECT_EQ(parsed_value.highlighter_size, 8);
    EXPECT_EQ(parsed_value.highlighter_opacity_percent, 91);
    EXPECT_EQ(parsed_value.highlighter_pause_straighten_ms, 500);
    EXPECT_EQ(parsed_value.highlighter_pause_straighten_deadzone_px, 11);
    EXPECT_EQ(parsed_value.text_size, 9);
    EXPECT_EQ(parsed_value.bubble_size, 11);
}

TEST(app_config_json, Parse_LegacyToolSizeOverlayDurationIsAcceptedSilently) {
    AppConfigParseResult const parsed = Parse_app_config_json_with_diagnostics(
        R"json({"ui":{"tool_size_overlay_duration_ms":750}})json");
    EXPECT_FALSE(parsed.Has_error());
    EXPECT_EQ(
        Serialize_app_config_json(parsed.config).find("tool_size_overlay_duration_ms"),
        std::string::npos);
}

TEST(app_config, Defaults_UseOneOverlayWindowPerMonitor) {
    EXPECT_TRUE(AppConfig{}.overlay_window_per_monitor);
}

TEST(app_config_json, Parse_OverlayWindowPerMonitor) {
    std::optional<AppConfig> const off =
        Parse_app_config_json(R"json({"ui":{"overlay_window_per_monitor":false}})json");
    ASSERT_TRUE(off.has_value());
    if (off.has_value()) {
        EXPECT_FALSE(off->overlay_window_per_monitor);
    }
    std::optional<AppConfig> const on =
        Parse_app_config_json(R"json({"ui":{"overlay_window_per_monitor":true}})json");
    ASSERT_TRUE(on.has_value());
    if (on.has_value()) {
        EXPECT_TRUE(on->overlay_window_per_monitor);
    }
    std::optional<AppConfig> const missing =
        Parse_app_config_json(R"json({"ui":{"show_balloons":true}})json");
    ASSERT_TRUE(missing.has_value());
    if (missing.has_value()) {
        EXPECT_TRUE(missing->overlay_window_per_monitor);
    }
}

TEST(app_config_json, Parse_RejectsNonBooleanOverlayWindowPerMonitor) {
    EXPECT_FALSE(
        Parse_app_config_json(R"json({"ui":{"overlay_window_per_monitor":"no"}})json")
            .has_value());
}

TEST(app_config_json, Serialize_OverlayWindowPerMonitor_OnlyWhenOffAndRoundTrips) {
    AppConfig config{};
    EXPECT_EQ(Serialize_app_config_json(config).find("overlay_window_per_monitor"),
              std::string::npos);
    config.overlay_window_per_monitor = false;
    std::string const json = Serialize_app_config_json(config);
    EXPECT_NE(json.find(R"json("overlay_window_per_monitor")json"), std::string::npos);
    std::optional<AppConfig> const parsed = Parse_app_config_json(json);
    ASSERT_TRUE(parsed.has_value());
    if (parsed.has_value()) {
        EXPECT_FALSE(parsed->overlay_window_per_monitor);
    }
}

TEST(app_config_json, Parse_RejectsOutOfRangeNumbersAndScientificNotationSafely) {
    EXPECT_FALSE(
        Parse_app_config_json(R"json({"tools":{"brush":{"size":9999999999}}})json")
            .has_value());
    EXPECT_FALSE(
        Parse_app_config_json(R"json({"tools":{"brush":{"size":-9999999999}}})json")
            .has_value());
    EXPECT_FALSE(Parse_app_config_json(R"json({"tools":{"brush":{"size":1e5}}})json")
                     .has_value());
    EXPECT_FALSE(Parse_app_config_json(R"json({"tools":{"brush":{"size":1e-5}}})json")
                     .has_value());
    EXPECT_FALSE(Parse_app_config_json(R"json({"tools":{"brush":{"size":1e+400}}})json")
                     .has_value());
}

TEST(app_config_json, Parse_RejectsTruncatedStringsAndDeepNestingSafely) {
    EXPECT_TRUE(Parse_app_config_json_with_diagnostics(
                    R"json({"save":{"default_save_dir":"foo)json")
                    .Has_error());
    EXPECT_TRUE(Parse_app_config_json_with_diagnostics(
                    R"json({"save":{"default_save_dir":"\)json")
                    .Has_error());
    EXPECT_TRUE(Parse_app_config_json_with_diagnostics(
                    R"json({"save":{"default_save_dir":"\u12)json")
                    .Has_error());

    constexpr size_t nesting_depth = 80;
    std::string deeply_nested;
    deeply_nested.reserve(nesting_depth * 6);
    for (size_t i = 0; i < nesting_depth; ++i) {
        deeply_nested += R"({"a":)";
    }
    deeply_nested += "1";
    deeply_nested.append(nesting_depth, '}');
    AppConfigParseResult const nested_result =
        Parse_app_config_json_with_diagnostics(deeply_nested);
    ASSERT_TRUE(nested_result.Has_error());
    ASSERT_TRUE(nested_result.diagnostic.has_value());
    if (nested_result.diagnostic.has_value()) {
        EXPECT_EQ(nested_result.diagnostic->kind, AppConfigDiagnosticKind::Parse);
    }
}

TEST(app_config_json, Parse_HandlesNonNullTerminatedSlice) {
    std::string const padded =
        R"json({"ui":{"show_balloons":false}}TRAILING_GARBAGE)json";
    std::string_view const slice(padded.data(), padded.find("TRAILING"));
    std::optional<AppConfig> const parsed = Parse_app_config_json(slice);
    ASSERT_TRUE(parsed.has_value());
    if (parsed.has_value()) {
        EXPECT_FALSE(parsed->show_balloons);
    }
}

TEST(app_config_json, Parse_RejectsUnsafeFilenamePatterns) {
    constexpr std::array<char const *, 8> unsafe_patterns = {{
        R"json({"save":{"filename_pattern_region":"..\\..\\evil"}})json",
        R"json({"save":{"filename_pattern_region":"sub/name"}})json",
        R"json({"save":{"filename_pattern_region":"file.txt:ads"}})json",
        R"json({"save":{"filename_pattern_desktop":"NUL"}})json",
        R"json({"save":{"filename_pattern_monitor":"COM1.shot"}})json",
        R"json({"save":{"filename_pattern_window":"shot."}})json",
        R"json({"save":{"filename_pattern_region":"a..b"}})json",
        R"json({"save":{"filename_pattern_region":"bad*name"}})json",
    }};
    for (char const *const json : unsafe_patterns) {
        AppConfigParseResult const result =
            Parse_app_config_json_with_diagnostics(json);
        EXPECT_TRUE(result.Has_error()) << json;
        EXPECT_TRUE(result.config.filename_pattern_region.empty()) << json;
        EXPECT_TRUE(result.config.filename_pattern_desktop.empty()) << json;
        EXPECT_TRUE(result.config.filename_pattern_monitor.empty()) << json;
        EXPECT_TRUE(result.config.filename_pattern_window.empty()) << json;
    }
}

TEST(app_config, Normalize_ClearsUnsafeFilenamePatterns) {
    AppConfig config{};
    config.filename_pattern_region = L"..\\..\\evil";
    config.filename_pattern_desktop = L"NUL";
    config.filename_pattern_monitor = L"file:ads";
    config.filename_pattern_window = L"valid_${title}";
    config.Normalize();
    EXPECT_TRUE(config.filename_pattern_region.empty());
    EXPECT_TRUE(config.filename_pattern_desktop.empty());
    EXPECT_TRUE(config.filename_pattern_monitor.empty());
    EXPECT_EQ(config.filename_pattern_window, L"valid_${title}");
}

TEST(app_config, IsSelfTriggeredConfigWrite_MatchesIdenticalBytesOnly) {
    EXPECT_FALSE(Is_self_triggered_config_write(std::nullopt, std::nullopt));
    EXPECT_FALSE(Is_self_triggered_config_write(std::nullopt, "{}"));
    EXPECT_FALSE(Is_self_triggered_config_write("{}", std::nullopt));
    EXPECT_FALSE(Is_self_triggered_config_write("{\"ui\":{}}", "{}"));
    EXPECT_TRUE(Is_self_triggered_config_write("{\"ui\":{}}", "{\"ui\":{}}"));
}

TEST(app_config, SpellCheckSettingsChanged_DetectsLanguageListChangesOnly) {
    AppConfig before{};
    AppConfig after{};
    EXPECT_FALSE(Spell_check_settings_changed(before, after));

    after.brush_size = 8;
    after.show_balloons = false;
    EXPECT_FALSE(Spell_check_settings_changed(before, after));

    after.spell_check_languages = {L"en-US"};
    EXPECT_TRUE(Spell_check_settings_changed(before, after));

    before.spell_check_languages = {L"en-US"};
    EXPECT_FALSE(Spell_check_settings_changed(before, after));

    after.spell_check_languages = {L"en-US", L"fr-CA"};
    EXPECT_TRUE(Spell_check_settings_changed(before, after));
}

TEST(app_config, EvaluateConfigReload_SkipsSelfTriggeredAndNoOpReloads) {
    AppConfig current{};
    current.brush_size = 8;
    AppConfig reloaded = current;

    // Self-triggered write with no issue transition is skipped even if in-memory
    // state has moved ahead of what was just written.
    reloaded.brush_size = 4;
    ConfigReloadDecision const self_saved =
        Evaluate_config_reload(current, false, reloaded, false, true);
    EXPECT_FALSE(self_saved.should_apply);
    EXPECT_FALSE(self_saved.spell_check_changed);
    EXPECT_FALSE(self_saved.issue_recovered);
    EXPECT_FALSE(self_saved.issue_introduced);

    // External touch producing an identical normalized config with no issue change
    // is also skipped.
    ConfigReloadDecision const identical_external =
        Evaluate_config_reload(current, false, current, false, false);
    EXPECT_FALSE(identical_external.should_apply);
    EXPECT_FALSE(identical_external.spell_check_changed);
}

TEST(app_config,
     EvaluateConfigReload_AppliesExternalNonSpellCheckChangeWithoutRebuild) {
    AppConfig current{};
    current.spell_check_languages = {L"en-US"};
    AppConfig reloaded = current;
    reloaded.show_balloons = false;

    ConfigReloadDecision const decision =
        Evaluate_config_reload(current, false, reloaded, false, false);
    EXPECT_TRUE(decision.should_apply);
    EXPECT_FALSE(decision.spell_check_changed);
    EXPECT_FALSE(decision.issue_recovered);
    EXPECT_FALSE(decision.issue_introduced);
}

TEST(app_config, EvaluateConfigReload_AppliesSpellCheckChangeWithRebuild) {
    AppConfig current{};
    current.spell_check_languages = {L"en-US"};
    AppConfig reloaded = current;
    reloaded.spell_check_languages = {L"fr-CA"};

    ConfigReloadDecision const decision =
        Evaluate_config_reload(current, false, reloaded, false, false);
    EXPECT_TRUE(decision.should_apply);
    EXPECT_TRUE(decision.spell_check_changed);
    EXPECT_FALSE(decision.issue_recovered);
    EXPECT_FALSE(decision.issue_introduced);
}

TEST(app_config, EvaluateConfigReload_DoesNotSkipRecoveryEvenWhenBytesMatchLastSaved) {
    AppConfig const defaults{};
    AppConfig restored = defaults;
    restored.spell_check_languages = {L"en-US"};

    // Recovering from a broken config back to previously self-saved bytes must still
    // apply and report recovery.
    ConfigReloadDecision const recovered =
        Evaluate_config_reload(defaults, true, restored, false, true);
    EXPECT_TRUE(recovered.should_apply);
    EXPECT_TRUE(recovered.spell_check_changed);
    EXPECT_TRUE(recovered.issue_recovered);
    EXPECT_FALSE(recovered.issue_introduced);

    // Recovering to identical defaults must still report recovery without spell-check
    // rebuild.
    ConfigReloadDecision const recovered_defaults =
        Evaluate_config_reload(defaults, true, defaults, false, false);
    EXPECT_TRUE(recovered_defaults.should_apply);
    EXPECT_FALSE(recovered_defaults.spell_check_changed);
    EXPECT_TRUE(recovered_defaults.issue_recovered);
    EXPECT_FALSE(recovered_defaults.issue_introduced);
}

TEST(app_config, EvaluateConfigReload_ReportsIssueIntroduction) {
    AppConfig current{};
    current.spell_check_languages = {L"en-US"};
    AppConfig const fallback_defaults{};

    ConfigReloadDecision const broken =
        Evaluate_config_reload(current, false, fallback_defaults, true, false);
    EXPECT_TRUE(broken.should_apply);
    EXPECT_TRUE(broken.spell_check_changed);
    EXPECT_FALSE(broken.issue_recovered);
    EXPECT_TRUE(broken.issue_introduced);
}

TEST(app_config, CustomAnnotationColorDefaultsNormalizeAndResolveActive) {
    AppConfig config{};
    EXPECT_EQ(config.custom_annotation_color, kDefaultCustomAnnotationColor);
    EXPECT_FALSE(config.current_annotation_color_is_custom);
    EXPECT_EQ(config.Active_annotation_color(),
              kDefaultAnnotationColorPalette[static_cast<size_t>(
                  kDefaultAnnotationColorIndex)]);

    constexpr COLORREF high_byte_color = 0xAA123456u;
    config.custom_annotation_color = high_byte_color;
    config.current_annotation_color_is_custom = true;
    config.Normalize();
    EXPECT_EQ(config.custom_annotation_color, Make_colorref(0x56, 0x34, 0x12));
    EXPECT_EQ(config.Active_annotation_color(), Make_colorref(0x56, 0x34, 0x12));
}

TEST(app_config_json, SerializeAndParseCustomAnnotationColorAndCustomCurrentSlot) {
    AppConfig config{};
    config.custom_annotation_color = Make_colorref(0x3A, 0x7B, 0xD5);
    config.current_annotation_color_is_custom = true;

    std::string const json = Serialize_app_config_json(config);
    EXPECT_NE(json.find(R"json("custom_color": "#3a7bd5")json"), std::string::npos);
    EXPECT_NE(json.find(R"json("current_color": "custom")json"), std::string::npos);

    std::optional<AppConfig> const parsed = Parse_app_config_json(json);
    ASSERT_TRUE(parsed.has_value());
    if (!parsed.has_value()) {
        return;
    }
    EXPECT_EQ(parsed->custom_annotation_color, Make_colorref(0x3A, 0x7B, 0xD5));
    EXPECT_TRUE(parsed->current_annotation_color_is_custom);
    EXPECT_EQ(parsed->Active_annotation_color(), Make_colorref(0x3A, 0x7B, 0xD5));

    // Default custom color is omitted when current_color is custom.
    AppConfig default_custom{};
    default_custom.current_annotation_color_is_custom = true;
    std::string const default_custom_json = Serialize_app_config_json(default_custom);
    EXPECT_EQ(default_custom_json.find("custom_color"), std::string::npos);
    EXPECT_NE(default_custom_json.find(R"json("current_color": "custom")json"),
              std::string::npos);
}

TEST(app_config_json, ParseWithDiagnostics_RejectsInvalidCustomAndCurrentColor) {
    {
        AppConfigParseResult const result = Parse_app_config_json_with_diagnostics(
            R"json({"tools":{"custom_color":"#12zz34"}})json");
        EXPECT_TRUE(result.Has_error());
        ASSERT_TRUE(result.diagnostic.has_value());
        if (result.diagnostic.has_value()) {
            EXPECT_THAT(result.diagnostic->message,
                        testing::HasSubstr(L"tools.custom_color"));
        }
    }
    {
        AppConfigParseResult const result = Parse_app_config_json_with_diagnostics(
            R"json({"tools":{"current_color":"bogus"}})json");
        EXPECT_TRUE(result.Has_error());
        ASSERT_TRUE(result.diagnostic.has_value());
        if (result.diagnostic.has_value()) {
            EXPECT_THAT(result.diagnostic->message,
                        testing::HasSubstr(L"tools.current_color"));
        }
    }
    {
        AppConfigParseResult const result = Parse_app_config_json_with_diagnostics(
            R"json({"tools":{"current_color":8}})json");
        EXPECT_TRUE(result.Has_error());
        ASSERT_TRUE(result.diagnostic.has_value());
        if (result.diagnostic.has_value()) {
            EXPECT_THAT(result.diagnostic->message,
                        testing::HasSubstr(L"tools.current_color"));
        }
    }
}
