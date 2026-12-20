#ifdef _WIN32

#include <foobar2000/SDK/foobar2000.h>

#include "core/cover_cache.h"
#include "core/cover_resolver.h"
#include "core/discord_protocol.h"
#include "core/json_util.h"
#include "win/discord_ipc_win.h"
#include "win/win_http_client.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

DECLARE_COMPONENT_VERSION(
    "Discord Cover RPC",
    "1.1.1",
    "Displays foobar2000 now-playing metadata and album covers in Discord Rich Presence.\n"
    "Hybrid cover pipeline: uploads embedded/local cover art (Litterbox -> uguu.se -> "
    "Catbox / ImgBB) with iTunes & MusicBrainz Cover Art Archive fallback and persistent caching.\n"
    "Configure under Preferences -> Advanced -> Tools -> Discord Cover RPC.");

VALIDATE_COMPONENT_FILENAME("foo_discord_cover_rpc.dll");

namespace {

// Unique GUIDs for Advanced Preferences entries.
// {9C6D8A41-5E2B-4E91-9A1F-30B7C4E12001}
static const GUID guid_branch_rpc = {
    0x9c6d8a41, 0x5e2b, 0x4e91, {0x9a, 0x1f, 0x30, 0xb7, 0xc4, 0xe1, 0x20, 0x01}};
static const GUID guid_cfg_enabled = {
    0x9c6d8a41, 0x5e2b, 0x4e91, {0x9a, 0x1f, 0x30, 0xb7, 0xc4, 0xe1, 0x20, 0x02}};
static const GUID guid_cfg_app_id = {
    0x9c6d8a41, 0x5e2b, 0x4e91, {0x9a, 0x1f, 0x30, 0xb7, 0xc4, 0xe1, 0x20, 0x03}};
static const GUID guid_cfg_prefer_local = {
    0x9c6d8a41, 0x5e2b, 0x4e91, {0x9a, 0x1f, 0x30, 0xb7, 0xc4, 0xe1, 0x20, 0x04}};
static const GUID guid_cfg_upload_host = {
    0x9c6d8a41, 0x5e2b, 0x4e91, {0x9a, 0x1f, 0x30, 0xb7, 0xc4, 0xe1, 0x20, 0x05}};
static const GUID guid_cfg_litterbox_time = {
    0x9c6d8a41, 0x5e2b, 0x4e91, {0x9a, 0x1f, 0x30, 0xb7, 0xc4, 0xe1, 0x20, 0x06}};
static const GUID guid_cfg_online_fallback = {
    0x9c6d8a41, 0x5e2b, 0x4e91, {0x9a, 0x1f, 0x30, 0xb7, 0xc4, 0xe1, 0x20, 0x07}};
static const GUID guid_cfg_show_paused = {
    0x9c6d8a41, 0x5e2b, 0x4e91, {0x9a, 0x1f, 0x30, 0xb7, 0xc4, 0xe1, 0x20, 0x08}};
static const GUID guid_cfg_details_fmt = {
    0x9c6d8a41, 0x5e2b, 0x4e91, {0x9a, 0x1f, 0x30, 0xb7, 0xc4, 0xe1, 0x20, 0x09}};
static const GUID guid_cfg_state_fmt = {
    0x9c6d8a41, 0x5e2b, 0x4e91, {0x9a, 0x1f, 0x30, 0xb7, 0xc4, 0xe1, 0x20, 0x0a}};
static const GUID guid_cfg_large_text_fmt = {
    0x9c6d8a41, 0x5e2b, 0x4e91, {0x9a, 0x1f, 0x30, 0xb7, 0xc4, 0xe1, 0x20, 0x0b}};
static const GUID guid_cfg_fallback_image = {
    0x9c6d8a41, 0x5e2b, 0x4e91, {0x9a, 0x1f, 0x30, 0xb7, 0xc4, 0xe1, 0x20, 0x0c}};
static const GUID guid_cfg_imgbb_key = {
    0x9c6d8a41, 0x5e2b, 0x4e91, {0x9a, 0x1f, 0x30, 0xb7, 0xc4, 0xe1, 0x20, 0x0d}};

static advconfig_branch_factory g_branch_rpc("Discord Cover RPC", guid_branch_rpc,
                                             advconfig_branch::guid_branch_tools, 0.0);

static advconfig_checkbox_factory cfg_enabled("Enable Discord Rich Presence", guid_cfg_enabled,
                                              guid_branch_rpc, 1.0, true);
static advconfig_string_factory cfg_app_id("Discord Application ID", guid_cfg_app_id,
                                           guid_branch_rpc, 2.0, "");
static advconfig_checkbox_factory cfg_prefer_local("Upload embedded/local album cover first",
                                                   guid_cfg_prefer_local, guid_branch_rpc, 3.0,
                                                   true);
static advconfig_string_factory cfg_upload_host(
    "Primary upload host (uguu, litterbox, catbox, imgbb, tmpfiles)", guid_cfg_upload_host,
    guid_branch_rpc, 4.0, "uguu");
static advconfig_string_factory cfg_litterbox_time("Litterbox retention (1h, 12h, 24h, 72h)",
                                                   guid_cfg_litterbox_time, guid_branch_rpc, 5.0,
                                                   "24h");
static advconfig_string_factory cfg_imgbb_key("ImgBB API Key (optional, from api.imgbb.com)",
                                              guid_cfg_imgbb_key, guid_branch_rpc, 5.5, "");
static advconfig_checkbox_factory cfg_online_fallback(
    "Online cover fallback (iTunes / MusicBrainz)", guid_cfg_online_fallback, guid_branch_rpc, 6.0,
    true);
static advconfig_checkbox_factory cfg_show_paused("Show presence while paused",
                                                  guid_cfg_show_paused, guid_branch_rpc, 7.0, true);
static advconfig_string_factory cfg_details_fmt("Details format (Title)", guid_cfg_details_fmt,
                                                guid_branch_rpc, 8.0, "%title%");
static advconfig_string_factory cfg_state_fmt("State format (Artist)", guid_cfg_state_fmt,
                                              guid_branch_rpc, 9.0, "%artist%");
static advconfig_string_factory cfg_large_text_fmt("Large image tooltip format (Album)",
                                                   guid_cfg_large_text_fmt, guid_branch_rpc, 10.0,
                                                   "%album%");
static advconfig_string_factory cfg_fallback_image("Fallback image URL or Discord asset key",
                                                   guid_cfg_fallback_image, guid_branch_rpc, 11.0,
                                                   "foobar2000");

void log_console(const std::string& msg) {
    const std::string line = "[Discord Cover RPC] " + msg;
    console::print(line.c_str());
}

std::string get_adv_string(advconfig_string_factory& cfg) {
    pfc::string8 val;
    cfg.get(val);
    return std::string(val.c_str(), val.get_length());
}

int64_t unix_now() {
    using namespace std::chrono;
    return duration_cast<seconds>(system_clock::now().time_since_epoch()).count();
}

std::string format_track_pattern(metadb_handle_ptr track, const std::string& pattern) {
    if (!track.is_valid() || pattern.empty()) return {};
    titleformat_object::ptr script;
    titleformat_compiler::get()->compile_safe(script, pattern.c_str());
    if (!script.is_valid()) return {};
    pfc::string8 out;
    track->format_title(nullptr, out, script, nullptr);
    return std::string(out.c_str(), out.get_length());
}

std::vector<uint8_t> read_local_file_bytes(const std::filesystem::path& file_path,
                                           size_t max_bytes = 20 * 1024 * 1024) {
    std::error_code ec;
    const auto fsize = std::filesystem::file_size(file_path, ec);
    if (ec || fsize == 0 || fsize > max_bytes) return {};

    std::ifstream in(file_path, std::ios::binary);
    if (!in.is_open()) return {};
    std::vector<uint8_t> buf(static_cast<size_t>(fsize));
    in.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
    if (!in) return {};
    return buf;
}

std::vector<uint8_t> find_folder_cover_bytes(const char* track_path_utf8) {
    if (track_path_utf8 == nullptr) return {};
    std::string path_str(track_path_utf8);
    constexpr const char* kFilePrefix = "file://";
    if (path_str.rfind(kFilePrefix, 0) != 0) {
        return {};
    }
    path_str.erase(0, 7);

    std::error_code ec;
    const pfc::stringcvt::string_wide_from_utf8 wide_track(path_str.c_str());
    const std::filesystem::path track_fs(wide_track.get_ptr());
    const std::filesystem::path dir = track_fs.parent_path();
    if (dir.empty() || !std::filesystem::exists(dir, ec)) return {};

    // First check standard cover filenames in priority order.
    static constexpr const char* kPreferredNames[] = {
        "cover.jpg",  "cover.jpeg",  "cover.png",  "cover.webp",
        "folder.jpg", "folder.jpeg", "folder.png", "folder.webp",
        "front.jpg",  "front.jpeg",  "front.png",  "album.jpg",
        "album.png",  "art.jpg",     "art.png",
    };

    for (const char* name : kPreferredNames) {
        const auto candidate = dir / name;
        if (std::filesystem::is_regular_file(candidate, ec)) {
            auto bytes = read_local_file_bytes(candidate);
            if (!bytes.empty()) return bytes;
        }
    }

    // Fallback: pick the first image file in the album folder.
    for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
        if (ec || !entry.is_regular_file(ec)) continue;
        std::string ext = fdrpc::normalize_key(entry.path().extension().string());
        if (ext == ".jpg" || ext == ".jpeg" || ext == ".png" || ext == ".webp") {
            auto bytes = read_local_file_bytes(entry.path());
            if (!bytes.empty()) return bytes;
        }
    }
    return {};
}

