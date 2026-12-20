#pragma once

#include "core/discord_protocol.h"

#include <atomic>
#include <cstdint>
#include <string>

namespace fdrpc {

class DiscordIpcClient {
public:
    DiscordIpcClient() = default;
    ~DiscordIpcClient();

    DiscordIpcClient(const DiscordIpcClient&) = delete;
    DiscordIpcClient& operator=(const DiscordIpcClient&) = delete;

    // Connects to \\.\pipe\discord-ipc-0..9 and sends OP_HANDSHAKE.
    bool connect(const std::string& client_id);
    void disconnect();
    bool is_connected() const;

    bool set_activity(const PresenceActivity& activity);
    bool clear_activity();

private:
    bool write_frame(DiscordOpcode opcode, const std::string& payload);
    void drain_available_responses();
    std::string next_nonce();

    void* pipe_handle_ = nullptr;  // HANDLE (INVALID_HANDLE_VALUE represented as nullptr)
    std::string connected_client_id_;
    std::atomic<uint64_t> nonce_counter_{1};
};

}  // namespace fdrpc
