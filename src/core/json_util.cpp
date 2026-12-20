#include "core/json_util.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>

namespace fdrpc {

std::string json_quote(std::string_view input) {
    std::string out;
    out.reserve(input.size() + 8);
    out.push_back('"');
    for (unsigned char c : input) {
        switch (c) {
            case '"':
                out += "\\\"";
                break;
            case '\\':
                out += "\\\\";
                break;
            case '\b':
                out += "\\b";
                break;
            case '\f':
                out += "\\f";
                break;
            case '\n':
                out += "\\n";
                break;
            case '\r':
                out += "\\r";
                break;
            case '\t':
                out += "\\t";
                break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned int>(c));
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    out.push_back('"');
    return out;
}

std::string url_encode(std::string_view input) {
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(input.size() * 2);
    for (unsigned char c : input) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('%');
            out.push_back(kHex[(c >> 4) & 0x0F]);
            out.push_back(kHex[c & 0x0F]);
        }
    }
    return out;
}

std::string normalize_key(std::string_view input) {
    std::string out;
    out.reserve(input.size());
    bool prev_space = true;
    for (unsigned char c : input) {
        if (std::isspace(c)) {
            if (!prev_space) {
                out.push_back(' ');
                prev_space = true;
            }
        } else {
            out.push_back(static_cast<char>(std::tolower(c)));
            prev_space = false;
        }
    }
    while (!out.empty() && out.back() == ' ') {
        out.pop_back();
    }
    return out;
}

std::string fnv1a_hex(const uint8_t* data, size_t size) {
    uint64_t hash = 14695981039346656037ULL;
    for (size_t i = 0; i < size; ++i) {
        hash ^= static_cast<uint64_t>(data[i]);
        hash *= 1099511628211ULL;
    }
    char buf[17];
    std::snprintf(buf, sizeof(buf), "%016llx", static_cast<unsigned long long>(hash));
    return std::string(buf, 16);
}

namespace {

void append_utf8(std::string& out, uint32_t cp) {
    if (cp <= 0x7F) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | ((cp >> 6) & 0x1F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | ((cp >> 12) & 0x0F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | ((cp >> 18) & 0x07)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

bool parse_hex4(std::string_view sv, size_t pos, uint32_t& out) {
    if (pos + 4 > sv.size()) return false;
    uint32_t val = 0;
    for (size_t i = 0; i < 4; ++i) {
        char c = sv[pos + i];
        val <<= 4;
        if (c >= '0' && c <= '9') {
            val |= static_cast<uint32_t>(c - '0');
        } else if (c >= 'a' && c <= 'f') {
            val |= static_cast<uint32_t>(c - 'a' + 10);
        } else if (c >= 'A' && c <= 'F') {
            val |= static_cast<uint32_t>(c - 'A' + 10);
        } else {
            return false;
        }
    }
    out = val;
    return true;
}

std::optional<std::string> parse_json_string_at(std::string_view json, size_t& pos) {
    if (pos >= json.size() || json[pos] != '"') return std::nullopt;
    ++pos;
    std::string result;
    while (pos < json.size()) {
        char c = json[pos++];
        if (c == '"') {
            return result;
        }
        if (c == '\\') {
            if (pos >= json.size()) return std::nullopt;
            char esc = json[pos++];
            switch (esc) {
                case '"': result.push_back('"'); break;
                case '\\': result.push_back('\\'); break;
                case '/': result.push_back('/'); break;
                case 'b': result.push_back('\b'); break;
                case 'f': result.push_back('\f'); break;
                case 'n': result.push_back('\n'); break;
                case 'r': result.push_back('\r'); break;
                case 't': result.push_back('\t'); break;
                case 'u': {
                    uint32_t cp = 0;
                    if (!parse_hex4(json, pos, cp)) return std::nullopt;
                    pos += 4;
                    if (cp >= 0xD800 && cp <= 0xDBFF && pos + 6 <= json.size() &&
                        json[pos] == '\\' && json[pos + 1] == 'u') {
                        uint32_t low = 0;
                        if (parse_hex4(json, pos + 2, low) && low >= 0xDC00 && low <= 0xDFFF) {
                            pos += 6;
                            cp = 0x10000 + (((cp - 0xD800) << 10) | (low - 0xDC00));
                        }
                    }
                    append_utf8(result, cp);
                    break;
                }
                default:
                    result.push_back(esc);
                    break;
            }
        } else {
            result.push_back(c);
        }
    }
    return std::nullopt;
}

}  // namespace

std::optional<std::string> json_extract_string(std::string_view json, std::string_view key,
                                               size_t start_pos) {
    const std::string needle = json_quote(key);
    size_t pos = start_pos;
    while (pos < json.size()) {
        size_t found = json.find(needle, pos);
        if (found == std::string_view::npos) return std::nullopt;
        size_t cursor = found + needle.size();
        while (cursor < json.size() && std::isspace(static_cast<unsigned char>(json[cursor]))) {
            ++cursor;
        }
        if (cursor < json.size() && json[cursor] == ':') {
            ++cursor;
            while (cursor < json.size() && std::isspace(static_cast<unsigned char>(json[cursor]))) {
                ++cursor;
            }
            if (cursor < json.size() && json[cursor] == '"') {
                return parse_json_string_at(json, cursor);
            }
        }
        pos = found + needle.size();
    }
    return std::nullopt;
}

std::vector<std::string> json_extract_all_strings(std::string_view json, std::string_view key) {
    std::vector<std::string> values;
    const std::string needle = json_quote(key);
    size_t pos = 0;
    while (pos < json.size()) {
        size_t found = json.find(needle, pos);
        if (found == std::string_view::npos) break;
        size_t cursor = found + needle.size();
        while (cursor < json.size() && std::isspace(static_cast<unsigned char>(json[cursor]))) {
            ++cursor;
        }
        if (cursor < json.size() && json[cursor] == ':') {
            ++cursor;
            while (cursor < json.size() && std::isspace(static_cast<unsigned char>(json[cursor]))) {
                ++cursor;
            }
            if (cursor < json.size() && json[cursor] == '"') {
                auto val = parse_json_string_at(json, cursor);
                if (val.has_value()) {
                    values.push_back(std::move(*val));
                }
                pos = cursor;
                continue;
            }
        }
        pos = found + needle.size();
    }
    return values;
}

ImageFormat detect_image_format(const uint8_t* data, size_t size) {
    if (data != nullptr && size >= 8) {
        if (data[0] == 0x89 && data[1] == 0x50 && data[2] == 0x4E && data[3] == 0x47) {
            return {"image/png", "png"};
        }
        if (data[0] == 0xFF && data[1] == 0xD8 && data[2] == 0xFF) {
            return {"image/jpeg", "jpg"};
        }
        if (size >= 12 && data[0] == 'R' && data[1] == 'I' && data[2] == 'F' && data[3] == 'F' &&
            data[8] == 'W' && data[9] == 'E' && data[10] == 'B' && data[11] == 'P') {
            return {"image/webp", "webp"};
        }
        if (data[0] == 'G' && data[1] == 'I' && data[2] == 'F' && data[3] == '8') {
            return {"image/gif", "gif"};
        }
    }
    return {"image/jpeg", "jpg"};
}

}  // namespace fdrpc