// Must be called on foobar2000's main thread so album_art_manager_v2::open works reliably across
// all decoders and foobar2000 v2 builds.
std::vector<uint8_t> extract_local_cover_bytes_main_thread(metadb_handle_ptr track) {
    if (!track.is_valid()) return {};

    try {
        auto mgr = album_art_manager_v2::get();
        if (mgr.is_valid()) {
            const GUID art_types[] = {
                album_art_ids::cover_front,
                album_art_ids::disc,
                album_art_ids::cover_back,
                album_art_ids::artist,
            };

            pfc::list_single_ref_t<metadb_handle_ptr> handles(track);
            pfc::list_t<GUID> ids;
            for (const GUID& id : art_types) {
                ids.add_item(id);
            }

            auto extractor = mgr->open(handles, ids, fb2k::noAbort);
            if (extractor.is_valid()) {
                for (const GUID& id : art_types) {
                    try {
                        album_art_data_ptr art = extractor->query(id, fb2k::noAbort);
                        if (art.is_valid() && art->get_size() > 0) {
                            const auto* ptr = static_cast<const uint8_t*>(art->get_ptr());
                            return std::vector<uint8_t>(ptr, ptr + art->get_size());
                        }
                    } catch (const exception_album_art_not_found&) {
                        continue;
                    }
                }
            }
        }
    } catch (const exception_album_art_not_found&) {
        // Fall through to direct folder scan.
    } catch (const std::exception& e) {
        log_console(std::string("album_art_manager_v2 error: ") + e.what());
    } catch (...) {
        log_console("album_art_manager_v2 unknown error");
    }

    // Direct folder fallback (e.g. cover.jpg / folder.jpg / *.png alongside the track).
    return find_folder_cover_bytes(track->get_path());
}

