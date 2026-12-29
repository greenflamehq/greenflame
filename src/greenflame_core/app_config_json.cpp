#include "greenflame_core/app_config_json.h"
#include "greenflame_core/annotation_palette.h"
#include "greenflame_core/annotation_types.h"
#include "greenflame_core/freehand_smoothing.h"
#include "greenflame_core/save_image_policy.h"
#include "greenflame_core/text_annotation_types.h"

namespace greenflame::core {

namespace {

constexpr size_t kHexColorTextLength = 7;
constexpr size_t kHexColorComponentLength = 2;
constexpr size_t kHexColorRedOffset = 1;
constexpr size_t kHexColorGreenOffset = 3;
constexpr size_t kHexColorBlueOffset = 5;
constexpr COLORREF kColorChannelMask = 0xFF;
constexpr uint8_t kHexLowNibbleMask = 0x0F;
constexpr size_t kMaxConfigPathChars = 259;
constexpr size_t kMaxFilenamePatternChars = 256;
constexpr size_t kMaxTextFontFamilyChars = 128;
constexpr size_t kMaxJsonNestingDepth = 64;
constexpr int32_t kMinToolSize = 1;
constexpr int32_t kMaxToolSize = 50;
constexpr int32_t kMinColorIndex = 0;
constexpr int32_t kMaxAnnotationColorIndex =
    static_cast<int32_t>(kAnnotationColorSlotCount) - 1;
constexpr int32_t kMaxHighlighterColorIndex =
    static_cast<int32_t>(kHighlighterColorSlotCount) - 1;

constexpr std::array<std::string_view, 5> kRootKeys = {
    {"$schema", "capture", "ui", "tools", "save"}};
constexpr std::array<std::string_view, 1> kCaptureKeys = {{"include_cursor"}};
constexpr std::array<std::string_view, 5> kUiKeys = {
    {"show_balloons", "show_selection_size_side_labels",
     "show_selection_size_center_label", "tool_size_overlay_duration_ms",
     "overlay_window_per_monitor"}};
constexpr std::array<std::string_view, 13> kToolsKeys = {
    {"brush", "line", "arrow", "rect", "ellipse", "colors", "custom_color",
     "current_color", "font", "highlighter", "text", "bubble", "obfuscate"}};
constexpr std::array<std::string_view, 4> kFontKeys = {
    {"sans", "serif", "mono", "art"}};
constexpr std::array<std::string_view, 2> kFreehandToolKeys = {
    {"size", "smoothing_mode"}};
constexpr std::array<std::string_view, 3> kLineToolKeys = {
    {"size", "arrow_start", "arrow_end"}};
constexpr std::array<std::string_view, 2> kShapeToolKeys = {{"size", "filled"}};
constexpr std::array<std::string_view, 1> kSizeOnlyKeys = {{"size"}};
constexpr std::array<std::string_view, 7> kHighlighterKeys = {
    {"size", "colors", "current_color", "opacity_percent", "pause_straighten_ms",
     "pause_straighten_deadzone_px", "smoothing_mode"}};
constexpr std::array<std::string_view, 4> kTextAnnotationToolKeys = {
    {"size", "current_font", "font_family", "spell_check_languages"}};
constexpr std::array<std::string_view, 3> kBubbleToolKeys = {
    {"size", "current_font", "font_family"}};
constexpr std::array<std::string_view, 8> kSaveKeys = {
    {"default_save_dir", "last_save_as_dir", "default_save_format", "padding_color",
     "filename_pattern_region", "filename_pattern_desktop", "filename_pattern_monitor",
     "filename_pattern_window"}};
constexpr std::array<std::string_view, 2> kObfuscateKeys = {
    {"block_size", "risk_acknowledged"}};

struct JsonDocDeleter final {
    void operator()(yyjson_doc *doc) const noexcept { yyjson_doc_free(doc); }
};
using ScopedJsonDoc = std::unique_ptr<yyjson_doc, JsonDocDeleter>;

struct JsonMutDocDeleter final {
    void operator()(yyjson_mut_doc *doc) const noexcept { yyjson_mut_doc_free(doc); }
};
using ScopedJsonMutDoc = std::unique_ptr<yyjson_mut_doc, JsonMutDocDeleter>;

struct CFreeDeleter final {
    void operator()(char *ptr) const noexcept { std::free(ptr); }
};
using ScopedJsonText = std::unique_ptr<char, CFreeDeleter>;

[[nodiscard]] bool Contains_key(std::span<const std::string_view> allowed_keys,
                                std::string_view key) noexcept {
    for (std::string_view const allowed : allowed_keys) {
        if (allowed == key) {
            return true;
        }
    }
    return false;
}

[[nodiscard]] std::wstring Widen_ascii(std::string_view value) {
    std::wstring widened;
    widened.reserve(value.size());
    for (char const ch : value) {
        widened.push_back(static_cast<wchar_t>(static_cast<unsigned char>(ch)));
    }
    return widened;
}

[[nodiscard]] std::wstring Join_path(std::wstring_view base, std::string_view child) {
    std::wstring path(base);
    if (!path.empty()) {
        path.push_back(L'.');
    }
    path += Widen_ascii(child);
    return path;
}

[[nodiscard]] bool Try_parse_hex_digit(char ch, uint8_t &value) noexcept {
    if (ch >= '0' && ch <= '9') {
        value = static_cast<uint8_t>(ch - '0');
        return true;
    }
    if (ch >= 'a' && ch <= 'f') {
        value = static_cast<uint8_t>(10 + (ch - 'a'));
        return true;
    }
    if (ch >= 'A' && ch <= 'F') {
        value = static_cast<uint8_t>(10 + (ch - 'A'));
        return true;
    }
    return false;
}

[[nodiscard]] bool Try_parse_hex_byte(std::string_view value, uint8_t &out) noexcept {
    if (value.size() != kHexColorComponentLength) {
        return false;
    }

    uint8_t high = 0;
    uint8_t low = 0;
    if (!Try_parse_hex_digit(value[0], high) || !Try_parse_hex_digit(value[1], low)) {
        return false;
    }

    out = static_cast<uint8_t>((high << 4u) | low);
    return true;
}

[[nodiscard]] std::string_view Get_json_string(yyjson_val *value) noexcept {
    if (value == nullptr || !yyjson_is_str(value)) {
        return {};
    }
    char const *const str = yyjson_get_str(value);
    return str != nullptr ? std::string_view(str, yyjson_get_len(value))
                          : std::string_view{};
}

[[nodiscard]] yyjson_val *Get_json_member(yyjson_val *object,
                                          std::string_view key) noexcept {
    if (object == nullptr || !yyjson_is_obj(object)) {
        return nullptr;
    }
    return yyjson_obj_getn(object, key.data(), key.size());
}

[[nodiscard]] bool Try_parse_color(std::string_view value, COLORREF &out) noexcept {
    if (value.size() != kHexColorTextLength || value[0] != '#') {
        return false;
    }

    uint8_t red = 0;
    uint8_t green = 0;
    uint8_t blue = 0;
    if (!Try_parse_hex_byte(value.substr(kHexColorRedOffset, kHexColorComponentLength),
                            red) ||
        !Try_parse_hex_byte(
            value.substr(kHexColorGreenOffset, kHexColorComponentLength), green) ||
        !Try_parse_hex_byte(value.substr(kHexColorBlueOffset, kHexColorComponentLength),
                            blue)) {
        return false;
    }

    out = Make_colorref(red, green, blue);
    return true;
}

[[nodiscard]] bool Try_decode_utf8(std::string_view value, std::wstring &out) noexcept {
    if (value.empty()) {
        out.clear();
        return true;
    }
    if (value.size() > static_cast<size_t>(std::numeric_limits<int>::max())) {
        return false;
    }

    int const required_chars =
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(),
                            static_cast<int>(value.size()), nullptr, 0);
    if (required_chars <= 0) {
        return false;
    }

    try {
        out.resize(static_cast<size_t>(required_chars));
    } catch (...) {
        out.clear();
        return false;
    }
    int const converted_chars =
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(),
                            static_cast<int>(value.size()), out.data(), required_chars);
    return converted_chars == required_chars;
}

