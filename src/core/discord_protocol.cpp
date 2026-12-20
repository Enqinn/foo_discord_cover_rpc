#include "core/discord_protocol.h"

#include "core/json_util.h"

#include <sstream>

namespace fdrpc {

std::string truncate_utf8(std::string_view input, size_t max_bytes) {
    if (input.size() <= max_bytes) {
        return std::string(input);
    }
    if (max_bytes == 0) {
        return {};
    }
    size_t len = max_bytes;
    // Do not split a UTF-8 continuation byte (10xxxxxx).
    while (len > 0 && (static_cast<unsigned char>(input[len]) & 0xC0) == 0x80) {
        --len;
    }
    return std::string(input.substr(0, len));
}

std::vector<uint8_t> encode_ipc_frame(DiscordOpcode opcode, std::string_view payload) {
    const uint32_t op = static_cast<uint32_t>(opcode);
    const uint32_t len = static_cast<uint32_t>(payload.size());
    std::vector<uint8_t> frame;
    frame.reserve(8 + payload.size());
    for (int i = 0; i < 4; ++i) {
        frame.push_back(static_cast<uint8_t>((op >> (8 * i)) & 0xFF));
    }
    for (int i = 0; i < 4; ++i) {
        frame.push_back(static_cast<uint8_t>((len >> (8 * i)) & 0xFF));
    }
    frame.insert(frame.end(), payload.begin(), payload.end());
    return frame;
}

std::optional<DecodedIpcFrame> decode_ipc_frame(const uint8_t* data, size_t size) {
    if (data == nullptr || size < 8) return std::nullopt;
    uint32_t op = 0;
    uint32_t len = 0;
    for (int i = 0; i < 4; ++i) {
        op |= static_cast<uint32_t>(data[i]) << (8 * i);
        len |= static_cast<uint32_t>(data[4 + i]) << (8 * i);
    }
    if (size < 8 + static_cast<size_t>(len)) return std::nullopt;
    DecodedIpcFrame out;
    out.opcode = static_cast<DiscordOpcode>(op);
    out.payload.assign(reinterpret_cast<const char*>(data + 8), len);
    return out;
}

std::string build_handshake_payload(std::string_view client_id) {
    std::string out = "{\"v\":1,\"client_id\":";
    out += json_quote(client_id);
    out += "}";
    return out;
}

std::string build_set_activity_payload(uint32_t pid, const PresenceActivity& activity,
                                       std::string_view nonce) {
    // Discord enforces max 128 bytes for details, state, large_text, small_text;
    // min 2 chars for non-empty details/state/texts.
    auto fit_field = [](std::string_view s) -> std::string {
        std::string trimmed = truncate_utf8(s, 128);
        if (trimmed.size() == 1) {
            trimmed.push_back(' ');
        }
        return trimmed;
    };

    std::ostringstream oss;
    oss << "{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":" << pid << ",\"activity\":{";
    oss << "\"type\":" << activity.activity_type;

    if (!activity.details.empty()) {
        oss << ",\"details\":" << json_quote(fit_field(activity.details));
    }
    if (!activity.state.empty()) {
        oss << ",\"state\":" << json_quote(fit_field(activity.state));
    }

    if (activity.start_timestamp.has_value() || activity.end_timestamp.has_value()) {
        oss << ",\"timestamps\":{";
        bool first = true;
        if (activity.start_timestamp.has_value()) {
            oss << "\"start\":" << *activity.start_timestamp;
            first = false;
        }
        if (activity.end_timestamp.has_value()) {
            if (!first) oss << ",";
            oss << "\"end\":" << *activity.end_timestamp;
        }
        oss << "}";
    }

    const bool has_assets = !activity.large_image.empty() || !activity.large_text.empty() ||
                            !activity.small_image.empty() || !activity.small_text.empty();
    if (has_assets) {
        oss << ",\"assets\":{";
        bool first = true;
        if (!activity.large_image.empty()) {
            oss << "\"large_image\":" << json_quote(truncate_utf8(activity.large_image, 256));
            first = false;
        }
        if (!activity.large_text.empty()) {
            if (!first) oss << ",";
            oss << "\"large_text\":" << json_quote(fit_field(activity.large_text));
            first = false;
        }
        if (!activity.small_image.empty()) {
            if (!first) oss << ",";
            oss << "\"small_image\":" << json_quote(truncate_utf8(activity.small_image, 256));
            first = false;
        }
        if (!activity.small_text.empty()) {
            if (!first) oss << ",";
            oss << "\"small_text\":" << json_quote(fit_field(activity.small_text));
        }
        oss << "}";
    }

    oss << "}},\"nonce\":" << json_quote(nonce) << "}";
    return oss.str();
}

std::string build_clear_activity_payload(uint32_t pid, std::string_view nonce) {
    std::ostringstream oss;
    oss << "{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":" << pid << ",\"activity\":null},\"nonce\":"
        << json_quote(nonce) << "}";
    return oss.str();
}

}  // namespace fdrpc
