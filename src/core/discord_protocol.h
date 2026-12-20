#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fdrpc {

enum class DiscordOpcode : uint32_t {
    Handshake = 0,
    Frame = 1,
    Close = 2,
    Ping = 3,
    Pong = 4,
};

struct PresenceActivity {
    // 2 = Listening (shows "Listening to <AppName>" with progress bar in Discord)
    int activity_type = 2;
    std::string details;      // Track title
    std::string state;        // Artist
    std::string large_image;  // HTTPS album cover URL or Discord asset key
    std::string large_text;   // Album name
    std::string small_image;  // Optional small icon key/URL
    std::string small_text;   // e.g. "Playing" / "Paused"
    std::optional<int64_t> start_timestamp;  // Unix seconds
    std::optional<int64_t> end_timestamp;    // Unix seconds
};

// Truncates a UTF-8 string safely to max_bytes without splitting multi-byte sequences.
std::string truncate_utf8(std::string_view input, size_t max_bytes);

// Encodes an IPC frame: [uint32_t opcode LE][uint32_t length LE][payload bytes].
std::vector<uint8_t> encode_ipc_frame(DiscordOpcode opcode, std::string_view payload);

struct DecodedIpcFrame {
    DiscordOpcode opcode;
    std::string payload;
};

// Decodes a complete IPC frame from raw bytes if available.
std::optional<DecodedIpcFrame> decode_ipc_frame(const uint8_t* data, size_t size);

// Builds the JSON payload for OP_HANDSHAKE.
std::string build_handshake_payload(std::string_view client_id);

// Builds the JSON payload for SET_ACTIVITY.
std::string build_set_activity_payload(uint32_t pid, const PresenceActivity& activity,
                                       std::string_view nonce);

// Builds the JSON payload to clear Discord Rich Presence.
std::string build_clear_activity_payload(uint32_t pid, std::string_view nonce);

}  // namespace fdrpc