[[nodiscard]] std::string To_utf8(std::wstring const &value) {
    if (value.empty()) {
        return {};
    }

    int const required_chars = WideCharToMultiByte(CP_UTF8, 0, value.c_str(), -1,
                                                   nullptr, 0, nullptr, nullptr);
    if (required_chars <= 1) {
        return {};
    }

    std::string out(static_cast<size_t>(required_chars - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, value.c_str(), -1, out.data(), required_chars,
                        nullptr, nullptr);
    return out;
}

[[nodiscard]] char Hex_digit(uint8_t value) {
    return static_cast<char>((value < 10) ? ('0' + value) : ('a' + (value - 10)));
}

[[nodiscard]] std::string_view Text_font_choice_token(TextFontChoice choice) {
    switch (choice) {
    case TextFontChoice::Sans:
        return "sans";
    case TextFontChoice::Serif:
        return "serif";
    case TextFontChoice::Mono:
        return "mono";
    case TextFontChoice::Art:
        return "art";
    }
    return "sans";
}

[[nodiscard]] std::wstring Freehand_smoothing_mode_message() {
    return L"Must be one of: off, smooth.";
}

[[nodiscard]] std::string To_hex_color(COLORREF color) {
    auto channel = [&](unsigned shift) {
        return static_cast<uint8_t>((color >> shift) & kColorChannelMask);
    };

    uint8_t const red = channel(0);
    uint8_t const green = channel(8);
    uint8_t const blue = channel(16);

    std::string value(kHexColorTextLength, '#');
    value[kHexColorRedOffset] = Hex_digit(static_cast<uint8_t>(red >> 4u));
    value[kHexColorRedOffset + 1] =
        Hex_digit(static_cast<uint8_t>(red & kHexLowNibbleMask));
    value[kHexColorGreenOffset] = Hex_digit(static_cast<uint8_t>(green >> 4u));
    value[kHexColorGreenOffset + 1] =
        Hex_digit(static_cast<uint8_t>(green & kHexLowNibbleMask));
    value[kHexColorBlueOffset] = Hex_digit(static_cast<uint8_t>(blue >> 4u));
    value[kHexColorBlueOffset + 1] =
        Hex_digit(static_cast<uint8_t>(blue & kHexLowNibbleMask));
    return value;
}

[[nodiscard]] bool Has_non_whitespace(std::wstring_view value) noexcept {
    for (wchar_t const ch : value) {
        if (std::iswspace(ch) == 0) {
            return true;
        }
    }
    return false;
}

[[nodiscard]] bool Try_read_int32(yyjson_val *value, int32_t &out) noexcept {
    if (value == nullptr || !yyjson_is_int(value)) {
        return false;
    }

    if (yyjson_is_sint(value)) {
        int64_t const parsed = yyjson_get_sint(value);
        if (parsed < static_cast<int64_t>(std::numeric_limits<int32_t>::min()) ||
            parsed > static_cast<int64_t>(std::numeric_limits<int32_t>::max())) {
            return false;
        }
        out = static_cast<int32_t>(parsed);
        return true;
    }

    uint64_t const parsed = yyjson_get_uint(value);
    if (parsed > static_cast<uint64_t>(std::numeric_limits<int32_t>::max())) {
        return false;
    }
    out = static_cast<int32_t>(parsed);
    return true;
}

class JsonSyntaxChecker final {
  public:
    explicit JsonSyntaxChecker(std::string_view text) : text_(text) {}

    [[nodiscard]] std::optional<AppConfigDiagnostic> Check() {
        Skip_whitespace();
        if (!Parse_value()) {
            return diagnostic_;
        }

        Skip_whitespace();
        if (!At_end()) {
            (void)Fail(L"Unexpected trailing characters after the root JSON value.");
        }
        return diagnostic_;
    }

  private:
    struct DepthGuard final {
        explicit DepthGuard(size_t &depth) noexcept : depth_(depth) { ++depth_; }
        ~DepthGuard() { --depth_; }

        DepthGuard(DepthGuard const &) = delete;
        DepthGuard &operator=(DepthGuard const &) = delete;

      private:
        size_t &depth_;
    };

    [[nodiscard]] bool At_end() const noexcept { return index_ >= text_.size(); }

    [[nodiscard]] char Peek() const noexcept { return At_end() ? '\0' : text_[index_]; }

    char Advance() noexcept {
        char const ch = Peek();
        if (!At_end()) {
            ++index_;
            if (ch == '\n') {
                ++line_;
                column_ = 1;
            } else {
                ++column_;
            }
        }
        return ch;
    }

    void Skip_whitespace() noexcept {
        while (!At_end() && std::isspace(static_cast<unsigned char>(Peek())) != 0) {
            (void)Advance();
        }
    }

    bool Fail(std::wstring_view message) {
        if (!diagnostic_.has_value()) {
            diagnostic_ = AppConfigDiagnostic{AppConfigDiagnosticKind::Parse,
                                              std::wstring(message), line_, column_};
        }
        return false;
    }

    bool Parse_value() {
        Skip_whitespace();
        if (At_end()) {
            return Fail(L"Unexpected end of file.");
        }

        switch (Peek()) {
        case '{':
            return Parse_object();
        case '[':
            return Parse_array();
        case '"':
            return Parse_string();
        case 't':
            return Parse_literal("true", L"true");
        case 'f':
            return Parse_literal("false", L"false");
        case 'n':
            return Parse_literal("null", L"null");
        default:
            break;
        }

        if (Peek() == '-' || std::isdigit(static_cast<unsigned char>(Peek())) != 0) {
            return Parse_number();
        }

        return Fail(L"Unexpected character while parsing a JSON value.");
    }

    bool Parse_object() {
        if (depth_ >= kMaxJsonNestingDepth) {
            return Fail(L"JSON nesting depth exceeds maximum allowed limit.");
        }
        DepthGuard const depth_guard(depth_);

        (void)Advance();
        Skip_whitespace();
        if (At_end()) {
            return Fail(L"Unexpected end of file inside an object.");
        }
        if (Peek() == '}') {
            (void)Advance();
            return true;
        }

        while (true) {
            if (Peek() != '"') {
                return Fail(L"Expected a quoted object property name.");
            }
            if (!Parse_string()) {
                return false;
            }

            Skip_whitespace();
            if (At_end()) {
                return Fail(L"Unexpected end of file after an object property name.");
            }
            if (Peek() != ':') {
                return Fail(L"Expected ':' after an object property name.");
            }
            (void)Advance();

            if (!Parse_value()) {
                return false;
            }

            Skip_whitespace();
            if (At_end()) {
                return Fail(L"Unexpected end of file inside an object.");
            }
            if (Peek() == '}') {
                (void)Advance();
                return true;
            }
            if (Peek() != ',') {
                return Fail(L"Expected ',' or '}' after an object member.");
            }
            (void)Advance();
            Skip_whitespace();
            if (At_end()) {
                return Fail(L"Unexpected end of file after ','.");
            }
        }
    }

    bool Parse_array() {
        if (depth_ >= kMaxJsonNestingDepth) {
            return Fail(L"JSON nesting depth exceeds maximum allowed limit.");
        }
        DepthGuard const depth_guard(depth_);

        (void)Advance();
        Skip_whitespace();
        if (At_end()) {
            return Fail(L"Unexpected end of file inside an array.");
        }
        if (Peek() == ']') {
            (void)Advance();
            return true;
        }

        while (true) {
            if (!Parse_value()) {
                return false;
            }

            Skip_whitespace();
            if (At_end()) {
                return Fail(L"Unexpected end of file inside an array.");
            }
            if (Peek() == ']') {
                (void)Advance();
                return true;
            }
            if (Peek() != ',') {
                return Fail(L"Expected ',' or ']' after an array element.");
            }
            (void)Advance();
            Skip_whitespace();
            if (At_end()) {
                return Fail(L"Unexpected end of file after ','.");
            }
        }
    }

    bool Parse_string() {
        if (Peek() != '"') {
            return Fail(L"Expected a string.");
        }

        (void)Advance();
        while (!At_end()) {
            char const ch = Advance();
            if (ch == '"') {
                return true;
            }
            if (static_cast<unsigned char>(ch) < 0x20u) {
                return Fail(L"Unescaped control character inside a string.");
            }
            if (ch != '\\') {
                continue;
            }

            if (At_end()) {
                return Fail(L"Unexpected end of file in a string escape sequence.");
            }

            char const escaped = Advance();
            switch (escaped) {
            case '"':
            case '\\':
            case '/':
            case 'b':
            case 'f':
            case 'n':
            case 'r':
            case 't':
                break;
            case 'u':
                for (int i = 0; i < 4; ++i) {
                    if (At_end()) {
                        return Fail(
                            L"Unexpected end of file in a unicode escape sequence.");
                    }
                    if (std::isxdigit(static_cast<unsigned char>(Peek())) == 0) {
                        return Fail(L"Expected a hexadecimal digit in a unicode escape "
                                    L"sequence.");
                    }
                    (void)Advance();
                }
                break;
            default:
                return Fail(L"Invalid escape sequence inside a string.");
            }
        }

        return Fail(L"Unexpected end of file inside a string.");
    }

    bool Parse_number() {
        if (Peek() == '-') {
            (void)Advance();
            if (At_end()) {
                return Fail(L"Unexpected end of file after '-'.");
            }
        }

        if (Peek() == '0') {
            (void)Advance();
        } else if (Peek() >= '1' && Peek() <= '9') {
            do {
                (void)Advance();
            } while (!At_end() &&
                     std::isdigit(static_cast<unsigned char>(Peek())) != 0);
        } else {
            return Fail(L"Expected a digit while parsing a number.");
        }

        if (!At_end() && Peek() == '.') {
            (void)Advance();
            if (At_end() || std::isdigit(static_cast<unsigned char>(Peek())) == 0) {
                return Fail(L"Expected a digit after the decimal point.");
            }
            do {
                (void)Advance();
            } while (!At_end() &&
                     std::isdigit(static_cast<unsigned char>(Peek())) != 0);
        }

        if (!At_end() && (Peek() == 'e' || Peek() == 'E')) {
            (void)Advance();
            if (!At_end() && (Peek() == '+' || Peek() == '-')) {
                (void)Advance();
            }
            if (At_end() || std::isdigit(static_cast<unsigned char>(Peek())) == 0) {
                return Fail(L"Expected an exponent digit.");
            }
            do {
                (void)Advance();
            } while (!At_end() &&
                     std::isdigit(static_cast<unsigned char>(Peek())) != 0);
        }

        return true;
    }

    bool Parse_literal(std::string_view literal, std::wstring_view expected) {
        for (char const expected_char : literal) {
            if (At_end()) {
                return Fail(L"Unexpected end of file while parsing a literal.");
            }
            if (Peek() != expected_char) {
                std::wstring message = L"Expected literal '";
                message += expected;
                message += L"'.";
                return Fail(message);
            }
            (void)Advance();
        }
        return true;
    }

    std::string_view text_;
    size_t index_ = 0;
    size_t line_ = 1;
    size_t column_ = 1;
    size_t depth_ = 0;
    std::optional<AppConfigDiagnostic> diagnostic_ = std::nullopt;
};

[[nodiscard]] ScopedJsonDoc Load_json_document(std::string_view json_text) noexcept {
    if (json_text.empty()) {
        return {};
    }
    return ScopedJsonDoc(yyjson_read(json_text.data(), json_text.size(),
                                     YYJSON_READ_ALLOW_INVALID_UNICODE));
}

struct ParseContext final {
    AppConfigParseResult result = {};

    void Report_schema_error(std::wstring_view path, std::wstring_view detail) {
        if (result.diagnostic.has_value()) {
            return;
        }

        std::wstring message = {};
        if (!path.empty()) {
            message += path;
            message += L": ";
        }
        message += detail;
        result.diagnostic =
            AppConfigDiagnostic{AppConfigDiagnosticKind::Schema, std::move(message),
                                std::nullopt, std::nullopt};
    }
};

void Report_unknown_keys(yyjson_val *object,
                         std::span<const std::string_view> allowed_keys,
                         std::wstring_view path, ParseContext &ctx) {
    if (object == nullptr || !yyjson_is_obj(object)) {
        return;
    }

    yyjson_obj_iter iter = yyjson_obj_iter_with(object);
    while (yyjson_val *const key_val = yyjson_obj_iter_next(&iter)) {
        std::string_view const key = Get_json_string(key_val);
        if (!Contains_key(allowed_keys, key)) {
            ctx.Report_schema_error(Join_path(path, key), L"Unknown property.");
        }
    }
}

[[nodiscard]] std::wstring Integer_range_message(int32_t min_value, int32_t max_value) {
    std::wstring message = L"Must be an integer between ";
    message += std::to_wstring(min_value);
    message += L" and ";
    message += std::to_wstring(max_value);
    message += L".";
    return message;
}

[[nodiscard]] std::wstring Max_length_message(size_t max_chars) {
    std::wstring message = L"Must be ";
    message += std::to_wstring(max_chars);
    message += L" characters or fewer.";
    return message;
}

void Apply_integer_property(yyjson_val *object, std::string_view key,
                            std::wstring_view path, int32_t min_value,
                            int32_t max_value, int32_t &target, ParseContext &ctx) {
    yyjson_val *const member = Get_json_member(object, key);
    if (member == nullptr) {
        return;
    }

    int32_t parsed = 0;
    if (!Try_read_int32(member, parsed)) {
        ctx.Report_schema_error(Join_path(path, key), L"Must be an integer.");
        return;
    }
    if (parsed < min_value || parsed > max_value) {
        ctx.Report_schema_error(Join_path(path, key),
                                Integer_range_message(min_value, max_value));
        return;
    }

    target = parsed;
}

void Apply_bool_property(yyjson_val *object, std::string_view key,
                         std::wstring_view path, bool &target, ParseContext &ctx) {
    yyjson_val *const member = Get_json_member(object, key);
    if (member == nullptr) {
        return;
    }
    if (!yyjson_is_bool(member)) {
        ctx.Report_schema_error(Join_path(path, key), L"Must be a boolean.");
        return;
    }

    target = yyjson_get_bool(member);
}

void Apply_non_empty_string_property(yyjson_val *object, std::string_view key,
                                     std::wstring_view path, size_t max_chars,
                                     std::wstring &target, bool require_non_whitespace,
                                     ParseContext &ctx) {
    yyjson_val *const member = Get_json_member(object, key);
    if (member == nullptr) {
        return;
    }
    if (!yyjson_is_str(member)) {
        ctx.Report_schema_error(Join_path(path, key), L"Must be a string.");
        return;
    }

    std::string_view const utf8_value = Get_json_string(member);
    if (utf8_value.empty()) {
        ctx.Report_schema_error(Join_path(path, key), L"Must not be empty.");
        return;
    }

    std::wstring decoded = {};
    if (!Try_decode_utf8(utf8_value, decoded)) {
        ctx.Report_schema_error(Join_path(path, key), L"Must be valid UTF-8.");
        return;
    }
    if (decoded.empty()) {
        ctx.Report_schema_error(Join_path(path, key), L"Must not be empty.");
        return;
    }
    if (decoded.find(L'\0') != std::wstring::npos) {
        ctx.Report_schema_error(Join_path(path, key),
                                L"Must not contain NUL characters.");
        return;
    }
    if (decoded.size() > max_chars) {
        ctx.Report_schema_error(Join_path(path, key), Max_length_message(max_chars));
        return;
    }
    if (require_non_whitespace && !Has_non_whitespace(decoded)) {
        ctx.Report_schema_error(Join_path(path, key),
                                L"Must contain at least one non-whitespace character.");
        return;
    }

    target = std::move(decoded);
}

void Apply_filename_pattern_property(yyjson_val *object, std::string_view key,
                                     std::wstring_view path, std::wstring &target,
                                     ParseContext &ctx) {
    yyjson_val *const member = Get_json_member(object, key);
    if (member == nullptr) {
        return;
    }
    if (!yyjson_is_str(member)) {
        ctx.Report_schema_error(Join_path(path, key), L"Must be a string.");
        return;
    }

    std::string_view const utf8_value = Get_json_string(member);
    if (utf8_value.empty()) {
        ctx.Report_schema_error(Join_path(path, key), L"Must not be empty.");
        return;
    }

    std::wstring decoded = {};
    if (!Try_decode_utf8(utf8_value, decoded)) {
        ctx.Report_schema_error(Join_path(path, key), L"Must be valid UTF-8.");
        return;
    }
    if (decoded.empty()) {
        ctx.Report_schema_error(Join_path(path, key), L"Must not be empty.");
        return;
    }
    if (decoded.size() > kMaxFilenamePatternChars) {
        ctx.Report_schema_error(Join_path(path, key),
                                Max_length_message(kMaxFilenamePatternChars));
        return;
    }
    if (!Is_valid_filename_pattern(decoded)) {
        ctx.Report_schema_error(Join_path(path, key),
                                L"Must be a valid filename pattern without path "
                                L"separators, ':', '..', or reserved device names.");
        return;
    }

    target = std::move(decoded);
}

void Apply_font_choice_property(yyjson_val *object, std::string_view key,
                                std::wstring_view path, TextFontChoice &target,
                                ParseContext &ctx) {
    yyjson_val *const member = Get_json_member(object, key);
    if (member == nullptr) {
        return;
    }
    if (!yyjson_is_str(member)) {
        ctx.Report_schema_error(Join_path(path, key), L"Must be a string.");
        return;
    }

    std::string_view const value = Get_json_string(member);
    if (value == "sans") {
        target = TextFontChoice::Sans;
        return;
    }
    if (value == "serif") {
        target = TextFontChoice::Serif;
        return;
    }
    if (value == "mono") {
        target = TextFontChoice::Mono;
        return;
    }
    if (value == "art") {
        target = TextFontChoice::Art;
        return;
    }

    ctx.Report_schema_error(Join_path(path, key),
                            L"Must be one of: sans, serif, mono, art.");
}

void Apply_smoothing_mode_property(yyjson_val *object, std::string_view key,
                                   std::wstring_view path,
                                   FreehandSmoothingMode &target, ParseContext &ctx) {
    yyjson_val *const member = Get_json_member(object, key);
    if (member == nullptr) {
        return;
    }
    if (!yyjson_is_str(member)) {
        ctx.Report_schema_error(Join_path(path, key), L"Must be a string.");
        return;
    }

    std::optional<FreehandSmoothingMode> const mode =
        Freehand_smoothing_mode_from_token(Get_json_string(member));
    if (!mode.has_value()) {
        ctx.Report_schema_error(Join_path(path, key),
                                Freehand_smoothing_mode_message());
        return;
    }
    target = *mode;
}

template <size_t SlotCount>
void Apply_color_map_property(yyjson_val *object, std::string_view key,
                              std::wstring_view path,
                              std::array<COLORREF, SlotCount> &target,
                              ParseContext &ctx) {
    yyjson_val *const colors = Get_json_member(object, key);
    if (colors == nullptr) {
        return;
    }

    std::wstring const colors_path = Join_path(path, key);
    if (!yyjson_is_obj(colors)) {
        ctx.Report_schema_error(colors_path, L"Must be an object.");
        return;
    }

    yyjson_obj_iter iter = yyjson_obj_iter_with(colors);
    while (yyjson_val *const slot_key_val = yyjson_obj_iter_next(&iter)) {
        yyjson_val *const slot_value = yyjson_obj_iter_get_val(slot_key_val);
        std::string_view const slot_key = Get_json_string(slot_key_val);
        if (slot_key.size() != 1 || slot_key[0] < '0' ||
            slot_key[0] >= static_cast<char>('0' + SlotCount)) {
            ctx.Report_schema_error(Join_path(colors_path, slot_key),
                                    L"Unknown color slot.");
            continue;
        }
        if (!yyjson_is_str(slot_value)) {
            ctx.Report_schema_error(Join_path(colors_path, slot_key),
                                    L"Must be a #rrggbb color string.");
            continue;
        }

        std::string_view const color_text = Get_json_string(slot_value);
        COLORREF parsed = 0;
        if (!Try_parse_color(color_text, parsed)) {
            ctx.Report_schema_error(Join_path(colors_path, slot_key),
                                    L"Must be a #rrggbb color string.");
            continue;
        }

        target[static_cast<size_t>(slot_key[0] - '0')] = parsed;
    }
}

void Apply_freehand_tool_object(yyjson_val *object, std::wstring_view path,
                                int32_t &size_target,
                                FreehandSmoothingMode &mode_target, ParseContext &ctx) {
    if (!yyjson_is_obj(object)) {
        ctx.Report_schema_error(path, L"Must be an object.");
        return;
    }

    Report_unknown_keys(object, kFreehandToolKeys, path, ctx);
    Apply_integer_property(object, "size", path, kMinToolSize, kMaxToolSize,
                           size_target, ctx);
    Apply_smoothing_mode_property(object, "smoothing_mode", path, mode_target, ctx);
}

void Apply_line_tool_object(yyjson_val *object, ParseContext &ctx,
                            bool &has_explicit_line_size) {
    constexpr std::wstring_view path = L"tools.line";

    if (!yyjson_is_obj(object)) {
        ctx.Report_schema_error(path, L"Must be an object.");
        return;
    }

    Report_unknown_keys(object, kLineToolKeys, path, ctx);
    has_explicit_line_size = Get_json_member(object, "size") != nullptr;
    Apply_integer_property(object, "size", path, kMinToolSize, kMaxToolSize,
                           ctx.result.config.line_size, ctx);
    Apply_bool_property(object, "arrow_start", path, ctx.result.config.line_arrow_start,
                        ctx);
    Apply_bool_property(object, "arrow_end", path, ctx.result.config.line_arrow_end,
                        ctx);
}

void Apply_size_only_object(yyjson_val *object, std::wstring_view path, int32_t &target,
                            ParseContext &ctx) {
    if (!yyjson_is_obj(object)) {
        ctx.Report_schema_error(path, L"Must be an object.");
        return;
    }

    Report_unknown_keys(object, kSizeOnlyKeys, path, ctx);
    Apply_integer_property(object, "size", path, kMinToolSize, kMaxToolSize, target,
                           ctx);
}

void Apply_shape_tool_object(yyjson_val *object, std::wstring_view path,
                             int32_t &size_target, bool &filled_target,
                             ParseContext &ctx) {
    if (!yyjson_is_obj(object)) {
        ctx.Report_schema_error(path, L"Must be an object.");
        return;
    }

    Report_unknown_keys(object, kShapeToolKeys, path, ctx);
    Apply_integer_property(object, "size", path, kMinToolSize, kMaxToolSize,
                           size_target, ctx);
    Apply_bool_property(object, "filled", path, filled_target, ctx);
}

void Apply_obfuscate_object(yyjson_val *object, ParseContext &ctx) {
    constexpr std::wstring_view path = L"tools.obfuscate";

    if (!yyjson_is_obj(object)) {
        ctx.Report_schema_error(path, L"Must be an object.");
        return;
    }

    Report_unknown_keys(object, kObfuscateKeys, path, ctx);
    Apply_integer_property(object, "block_size", path, kMinToolSize, kMaxToolSize,
                           ctx.result.config.obfuscate_block_size, ctx);
    Apply_bool_property(object, "risk_acknowledged", path,
                        ctx.result.config.obfuscate_risk_acknowledged, ctx);
}

void Apply_capture_object(yyjson_val *object, ParseContext &ctx) {
    constexpr std::wstring_view path = L"capture";

    if (!yyjson_is_obj(object)) {
        ctx.Report_schema_error(path, L"Must be an object.");
        return;
    }

    Report_unknown_keys(object, kCaptureKeys, path, ctx);
    Apply_bool_property(object, "include_cursor", path,
                        ctx.result.config.include_cursor, ctx);
}

void Apply_ui_object(yyjson_val *object, ParseContext &ctx) {
    constexpr std::wstring_view path = L"ui";

    if (!yyjson_is_obj(object)) {
        ctx.Report_schema_error(path, L"Must be an object.");
        return;
    }

    Report_unknown_keys(object, kUiKeys, path, ctx);
    Apply_bool_property(object, "show_balloons", path, ctx.result.config.show_balloons,
                        ctx);
    Apply_bool_property(object, "show_selection_size_side_labels", path,
                        ctx.result.config.show_selection_size_side_labels, ctx);
    Apply_bool_property(object, "show_selection_size_center_label", path,
                        ctx.result.config.show_selection_size_center_label, ctx);
    // Legacy key accepted silently for backwards compatibility with older configs.
    if (yyjson_val *const legacy_duration =
            Get_json_member(object, "tool_size_overlay_duration_ms")) {
        int32_t ignored = 0;
        Apply_integer_property(object, "tool_size_overlay_duration_ms", path, 0,
                               std::numeric_limits<int32_t>::max(), ignored, ctx);
        (void)legacy_duration;
    }
    Apply_bool_property(object, "overlay_window_per_monitor", path,
                        ctx.result.config.overlay_window_per_monitor, ctx);
}

void Apply_font_object(yyjson_val *object, ParseContext &ctx) {
    constexpr std::wstring_view path = L"tools.font";

    if (!yyjson_is_obj(object)) {
        ctx.Report_schema_error(path, L"Must be an object.");
        return;
    }

    Report_unknown_keys(object, kFontKeys, path, ctx);
    Apply_non_empty_string_property(object, "sans", path, kMaxTextFontFamilyChars,
                                    ctx.result.config.text_font_sans, true, ctx);
    Apply_non_empty_string_property(object, "serif", path, kMaxTextFontFamilyChars,
                                    ctx.result.config.text_font_serif, true, ctx);
    Apply_non_empty_string_property(object, "mono", path, kMaxTextFontFamilyChars,
                                    ctx.result.config.text_font_mono, true, ctx);
    Apply_non_empty_string_property(object, "art", path, kMaxTextFontFamilyChars,
                                    ctx.result.config.text_font_art, true, ctx);
}

void Apply_highlighter_object(yyjson_val *object, ParseContext &ctx) {
    constexpr std::wstring_view path = L"tools.highlighter";

    if (!yyjson_is_obj(object)) {
        ctx.Report_schema_error(path, L"Must be an object.");
        return;
    }

    Report_unknown_keys(object, kHighlighterKeys, path, ctx);
    Apply_integer_property(object, "size", path, kMinToolSize, kMaxToolSize,
                           ctx.result.config.highlighter_size, ctx);
    Apply_smoothing_mode_property(object, "smoothing_mode", path,
                                  ctx.result.config.highlighter_smoothing_mode, ctx);
    Apply_color_map_property(object, "colors", path,
                             ctx.result.config.highlighter_colors, ctx);
    Apply_integer_property(object, "current_color", path, kMinColorIndex,
                           kMaxHighlighterColorIndex,
                           ctx.result.config.current_highlighter_color_index, ctx);
    Apply_integer_property(object, "opacity_percent", path,
                           StrokeStyle::kMinOpacityPercent,
                           StrokeStyle::kMaxOpacityPercent,
                           ctx.result.config.highlighter_opacity_percent, ctx);
    Apply_integer_property(object, "pause_straighten_ms", path, 0,
                           std::numeric_limits<int32_t>::max(),
                           ctx.result.config.highlighter_pause_straighten_ms, ctx);
    Apply_integer_property(object, "pause_straighten_deadzone_px", path, 0,
                           std::numeric_limits<int32_t>::max(),
                           ctx.result.config.highlighter_pause_straighten_deadzone_px,
                           ctx);
}

void Apply_text_tool_object(yyjson_val *object, std::wstring_view path,
                            std::span<const std::string_view> allowed_keys,
                            int32_t &size_target, TextFontChoice &font_target,
                            std::wstring &font_family_target,
                            std::vector<std::wstring> *spell_check_languages,
                            ParseContext &ctx) {
    constexpr size_t max_spell_check_language_chars = 64;
    constexpr size_t max_spell_check_language_count = 8;

    if (!yyjson_is_obj(object)) {
        ctx.Report_schema_error(path, L"Must be an object.");
        return;
    }

    Report_unknown_keys(object, allowed_keys, path, ctx);
    Apply_integer_property(object, "size", path, kMinToolSize, kMaxToolSize,
                           size_target, ctx);
    Apply_font_choice_property(object, "current_font", path, font_target, ctx);
    Apply_non_empty_string_property(object, "font_family", path,
                                    kMaxTextFontFamilyChars, font_family_target, true,
                                    ctx);
    yyjson_val *const arr = spell_check_languages != nullptr
                                ? Get_json_member(object, "spell_check_languages")
                                : nullptr;
    if (arr != nullptr) {
        std::wstring_view const langs_path = L"tools.text.spell_check_languages";
        if (!yyjson_is_arr(arr)) {
            ctx.Report_schema_error(langs_path,
                                    L"Must be an array of BCP-47 language strings.");
        } else if (yyjson_arr_size(arr) > max_spell_check_language_count) {
            ctx.Report_schema_error(langs_path, L"Too many languages (max 8).");
        } else {
            std::vector<std::wstring> langs;
            bool ok = true;
            yyjson_arr_iter iter = yyjson_arr_iter_with(arr);
            while (yyjson_val *const element = yyjson_arr_iter_next(&iter)) {
                if (!yyjson_is_str(element)) {
                    ctx.Report_schema_error(langs_path,
                                            L"Each entry must be a string.");
                    ok = false;
                    break;
                }
                std::string_view const utf8_tag = Get_json_string(element);
                if (utf8_tag.empty() ||
                    utf8_tag.size() > max_spell_check_language_chars) {
                    ctx.Report_schema_error(
                        langs_path, L"Each language tag must be 1–64 characters.");
                    ok = false;
                    break;
                }
                std::wstring decoded;
                if (!Try_decode_utf8(utf8_tag, decoded) || decoded.empty() ||
                    decoded.find(L'\0') != std::wstring::npos) {
                    ctx.Report_schema_error(langs_path,
                                            L"Each entry must be valid UTF-8.");
                    ok = false;
                    break;
                }
                langs.push_back(std::move(decoded));
            }
            if (ok) {
                *spell_check_languages = std::move(langs);
            }
        }
    }
}

void Apply_custom_annotation_color_property(yyjson_val *object, ParseContext &ctx) {
    constexpr std::wstring_view path = L"tools.custom_color";

    yyjson_val *const member = Get_json_member(object, "custom_color");
    if (member == nullptr) {
        return;
    }
    if (!yyjson_is_str(member)) {
        ctx.Report_schema_error(path, L"Must be a #rrggbb color string.");
        return;
    }

    std::string_view const color_text = Get_json_string(member);
    COLORREF parsed = 0;
    if (!Try_parse_color(color_text, parsed)) {
        ctx.Report_schema_error(path, L"Must be a #rrggbb color string.");
        return;
    }

    ctx.result.config.custom_annotation_color = parsed;
}

void Apply_current_annotation_color_property(yyjson_val *object, ParseContext &ctx) {
    constexpr std::wstring_view path = L"tools.current_color";

    yyjson_val *const member = Get_json_member(object, "current_color");
    if (member == nullptr) {
        return;
    }
    if (yyjson_is_str(member)) {
        if (Get_json_string(member) == "custom") {
            ctx.result.config.current_annotation_color_is_custom = true;
            return;
        }
        ctx.Report_schema_error(path,
                                L"Must be an integer between 0 and 7 or \"custom\".");
        return;
    }

    int32_t parsed = 0;
    if (!Try_read_int32(member, parsed)) {
        ctx.Report_schema_error(path,
                                L"Must be an integer between 0 and 7 or \"custom\".");
        return;
    }
    if (parsed < kMinColorIndex || parsed > kMaxAnnotationColorIndex) {
        ctx.Report_schema_error(path,
                                L"Must be an integer between 0 and 7 or \"custom\".");
        return;
    }

    ctx.result.config.current_annotation_color_index = parsed;
    ctx.result.config.current_annotation_color_is_custom = false;
}

void Apply_tools_object(yyjson_val *object, ParseContext &ctx) {
    constexpr std::wstring_view path = L"tools";

    if (!yyjson_is_obj(object)) {
        ctx.Report_schema_error(path, L"Must be an object.");
        return;
    }

    Report_unknown_keys(object, kToolsKeys, path, ctx);

    if (yyjson_val *const brush = Get_json_member(object, "brush")) {
        Apply_freehand_tool_object(brush, L"tools.brush", ctx.result.config.brush_size,
                                   ctx.result.config.brush_smoothing_mode, ctx);
    }
    bool has_explicit_line_size = false;
    if (yyjson_val *const line = Get_json_member(object, "line")) {
        Apply_line_tool_object(line, ctx, has_explicit_line_size);
    }
    if (yyjson_val *const arrow = Get_json_member(object, "arrow")) {
        int32_t legacy_arrow_size = ctx.result.config.line_size;
        Apply_size_only_object(arrow, L"tools.arrow", legacy_arrow_size, ctx);
        if (!has_explicit_line_size) {
            ctx.result.config.line_size = legacy_arrow_size;
        }
    }
    if (yyjson_val *const rect = Get_json_member(object, "rect")) {
        Apply_shape_tool_object(rect, L"tools.rect", ctx.result.config.rect_size,
                                ctx.result.config.rect_filled, ctx);
    }
    if (yyjson_val *const ellipse = Get_json_member(object, "ellipse")) {
        Apply_shape_tool_object(ellipse, L"tools.ellipse",
                                ctx.result.config.ellipse_size,
                                ctx.result.config.ellipse_filled, ctx);
    }

    Apply_color_map_property(object, "colors", path,
                             ctx.result.config.annotation_colors, ctx);
    Apply_custom_annotation_color_property(object, ctx);
    Apply_current_annotation_color_property(object, ctx);

    if (yyjson_val *const font = Get_json_member(object, "font")) {
        Apply_font_object(font, ctx);
    }
    if (yyjson_val *const highlighter = Get_json_member(object, "highlighter")) {
        Apply_highlighter_object(highlighter, ctx);
    }
    if (yyjson_val *const text = Get_json_member(object, "text")) {
        Apply_text_tool_object(
            text, L"tools.text", kTextAnnotationToolKeys, ctx.result.config.text_size,
            ctx.result.config.text_current_font, ctx.result.config.text_font_family,
            &ctx.result.config.spell_check_languages, ctx);
    }
    if (yyjson_val *const bubble = Get_json_member(object, "bubble")) {
        Apply_text_tool_object(bubble, L"tools.bubble", kBubbleToolKeys,
                               ctx.result.config.bubble_size,
                               ctx.result.config.bubble_current_font,
                               ctx.result.config.bubble_font_family, nullptr, ctx);
    }
    if (yyjson_val *const obfuscate = Get_json_member(object, "obfuscate")) {
        Apply_obfuscate_object(obfuscate, ctx);
    }
}

void Apply_default_save_format_property(yyjson_val *object, ParseContext &ctx) {
    constexpr std::wstring_view path = L"save.default_save_format";

    yyjson_val *const member = Get_json_member(object, "default_save_format");
    if (member == nullptr) {
        return;
    }
    if (!yyjson_is_str(member)) {
        ctx.Report_schema_error(path, L"Must be a string.");
        return;
    }

    std::string_view const format = Get_json_string(member);
    if (format != "png" && format != "jpg" && format != "bmp") {
        ctx.Report_schema_error(path, L"Must be one of: png, jpg, bmp.");
        return;
    }

    if (!Try_decode_utf8(format, ctx.result.config.default_save_format)) {
        ctx.Report_schema_error(path, L"Must be valid UTF-8.");
    }
}

void Apply_padding_color_property(yyjson_val *object, ParseContext &ctx) {
    constexpr std::wstring_view path = L"save.padding_color";

    yyjson_val *const member = Get_json_member(object, "padding_color");
    if (member == nullptr) {
        return;
    }
    if (!yyjson_is_str(member)) {
        ctx.Report_schema_error(path, L"Must be a #rrggbb color string.");
        return;
    }

    std::string_view const color_text = Get_json_string(member);
    COLORREF parsed = 0;
    if (!Try_parse_color(color_text, parsed)) {
        ctx.Report_schema_error(path, L"Must be a #rrggbb color string.");
        return;
    }

    ctx.result.config.padding_color = parsed;
}

void Apply_save_object(yyjson_val *object, ParseContext &ctx) {
    constexpr std::wstring_view path = L"save";

    if (!yyjson_is_obj(object)) {
        ctx.Report_schema_error(path, L"Must be an object.");
        return;
    }

    Report_unknown_keys(object, kSaveKeys, path, ctx);
    Apply_non_empty_string_property(object, "default_save_dir", path,
                                    kMaxConfigPathChars,
                                    ctx.result.config.default_save_dir, false, ctx);
    Apply_non_empty_string_property(object, "last_save_as_dir", path,
                                    kMaxConfigPathChars,
                                    ctx.result.config.last_save_as_dir, false, ctx);
    Apply_filename_pattern_property(object, "filename_pattern_region", path,
                                    ctx.result.config.filename_pattern_region, ctx);
    Apply_filename_pattern_property(object, "filename_pattern_desktop", path,
                                    ctx.result.config.filename_pattern_desktop, ctx);
    Apply_filename_pattern_property(object, "filename_pattern_monitor", path,
                                    ctx.result.config.filename_pattern_monitor, ctx);
    Apply_filename_pattern_property(object, "filename_pattern_window", path,
                                    ctx.result.config.filename_pattern_window, ctx);
    Apply_default_save_format_property(object, ctx);
    Apply_padding_color_property(object, ctx);
}

[[nodiscard]] yyjson_mut_val *
Add_mut_object(yyjson_mut_doc *doc, yyjson_mut_val *parent, char const *key) noexcept {
    yyjson_mut_val *const child = yyjson_mut_obj(doc);
    if (child != nullptr) {
        (void)yyjson_mut_obj_add_val(doc, parent, key, child);
    }
    return child;
}

void Add_mut_string(yyjson_mut_doc *doc, yyjson_mut_val *parent, char const *key,
                    std::string_view value) noexcept {
    (void)yyjson_mut_obj_add_strncpy(doc, parent, key, value.data(), value.size());
}

void Add_mut_dynamic_string(yyjson_mut_doc *doc, yyjson_mut_val *parent,
                            std::string_view key, std::string_view value) noexcept {
    yyjson_mut_val *const key_val = yyjson_mut_strncpy(doc, key.data(), key.size());
    yyjson_mut_val *const str_val = yyjson_mut_strncpy(doc, value.data(), value.size());
    if (key_val != nullptr && str_val != nullptr) {
        (void)yyjson_mut_obj_add(parent, key_val, str_val);
    }
}

} // namespace