std::string get_cache_file_path() {
    const char* profile = core_api::get_profile_path();
    if (profile == nullptr) return {};
    std::string path(profile);
    constexpr const char* kFilePrefix = "file://";
    if (path.rfind(kFilePrefix, 0) == 0) {
        path.erase(0, 7);
    }
    if (!path.empty() && path.back() != '\\' && path.back() != '/') {
        path.push_back('\\');
    }
    path += "foo_discord_cover_rpc_cache.tsv";
    return path;
}

struct PlaybackSnapshot {
    uint64_t generation = 0;
    bool playing = false;
    bool paused = false;
    std::string track_key;
    std::string details;
    std::string state;
    std::string large_text;
    std::string artist;
    std::string album;
    std::string title;
    std::vector<uint8_t> local_cover_bytes;
    bool has_cover_attempt = false;
    double elapsed_sec = 0.0;
    double duration_sec = 0.0;
    int64_t captured_at_unix = 0;
};

struct RuntimeSettings {
    bool enabled = true;
    std::string app_id;
    bool show_paused = true;
    fdrpc::CoverResolverConfig cover_cfg;
};

RuntimeSettings read_settings() {
    RuntimeSettings s;
    s.enabled = cfg_enabled.get();
    s.app_id = get_adv_string(cfg_app_id);
    s.show_paused = cfg_show_paused.get();
    s.cover_cfg.prefer_local_upload = cfg_prefer_local.get();
    s.cover_cfg.enable_online_fallback = cfg_online_fallback.get();

    const std::string host = fdrpc::normalize_key(get_adv_string(cfg_upload_host));
    if (host == "catbox") {
        s.cover_cfg.upload_host = fdrpc::UploadHost::Catbox;
    } else if (host == "tmpfiles") {
        s.cover_cfg.upload_host = fdrpc::UploadHost::Tmpfiles;
    } else if (host == "imgbb") {
        s.cover_cfg.upload_host = fdrpc::UploadHost::Imgbb;
    } else if (host == "litterbox") {
        s.cover_cfg.upload_host = fdrpc::UploadHost::Litterbox;
    } else {
        s.cover_cfg.upload_host = fdrpc::UploadHost::Uguu;
    }

    s.cover_cfg.imgbb_api_key = get_adv_string(cfg_imgbb_key);
    s.cover_cfg.litterbox_time = fdrpc::normalize_key(get_adv_string(cfg_litterbox_time));
    s.cover_cfg.fallback_image = get_adv_string(cfg_fallback_image);
    s.cover_cfg.logger = [](const std::string& msg) { log_console(msg); };
    return s;
}

