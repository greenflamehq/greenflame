#pragma once

#include "greenflame_core/app_config.h"

namespace greenflame {

struct AppConfigLoadIssue final {
    std::wstring summary = {};
    std::wstring detail = {};
    std::wstring consequences = {};
};

struct AppConfigLoadResult final {
    core::AppConfig config = {};
    std::filesystem::path path = {};
    std::optional<AppConfigLoadIssue> issue = std::nullopt;
    bool matched_last_saved_json = false;
};

[[nodiscard]] std::filesystem::path Get_app_config_dir();
[[nodiscard]] std::filesystem::path Get_config_file_path();
[[nodiscard]] AppConfigLoadResult Load_app_config();
// Reloads config after a directory-watcher event. When skip_parse_if_self_saved
// is true and the on-disk bytes match the last JSON written by Save_app_config,
// returns early with matched_last_saved_json = true without reparsing.
[[nodiscard]] AppConfigLoadResult
Load_app_config_for_reload(bool skip_parse_if_self_saved);
[[nodiscard]] bool Save_app_config(core::AppConfig const &config);

} // namespace greenflame