AppConfigParseResult
Parse_app_config_json_with_diagnostics(std::string_view json_text) noexcept {
    ParseContext ctx = {};
    try {
        if (std::optional<AppConfigDiagnostic> parse_error =
                JsonSyntaxChecker(json_text).Check()) {
            ctx.result.diagnostic = std::move(parse_error);
            return ctx.result;
        }

        ScopedJsonDoc const doc = Load_json_document(json_text);
        yyjson_val *const root = doc ? yyjson_doc_get_root(doc.get()) : nullptr;
        if (root == nullptr) {
            ctx.result.diagnostic = AppConfigDiagnostic{
                AppConfigDiagnosticKind::Parse, L"Failed to parse JSON document.",
                std::nullopt, std::nullopt};
            return ctx.result;
        }
        if (!yyjson_is_obj(root)) {
            ctx.Report_schema_error(L"", L"Top-level JSON value must be an object.");
            return ctx.result;
        }

        Report_unknown_keys(root, kRootKeys, L"", ctx);
        if (yyjson_val *const schema = Get_json_member(root, "$schema");
            schema != nullptr && !yyjson_is_str(schema)) {
            ctx.Report_schema_error(L"$schema", L"Must be a string.");
        }
        if (yyjson_val *const capture = Get_json_member(root, "capture")) {
            Apply_capture_object(capture, ctx);
        }
        if (yyjson_val *const ui = Get_json_member(root, "ui")) {
            Apply_ui_object(ui, ctx);
        }
        if (yyjson_val *const tools = Get_json_member(root, "tools")) {
            Apply_tools_object(tools, ctx);
        }
        if (yyjson_val *const save = Get_json_member(root, "save")) {
            Apply_save_object(save, ctx);
        }
    } catch (...) {
        ctx.result = {};
        try {
            ctx.result.diagnostic = AppConfigDiagnostic{
                AppConfigDiagnosticKind::Parse, L"Failed to parse JSON document.",
                std::nullopt, std::nullopt};
        } catch (...) {
            ctx.result.diagnostic = std::nullopt;
        }
    }

    return ctx.result;
}