class RpcWorker {
public:
    void start() {
        std::lock_guard<std::mutex> lock(mutex_);
        if (running_) return;
        running_ = true;
        cache_.set_persistence_path(get_cache_file_path());
        cache_.load(unix_now());
        worker_ = std::thread([this]() { run(); });
    }

    void stop() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (!running_) return;
            running_ = false;
            pending_snapshot_.reset();
            has_update_ = true;
        }
        cv_.notify_all();
        if (worker_.joinable()) {
            worker_.join();
        }
        cache_.save(unix_now());
    }

    void submit(PlaybackSnapshot snapshot) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (!running_) return;
            snapshot.generation = ++generation_;
            pending_snapshot_ = std::move(snapshot);
            has_update_ = true;
        }
        cv_.notify_one();
    }

    void clear() {
        PlaybackSnapshot stopped;
        stopped.playing = false;
        stopped.paused = false;
        submit(std::move(stopped));
    }

private:
    void run() {
        fdrpc::WinHttpClient http;
        fdrpc::CoverResolver resolver(http, cache_);
        fdrpc::DiscordIpcClient ipc;

        std::string last_resolved_track_key;
        std::string last_resolved_cover;
        bool logged_missing_app_id = false;
        std::optional<PlaybackSnapshot> active_snapshot;

        while (true) {
            std::optional<PlaybackSnapshot> next_snapshot;
            bool should_retry_reconnect = false;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                if (!has_update_) {
                    if (active_snapshot.has_value() && active_snapshot->playing &&
                        !ipc.is_connected()) {
                        cv_.wait_for(lock, std::chrono::seconds(10),
                                     [this]() { return !running_ || has_update_; });
                        if (!has_update_ && running_) {
                            should_retry_reconnect = true;
                        }
                    } else {
                        cv_.wait(lock, [this]() { return !running_ || has_update_; });
                    }
                }
                if (!running_) break;
                if (has_update_) {
                    next_snapshot = std::move(pending_snapshot_);
                    pending_snapshot_.reset();
                    has_update_ = false;
                }
            }

            if (next_snapshot.has_value()) {
                active_snapshot = std::move(next_snapshot);
            } else if (!should_retry_reconnect) {
                continue;
            }

            const RuntimeSettings settings = read_settings();
            if (!settings.enabled || settings.app_id.empty()) {
                if (settings.enabled && settings.app_id.empty() && !logged_missing_app_id) {
                    log_console(
                        "Discord Application ID is not set. Open Preferences -> Advanced -> "
                        "Tools -> Discord Cover RPC to set it.");
                    logged_missing_app_id = true;
                }
                if (ipc.is_connected()) {
                    ipc.clear_activity();
                    ipc.disconnect();
                }
                continue;
            }
            logged_missing_app_id = false;

            if (!active_snapshot.has_value() || !active_snapshot->playing ||
                (active_snapshot->paused && !settings.show_paused)) {
                if (ipc.is_connected()) {
                    ipc.clear_activity();
                }
                continue;
            }

            // Resolve album cover only when the track changes (seek/pause reuses resolved URL).
            std::string cover_image = last_resolved_cover;
            if (active_snapshot->track_key != last_resolved_track_key || cover_image.empty()) {
                fdrpc::TrackCoverInput cover_input;
                cover_input.artist = active_snapshot->artist;
                cover_input.album = active_snapshot->album;
                cover_input.title = active_snapshot->title;
                cover_input.embedded_cover = std::move(active_snapshot->local_cover_bytes);

                log_console("Resolving cover for '" + cover_input.artist + " - " +
                            cover_input.album + "' (local cover bytes: " +
                            std::to_string(cover_input.embedded_cover.size()) + ")");

                const auto res = resolver.resolve(cover_input, settings.cover_cfg, unix_now());
                cover_image = res.image_url_or_key;
                last_resolved_track_key = active_snapshot->track_key;
                last_resolved_cover = cover_image;

                log_console("Resolved cover [" + res.source + "]: " + cover_image);

                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    if (has_update_ || !running_) {
                        continue;
                    }
                }
            }

            if (!ipc.connect(settings.app_id)) {
                continue;
            }

            fdrpc::PresenceActivity activity;
            activity.activity_type = 2;  // Listening
            activity.details =
                active_snapshot->details.empty() ? active_snapshot->title : active_snapshot->details;
            activity.state =
                active_snapshot->state.empty() ? active_snapshot->artist : active_snapshot->state;
            activity.large_image = cover_image;
            activity.large_text = active_snapshot->large_text.empty()
                                      ? active_snapshot->album
                                      : active_snapshot->large_text;
            activity.small_text = active_snapshot->paused ? "Paused" : "Playing";

            if (!active_snapshot->paused) {
                const int64_t start_ts = active_snapshot->captured_at_unix -
                                         static_cast<int64_t>(std::llround(active_snapshot->elapsed_sec));
                activity.start_timestamp = start_ts;
                if (active_snapshot->duration_sec > 0.5) {
                    activity.end_timestamp =
                        start_ts + static_cast<int64_t>(std::llround(active_snapshot->duration_sec));
                }
            }

            ipc.set_activity(activity);
        }

        if (ipc.is_connected()) {
            ipc.clear_activity();
            ipc.disconnect();
        }
    }

    std::mutex mutex_;
    std::condition_variable cv_;
    bool running_ = false;
    bool has_update_ = false;
    uint64_t generation_ = 0;
    std::optional<PlaybackSnapshot> pending_snapshot_;
    fdrpc::CoverCache cache_;
    std::thread worker_;
};

