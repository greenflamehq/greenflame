#include "greenflame_core/app_config.h"
#include "greenflame_core/annotation_types.h"
#include "greenflame_core/save_image_policy.h"

namespace greenflame::core {

namespace {

constexpr size_t kMaxWindowsPathChars = 260;
constexpr size_t kMaxConfigPathChars = kMaxWindowsPathChars - 1;
constexpr COLORREF kColorrefMask = 0x00FFFFFFu;
constexpr int32_t kMinToolSize = 1;
constexpr int32_t kMaxToolSize = 50;

[[nodiscard]] std::wstring_view
Default_text_font_family(TextFontChoice choice) noexcept {
    switch (choice) {
    case TextFontChoice::Sans:
        return L"Arial";
    case TextFontChoice::Serif:
        return L"Times New Roman";
    case TextFontChoice::Mono:
        return L"Courier New";
    case TextFontChoice::Art:
        return L"Comic Sans MS";
    }
    return L"Arial";
}

void Normalize_optional_text_font_family(std::wstring &value) {
    size_t begin = 0;
    size_t end = value.size();
    while (begin < end && std::iswspace(value[begin]) != 0) {
        ++begin;
    }
    while (end > begin && std::iswspace(value[end - 1]) != 0) {
        --end;
    }

    value = value.substr(begin, end - begin);
    if (value.size() > kMaxTextFontFamilyChars) {
        value.resize(kMaxTextFontFamilyChars);
    }
}

void Normalize_text_font_family(std::wstring &value, TextFontChoice choice) {
    Normalize_optional_text_font_family(value);
    if (value.empty()) {
        value.assign(Default_text_font_family(choice));
    }
}

} // namespace

void AppConfig::Normalize() {
    if (default_save_dir.size() > kMaxConfigPathChars) {
        default_save_dir.resize(kMaxConfigPathChars);
    }
    if (last_save_as_dir.size() > kMaxConfigPathChars) {
        last_save_as_dir.resize(kMaxConfigPathChars);
    }

    auto clamp_pattern = [](std::wstring &value) {
        if (value.size() > 256) {
            value.resize(256);
        }
        if (!value.empty() && !Is_valid_filename_pattern(value)) {
            value.clear();
        }
    };
    clamp_pattern(filename_pattern_region);
    clamp_pattern(filename_pattern_desktop);
    clamp_pattern(filename_pattern_monitor);
    clamp_pattern(filename_pattern_window);
    padding_color = static_cast<COLORREF>(padding_color & kColorrefMask);
    brush_size = std::clamp(brush_size, kMinToolSize, kMaxToolSize);
    line_size = std::clamp(line_size, kMinToolSize, kMaxToolSize);
    rect_size = std::clamp(rect_size, kMinToolSize, kMaxToolSize);
    ellipse_size = std::clamp(ellipse_size, kMinToolSize, kMaxToolSize);
    highlighter_size = std::clamp(highlighter_size, kMinToolSize, kMaxToolSize);
    bubble_size = std::clamp(bubble_size, kMinToolSize, kMaxToolSize);
    obfuscate_block_size = std::clamp(obfuscate_block_size, kMinToolSize, kMaxToolSize);
    text_size = std::clamp(text_size, kMinToolSize, kMaxToolSize);
    for (COLORREF &color : annotation_colors) {
        color = static_cast<COLORREF>(color & kColorrefMask);
    }
    custom_annotation_color =
        static_cast<COLORREF>(custom_annotation_color & kColorrefMask);
    current_annotation_color_index =
        Clamp_annotation_color_index(current_annotation_color_index);
    current_highlighter_color_index =
        Clamp_highlighter_color_index(current_highlighter_color_index);
    highlighter_opacity_percent =
        std::clamp(highlighter_opacity_percent, StrokeStyle::kMinOpacityPercent,
                   StrokeStyle::kMaxOpacityPercent);
    highlighter_pause_straighten_ms = std::max(highlighter_pause_straighten_ms, 0);
    highlighter_pause_straighten_deadzone_px =
        std::max(highlighter_pause_straighten_deadzone_px, 0);
    text_current_font = Normalize_text_font_choice(text_current_font);
    Normalize_optional_text_font_family(text_font_family);
    bubble_current_font = Normalize_text_font_choice(bubble_current_font);
    Normalize_optional_text_font_family(bubble_font_family);
    Normalize_text_font_family(text_font_sans, TextFontChoice::Sans);
    Normalize_text_font_family(text_font_serif, TextFontChoice::Serif);
    Normalize_text_font_family(text_font_mono, TextFontChoice::Mono);
    Normalize_text_font_family(text_font_art, TextFontChoice::Art);

    if (default_save_format.empty()) {
        return;
    }

    std::wstring normalized;
    normalized.reserve(default_save_format.size());
    for (wchar_t const ch : default_save_format) {
        normalized.push_back(static_cast<wchar_t>(std::towlower(ch)));
    }

    size_t begin = 0;
    size_t end = normalized.size();
    while (begin < end && std::iswspace(normalized[begin]) != 0) {
        ++begin;
    }
    while (end > begin && std::iswspace(normalized[end - 1]) != 0) {
        --end;
    }
    normalized = normalized.substr(begin, end - begin);

    if (normalized == L"jpeg") {
        normalized = L"jpg";
    }
    if (normalized == L"png" || normalized == L"jpg" || normalized == L"bmp") {
        default_save_format = normalized;
        return;
    }
    default_save_format.clear();
}

bool Is_self_triggered_config_write(
    std::optional<std::string_view> last_saved_json,
    std::optional<std::string_view> current_file_json) noexcept {
    return last_saved_json.has_value() && current_file_json.has_value() &&
           *last_saved_json == *current_file_json;
}

bool Spell_check_settings_changed(AppConfig const &before, AppConfig const &after) {
    return before.spell_check_languages != after.spell_check_languages;
}

ConfigReloadDecision Evaluate_config_reload(AppConfig const &current_config,
                                            bool had_issue,
                                            AppConfig const &reloaded_config,
                                            bool has_issue,
                                            bool matched_last_saved_json) {
    bool const issue_recovered = had_issue && !has_issue;
    bool const issue_introduced = !had_issue && has_issue;
    if (matched_last_saved_json && !had_issue && !has_issue) {
        return {};
    }

    bool const config_changed = !(current_config == reloaded_config);
    if (!config_changed && !issue_recovered && !issue_introduced) {
        return {};
    }

    return ConfigReloadDecision{
        .should_apply = true,
        .spell_check_changed =
            Spell_check_settings_changed(current_config, reloaded_config),
        .issue_recovered = issue_recovered,
        .issue_introduced = issue_introduced,
    };
}

} // namespace greenflame::core