std::optional<AppConfig> Parse_app_config_json(std::string_view json_text) noexcept {
    AppConfigParseResult const result =
        Parse_app_config_json_with_diagnostics(json_text);
    if (result.Has_error()) {
        return std::nullopt;
    }
    return result.config;
}

std::string Serialize_app_config_json(AppConfig const &config) {
    AppConfig const defaults{};
    ScopedJsonMutDoc const doc(yyjson_mut_doc_new(nullptr));
    if (!doc) {
        return "{}";
    }

    yyjson_mut_val *const root = yyjson_mut_obj(doc.get());
    if (root == nullptr) {
        return "{}";
    }
    yyjson_mut_doc_set_root(doc.get(), root);

    if (config.include_cursor != defaults.include_cursor) {
        if (yyjson_mut_val *const capture =
                Add_mut_object(doc.get(), root, "capture")) {
            (void)yyjson_mut_obj_add_bool(doc.get(), capture, "include_cursor",
                                          config.include_cursor);
        }
    }

    if (!config.show_balloons || !config.show_selection_size_side_labels ||
        !config.show_selection_size_center_label ||
        config.overlay_window_per_monitor != defaults.overlay_window_per_monitor) {
        if (yyjson_mut_val *const ui = Add_mut_object(doc.get(), root, "ui")) {
            if (!config.show_balloons) {
                (void)yyjson_mut_obj_add_bool(doc.get(), ui, "show_balloons", false);
            }
            if (!config.show_selection_size_side_labels) {
                (void)yyjson_mut_obj_add_bool(doc.get(), ui,
                                              "show_selection_size_side_labels", false);
            }
            if (!config.show_selection_size_center_label) {
                (void)yyjson_mut_obj_add_bool(
                    doc.get(), ui, "show_selection_size_center_label", false);
            }
            if (config.overlay_window_per_monitor !=
                defaults.overlay_window_per_monitor) {
                (void)yyjson_mut_obj_add_bool(doc.get(), ui,
                                              "overlay_window_per_monitor",
                                              config.overlay_window_per_monitor);
            }
        }
    }

    bool const wrote_tools =
        config.brush_size != defaults.brush_size ||
        config.brush_smoothing_mode != defaults.brush_smoothing_mode ||
        config.line_size != defaults.line_size ||
        config.line_arrow_start != defaults.line_arrow_start ||
        config.line_arrow_end != defaults.line_arrow_end ||
        config.rect_size != defaults.rect_size ||
        config.rect_filled != defaults.rect_filled ||
        config.ellipse_size != defaults.ellipse_size ||
        config.ellipse_filled != defaults.ellipse_filled ||
        config.highlighter_size != defaults.highlighter_size ||
        config.bubble_size != defaults.bubble_size ||
        config.obfuscate_block_size != defaults.obfuscate_block_size ||
        config.obfuscate_risk_acknowledged != defaults.obfuscate_risk_acknowledged ||
        config.text_size != defaults.text_size ||
        config.current_annotation_color_index !=
            defaults.current_annotation_color_index ||
        config.current_annotation_color_is_custom !=
            defaults.current_annotation_color_is_custom ||
        config.custom_annotation_color != defaults.custom_annotation_color ||
        config.annotation_colors != defaults.annotation_colors ||
        config.current_highlighter_color_index !=
            defaults.current_highlighter_color_index ||
        config.highlighter_smoothing_mode != defaults.highlighter_smoothing_mode ||
        config.highlighter_opacity_percent != defaults.highlighter_opacity_percent ||
        config.highlighter_pause_straighten_ms !=
            defaults.highlighter_pause_straighten_ms ||
        config.highlighter_pause_straighten_deadzone_px !=
            defaults.highlighter_pause_straighten_deadzone_px ||
        config.highlighter_colors != defaults.highlighter_colors ||
        config.text_current_font != defaults.text_current_font ||
        config.text_font_family != defaults.text_font_family ||
        config.bubble_current_font != defaults.bubble_current_font ||
        config.bubble_font_family != defaults.bubble_font_family ||
        config.text_font_sans != defaults.text_font_sans ||
        config.text_font_serif != defaults.text_font_serif ||
        config.text_font_mono != defaults.text_font_mono ||
        config.text_font_art != defaults.text_font_art ||
        !config.spell_check_languages.empty();

    if (wrote_tools) {
        if (yyjson_mut_val *const tools = Add_mut_object(doc.get(), root, "tools")) {
            if (config.brush_size != defaults.brush_size ||
                config.brush_smoothing_mode != defaults.brush_smoothing_mode) {
                if (yyjson_mut_val *const brush =
                        Add_mut_object(doc.get(), tools, "brush")) {
                    if (config.brush_size != defaults.brush_size) {
                        (void)yyjson_mut_obj_add_int(doc.get(), brush, "size",
                                                     config.brush_size);
                    }
                    if (config.brush_smoothing_mode != defaults.brush_smoothing_mode) {
                        Add_mut_string(
                            doc.get(), brush, "smoothing_mode",
                            Freehand_smoothing_mode_token(config.brush_smoothing_mode));
                    }
                }
            }
            if (config.line_size != defaults.line_size ||
                config.line_arrow_start != defaults.line_arrow_start ||
                config.line_arrow_end != defaults.line_arrow_end) {
                if (yyjson_mut_val *const line =
                        Add_mut_object(doc.get(), tools, "line")) {
                    if (config.line_size != defaults.line_size) {
                        (void)yyjson_mut_obj_add_int(doc.get(), line, "size",
                                                     config.line_size);
                    }
                    if (config.line_arrow_start != defaults.line_arrow_start) {
                        (void)yyjson_mut_obj_add_bool(doc.get(), line, "arrow_start",
                                                      config.line_arrow_start);
                    }
                    if (config.line_arrow_end != defaults.line_arrow_end) {
                        (void)yyjson_mut_obj_add_bool(doc.get(), line, "arrow_end",
                                                      config.line_arrow_end);
                    }
                }
            }
            if (config.rect_size != defaults.rect_size ||
                config.rect_filled != defaults.rect_filled) {
                if (yyjson_mut_val *const rect =
                        Add_mut_object(doc.get(), tools, "rect")) {
                    if (config.rect_size != defaults.rect_size) {
                        (void)yyjson_mut_obj_add_int(doc.get(), rect, "size",
                                                     config.rect_size);
                    }
                    if (config.rect_filled != defaults.rect_filled) {
                        (void)yyjson_mut_obj_add_bool(doc.get(), rect, "filled",
                                                      config.rect_filled);
                    }
                }
            }
            if (config.ellipse_size != defaults.ellipse_size ||
                config.ellipse_filled != defaults.ellipse_filled) {
                if (yyjson_mut_val *const ellipse =
                        Add_mut_object(doc.get(), tools, "ellipse")) {
                    if (config.ellipse_size != defaults.ellipse_size) {
                        (void)yyjson_mut_obj_add_int(doc.get(), ellipse, "size",
                                                     config.ellipse_size);
                    }
                    if (config.ellipse_filled != defaults.ellipse_filled) {
                        (void)yyjson_mut_obj_add_bool(doc.get(), ellipse, "filled",
                                                      config.ellipse_filled);
                    }
                }
            }
            if (config.annotation_colors != defaults.annotation_colors) {
                if (yyjson_mut_val *const colors_obj =
                        Add_mut_object(doc.get(), tools, "colors")) {
                    for (size_t i = 0; i < kAnnotationColorSlotCount; ++i) {
                        if (config.annotation_colors[i] !=
                            defaults.annotation_colors[i]) {
                            Add_mut_dynamic_string(
                                doc.get(), colors_obj, std::to_string(i),
                                To_hex_color(config.annotation_colors[i]));
                        }
                    }
                }
            }
            if (config.custom_annotation_color != defaults.custom_annotation_color) {
                Add_mut_string(doc.get(), tools, "custom_color",
                               To_hex_color(config.custom_annotation_color));
            }
            if (config.current_annotation_color_is_custom) {
                Add_mut_string(doc.get(), tools, "current_color", "custom");
            } else if (config.current_annotation_color_index !=
                       defaults.current_annotation_color_index) {
                (void)yyjson_mut_obj_add_int(doc.get(), tools, "current_color",
                                             config.current_annotation_color_index);
            }
            if (config.text_font_sans != defaults.text_font_sans ||
                config.text_font_serif != defaults.text_font_serif ||
                config.text_font_mono != defaults.text_font_mono ||
                config.text_font_art != defaults.text_font_art) {
                if (yyjson_mut_val *const font =
                        Add_mut_object(doc.get(), tools, "font")) {
                    Add_mut_string(doc.get(), font, "sans",
                                   To_utf8(config.text_font_sans));
                    Add_mut_string(doc.get(), font, "serif",
                                   To_utf8(config.text_font_serif));
                    Add_mut_string(doc.get(), font, "mono",
                                   To_utf8(config.text_font_mono));
                    Add_mut_string(doc.get(), font, "art",
                                   To_utf8(config.text_font_art));
                }
            }
            if (config.highlighter_size != defaults.highlighter_size ||
                config.highlighter_colors != defaults.highlighter_colors ||
                config.current_highlighter_color_index !=
                    defaults.current_highlighter_color_index ||
                config.highlighter_smoothing_mode !=
                    defaults.highlighter_smoothing_mode ||
                config.highlighter_opacity_percent !=
                    defaults.highlighter_opacity_percent ||
                config.highlighter_pause_straighten_ms !=
                    defaults.highlighter_pause_straighten_ms ||
                config.highlighter_pause_straighten_deadzone_px !=
                    defaults.highlighter_pause_straighten_deadzone_px) {
                if (yyjson_mut_val *const highlighter =
                        Add_mut_object(doc.get(), tools, "highlighter")) {
                    if (config.highlighter_size != defaults.highlighter_size) {
                        (void)yyjson_mut_obj_add_int(doc.get(), highlighter, "size",
                                                     config.highlighter_size);
                    }
                    if (config.highlighter_smoothing_mode !=
                        defaults.highlighter_smoothing_mode) {
                        Add_mut_string(doc.get(), highlighter, "smoothing_mode",
                                       Freehand_smoothing_mode_token(
                                           config.highlighter_smoothing_mode));
                    }
                    if (config.highlighter_colors != defaults.highlighter_colors) {
                        if (yyjson_mut_val *const highlighter_colors =
                                Add_mut_object(doc.get(), highlighter, "colors")) {
                            for (size_t i = 0; i < kHighlighterColorSlotCount; ++i) {
                                if (config.highlighter_colors[i] !=
                                    defaults.highlighter_colors[i]) {
                                    Add_mut_dynamic_string(
                                        doc.get(), highlighter_colors,
                                        std::to_string(i),
                                        To_hex_color(config.highlighter_colors[i]));
                                }
                            }
                        }
                    }
                    if (config.current_highlighter_color_index !=
                        defaults.current_highlighter_color_index) {
                        (void)yyjson_mut_obj_add_int(
                            doc.get(), highlighter, "current_color",
                            config.current_highlighter_color_index);
                    }
                    if (config.highlighter_opacity_percent !=
                        defaults.highlighter_opacity_percent) {
                        (void)yyjson_mut_obj_add_int(
                            doc.get(), highlighter, "opacity_percent",
                            config.highlighter_opacity_percent);
                    }
                    if (config.highlighter_pause_straighten_ms !=
                        defaults.highlighter_pause_straighten_ms) {
                        (void)yyjson_mut_obj_add_int(
                            doc.get(), highlighter, "pause_straighten_ms",
                            config.highlighter_pause_straighten_ms);
                    }
                    if (config.highlighter_pause_straighten_deadzone_px !=
                        defaults.highlighter_pause_straighten_deadzone_px) {
                        (void)yyjson_mut_obj_add_int(
                            doc.get(), highlighter, "pause_straighten_deadzone_px",
                            config.highlighter_pause_straighten_deadzone_px);
                    }
                }
            }
            if (config.text_size != defaults.text_size ||
                config.text_current_font != defaults.text_current_font ||
                config.text_font_family != defaults.text_font_family ||
                !config.spell_check_languages.empty()) {
                if (yyjson_mut_val *const text =
                        Add_mut_object(doc.get(), tools, "text")) {
                    if (config.text_size != defaults.text_size) {
                        (void)yyjson_mut_obj_add_int(doc.get(), text, "size",
                                                     config.text_size);
                    }
                    if (config.text_current_font != defaults.text_current_font) {
                        Add_mut_string(
                            doc.get(), text, "current_font",
                            Text_font_choice_token(config.text_current_font));
                    }
                    if (!config.text_font_family.empty()) {
                        Add_mut_string(doc.get(), text, "font_family",
                                       To_utf8(config.text_font_family));
                    }
                    if (!config.spell_check_languages.empty()) {
                        yyjson_mut_val *const langs = yyjson_mut_arr(doc.get());
                        if (langs != nullptr) {
                            for (std::wstring const &tag :
                                 config.spell_check_languages) {
                                std::string const utf8 = To_utf8(tag);
                                (void)yyjson_mut_arr_add_strncpy(
                                    doc.get(), langs, utf8.data(), utf8.size());
                            }
                            (void)yyjson_mut_obj_add_val(
                                doc.get(), text, "spell_check_languages", langs);
                        }
                    }
                }
            }
            if (config.bubble_size != defaults.bubble_size ||
                config.bubble_current_font != defaults.bubble_current_font ||
                config.bubble_font_family != defaults.bubble_font_family) {
                if (yyjson_mut_val *const bubble =
                        Add_mut_object(doc.get(), tools, "bubble")) {
                    if (config.bubble_size != defaults.bubble_size) {
                        (void)yyjson_mut_obj_add_int(doc.get(), bubble, "size",
                                                     config.bubble_size);
                    }
                    if (config.bubble_current_font != defaults.bubble_current_font) {
                        Add_mut_string(
                            doc.get(), bubble, "current_font",
                            Text_font_choice_token(config.bubble_current_font));
                    }
                    if (!config.bubble_font_family.empty()) {
                        Add_mut_string(doc.get(), bubble, "font_family",
                                       To_utf8(config.bubble_font_family));
                    }
                }
            }
            if (config.obfuscate_block_size != defaults.obfuscate_block_size ||
                config.obfuscate_risk_acknowledged !=
                    defaults.obfuscate_risk_acknowledged) {
                if (yyjson_mut_val *const obfuscate =
                        Add_mut_object(doc.get(), tools, "obfuscate")) {
                    if (config.obfuscate_block_size != defaults.obfuscate_block_size) {
                        (void)yyjson_mut_obj_add_int(doc.get(), obfuscate, "block_size",
                                                     config.obfuscate_block_size);
                    }
                    if (config.obfuscate_risk_acknowledged !=
                        defaults.obfuscate_risk_acknowledged) {
                        (void)yyjson_mut_obj_add_bool(
                            doc.get(), obfuscate, "risk_acknowledged",
                            config.obfuscate_risk_acknowledged);
                    }
                }
            }
        }
    }

    bool const wrote_save = !config.default_save_dir.empty() ||
                            !config.last_save_as_dir.empty() ||
                            !config.filename_pattern_region.empty() ||
                            !config.filename_pattern_desktop.empty() ||
                            !config.filename_pattern_monitor.empty() ||
                            !config.filename_pattern_window.empty() ||
                            !config.default_save_format.empty() ||
                            config.padding_color != defaults.padding_color;

    if (wrote_save) {
        if (yyjson_mut_val *const save = Add_mut_object(doc.get(), root, "save")) {
            if (!config.default_save_dir.empty()) {
                Add_mut_string(doc.get(), save, "default_save_dir",
                               To_utf8(config.default_save_dir));
            }
            if (!config.last_save_as_dir.empty()) {
                Add_mut_string(doc.get(), save, "last_save_as_dir",
                               To_utf8(config.last_save_as_dir));
            }
            if (!config.filename_pattern_region.empty()) {
                Add_mut_string(doc.get(), save, "filename_pattern_region",
                               To_utf8(config.filename_pattern_region));
            }
            if (!config.filename_pattern_desktop.empty()) {
                Add_mut_string(doc.get(), save, "filename_pattern_desktop",
                               To_utf8(config.filename_pattern_desktop));
            }
            if (!config.filename_pattern_monitor.empty()) {
                Add_mut_string(doc.get(), save, "filename_pattern_monitor",
                               To_utf8(config.filename_pattern_monitor));
            }
            if (!config.filename_pattern_window.empty()) {
                Add_mut_string(doc.get(), save, "filename_pattern_window",
                               To_utf8(config.filename_pattern_window));
            }
            if (!config.default_save_format.empty()) {
                Add_mut_string(doc.get(), save, "default_save_format",
                               To_utf8(config.default_save_format));
            }
            if (config.padding_color != defaults.padding_color) {
                Add_mut_string(doc.get(), save, "padding_color",
                               To_hex_color(config.padding_color));
            }
        }
    }

    size_t out_len = 0;
    ScopedJsonText const rendered(
        yyjson_mut_write(doc.get(), YYJSON_WRITE_PRETTY_TWO_SPACES, &out_len));
    if (!rendered) {
        return "{}";
    }
    return std::string(rendered.get(), out_len);
}

} // namespace greenflame::core