RpcWorker g_worker;

PlaybackSnapshot build_snapshot_from_track(metadb_handle_ptr track, bool paused, double elapsed_sec,
                                           bool extract_cover) {
    PlaybackSnapshot snap;
    snap.playing = track.is_valid();
    snap.paused = paused;
    snap.captured_at_unix = unix_now();
    snap.elapsed_sec = elapsed_sec;

    if (!track.is_valid()) return snap;

    snap.duration_sec = track->get_length();
    snap.track_key =
        std::string(track->get_path()) + "#" + std::to_string(track->get_subsong_index());

    snap.artist = format_track_pattern(track, "%artist%");
    snap.album = format_track_pattern(track, "%album%");
    snap.title = format_track_pattern(track, "%title%");

    snap.details = format_track_pattern(track, get_adv_string(cfg_details_fmt));
    snap.state = format_track_pattern(track, get_adv_string(cfg_state_fmt));
    snap.large_text = format_track_pattern(track, get_adv_string(cfg_large_text_fmt));

    if (extract_cover && cfg_prefer_local.get()) {
        snap.has_cover_attempt = true;
        snap.local_cover_bytes = extract_local_cover_bytes_main_thread(track);
    }
    return snap;
}

class DiscordRpcInitQuit : public initquit {
public:
    void on_init() override { g_worker.start(); }
    void on_quit() override { g_worker.stop(); }
};

