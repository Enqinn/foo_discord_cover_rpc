#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fdrpc {

// Escapes a UTF-8 string into a JSON string literal (including surrounding quotes).
std::string json_quote(std::string_view input);

// URL-encodes a UTF-8 string for query parameters (RFC 3986).
std::string url_encode(std::string_view input);

// Normalizes a string for cache keys (lowercased, trimmed, collapsed whitespace).
std::string normalize_key(std::string_view input);

// Computes a deterministic 64-bit FNV-1a hash returned as 16 lowercase hex chars.
std::string fnv1a_hex(const uint8_t* data, size_t size);

// Extracts the first JSON string value for a given key (e.g. "artworkUrl100").
// Handles escaped characters including \/, \", \\, and \uXXXX.
std::optional<std::string> json_extract_string(std::string_view json, std::string_view key,
                                               size_t start_pos = 0);

// Extracts all JSON string values matching a given key in order of appearance.
std::vector<std::string> json_extract_all_strings(std::string_view json, std::string_view key);

// Detects image MIME type and file extension from magic bytes.
struct ImageFormat {
    std::string mime_type;
    std::string extension;
};

ImageFormat detect_image_format(const uint8_t* data, size_t size);

}  // namespace fdrpc
