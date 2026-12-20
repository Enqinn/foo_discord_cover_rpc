#include "win/discord_ipc_win.h"

#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <string>
#include <vector>

namespace fdrpc {

DiscordIpcClient::~DiscordIpcClient() {
    disconnect();
}

bool DiscordIpcClient::is_connected() const {
    return pipe_handle_ != nullptr;
}

void DiscordIpcClient::disconnect() {
    if (pipe_handle_ != nullptr) {
        CloseHandle(static_cast<HANDLE>(pipe_handle_));
        pipe_handle_ = nullptr;
    }
    connected_client_id_.clear();
}

std::string DiscordIpcClient::next_nonce() {
    return "fdrpc-" + std::to_string(nonce_counter_.fetch_add(1));
}

bool DiscordIpcClient::connect(const std::string& client_id) {
    if (client_id.empty()) {
        disconnect();
        return false;
    }
    if (is_connected() && connected_client_id_ == client_id) {
        return true;
    }
    disconnect();

    for (int i = 0; i < 10; ++i) {
        std::wstring pipe_name = L"\\\\.\\pipe\\discord-ipc-" + std::to_wstring(i);
        HANDLE h = CreateFileW(pipe_name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                               OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) {
            continue;
        }

        pipe_handle_ = static_cast<void*>(h);
        const std::string handshake = build_handshake_payload(client_id);
        if (!write_frame(DiscordOpcode::Handshake, handshake)) {
            disconnect();
            continue;
        }

        // Wait briefly for Discord's READY frame and drain it so the pipe stays healthy.
        Sleep(50);
        drain_available_responses();
        connected_client_id_ = client_id;
        return true;
    }

    return false;
}

bool DiscordIpcClient::write_frame(DiscordOpcode opcode, const std::string& payload) {
    if (pipe_handle_ == nullptr) return false;

    const std::vector<uint8_t> frame = encode_ipc_frame(opcode, payload);
    DWORD written = 0;
    BOOL ok = WriteFile(static_cast<HANDLE>(pipe_handle_), frame.data(),
                        static_cast<DWORD>(frame.size()), &written, nullptr);
    if (!ok || written != frame.size()) {
        disconnect();
        return false;
    }
    return true;
}

void DiscordIpcClient::drain_available_responses() {
    if (pipe_handle_ == nullptr) return;
    HANDLE h = static_cast<HANDLE>(pipe_handle_);
    DWORD bytes_avail = 0;
    while (PeekNamedPipe(h, nullptr, 0, nullptr, &bytes_avail, nullptr) && bytes_avail >= 8) {
        uint8_t header[8];
        DWORD read = 0;
        if (!ReadFile(h, header, 8, &read, nullptr) || read != 8) {
            disconnect();
            return;
        }
        uint32_t len = static_cast<uint32_t>(header[4]) |
                       (static_cast<uint32_t>(header[5]) << 8) |
                       (static_cast<uint32_t>(header[6]) << 16) |
                       (static_cast<uint32_t>(header[7]) << 24);
        if (len > 1024 * 1024) {
            disconnect();
            return;
        }
        std::vector<uint8_t> body(len);
        size_t total = 0;
        while (total < len) {
            DWORD chunk = 0;
            if (!ReadFile(h, body.data() + total, static_cast<DWORD>(len - total), &chunk,
                          nullptr) ||
                chunk == 0) {
                disconnect();
                return;
            }
            total += chunk;
        }
        bytes_avail = 0;
    }
}

bool DiscordIpcClient::set_activity(const PresenceActivity& activity) {
    if (!is_connected()) return false;
    drain_available_responses();
    if (!is_connected()) return false;

    const uint32_t pid = static_cast<uint32_t>(GetCurrentProcessId());
    const std::string payload = build_set_activity_payload(pid, activity, next_nonce());
    if (!write_frame(DiscordOpcode::Frame, payload)) {
        return false;
    }
    drain_available_responses();
    return true;
}

bool DiscordIpcClient::clear_activity() {
    if (!is_connected()) return false;
    drain_available_responses();
    if (!is_connected()) return false;

    const uint32_t pid = static_cast<uint32_t>(GetCurrentProcessId());
    const std::string payload = build_clear_activity_payload(pid, next_nonce());
    if (!write_frame(DiscordOpcode::Frame, payload)) {
        return false;
    }
    drain_available_responses();
    return true;
}

}  // namespace fdrpc

#endif  // _WIN32