static initquit_factory_t<DiscordRpcInitQuit> g_initquit_factory;

class DiscordRpcPlayCallback : public play_callback_static {
public:
    unsigned get_flags() override {
        return flag_on_playback_new_track | flag_on_playback_stop | flag_on_playback_pause |
               flag_on_playback_seek | flag_on_playback_dynamic_info_track;
    }

    void on_playback_starting(play_control::t_track_command, bool) override {}

    void on_playback_new_track(metadb_handle_ptr p_track) override {
        auto pc = playback_control::get();
        const bool paused = pc.is_valid() ? pc->is_paused() : false;
        const double elapsed = pc.is_valid() ? pc->playback_get_position() : 0.0;
        g_worker.submit(build_snapshot_from_track(p_track, paused, elapsed, true));
    }

    void on_playback_stop(play_control::t_stop_reason) override { g_worker.clear(); }

    void on_playback_seek(double p_time) override {
        auto pc = playback_control::get();
        if (!pc.is_valid()) return;
        metadb_handle_ptr track;
        if (pc->get_now_playing(track)) {
            g_worker.submit(build_snapshot_from_track(track, pc->is_paused(), p_time, false));
        }
    }

    void on_playback_pause(bool p_state) override {
        auto pc = playback_control::get();
        if (!pc.is_valid()) return;
        metadb_handle_ptr track;
        if (pc->get_now_playing(track)) {
            g_worker.submit(
                build_snapshot_from_track(track, p_state, pc->playback_get_position(), false));
        }
    }

    void on_playback_edited(metadb_handle_ptr) override {}
    void on_playback_dynamic_info(const file_info&) override {}

    void on_playback_dynamic_info_track(const file_info&) override {
        auto pc = playback_control::get();
        if (!pc.is_valid()) return;
        metadb_handle_ptr track;
        if (pc->get_now_playing(track)) {
            g_worker.submit(
                build_snapshot_from_track(track, pc->is_paused(), pc->playback_get_position(), true));
        }
    }

    void on_playback_time(double) override {}
    void on_volume_change(float) override {}
};

static play_callback_static_factory_t<DiscordRpcPlayCallback> g_play_callback_factory;

}  // namespace

#endif  // _WIN32
