#pragma once

#include "core/cover_cache.h"
#include "core/http_client.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace fdrpc {

enum class UploadHost {
    Litterbox,  // Temporary host (litterbox.catbox.moe), auto-expires
    Catbox,     // Permanent host (catbox.moe)
    Uguu,       // Temporary host (uguu.se), ~3h direct image URL
    Imgbb,      // Image CDN (i.ibb.co via api.imgbb.com, requires free API key)
    Tmpfiles,   // Last-resort temporary host (tmpfiles.org)
};

struct CoverResolverConfig {
    bool prefer_local_upload = true;
    bool enable_online_fallback = true;
    UploadHost upload_host = UploadHost::Litterbox;
    // Litterbox retention: "1h", "12h", "24h", "72h"
    std::string litterbox_time = "24h";
    std::string imgbb_api_key;
    std::string fallback_image = "foobar2000";
    size_t max_upload_bytes = 20 * 1024 * 1024;  // 20 MB safety cap
    std::function<void(const std::string&)> logger;
};

struct TrackCoverInput {
    std::string artist;
    std::string album;
    std::string title;
    std::vector<uint8_t> embedded_cover;
};

struct CoverResolutionResult {
    std::string image_url_or_key;
    std::string source;  // "cache_local", "upload_litterbox", "upload_catbox",
                         // "upload_tmpfiles", "upload_uguu", "cache_online",
                         // "itunes", "musicbrainz", "fallback"
};

class CoverResolver {
public:
    CoverResolver(IHttpClient& http, CoverCache& cache);

    CoverResolutionResult resolve(const TrackCoverInput& input, const CoverResolverConfig& config,
                                  int64_t now_unix);

    // Helper exposed for testing: converts iTunes 100x100bb artwork URL to 600x600bb.
    static std::string upgrade_itunes_artwork_url(const std::string& url);

    // Helper exposed for testing: converts tmpfiles.org page URL to direct /dl/ URL.
    static std::string to_tmpfiles_direct_url(const std::string& url);

    // Helper exposed for testing: returns TTL in seconds for Litterbox retention string.
    static int64_t litterbox_ttl_seconds(const std::string& time_str);

private:
    struct UploadOutcome {
        std::string url;
        std::string source_tag;
        int64_t ttl_seconds = 0;
    };

    UploadOutcome upload_local_cover_with_fallback(const std::vector<uint8_t>& bytes,
                                                   const CoverResolverConfig& config);
    UploadOutcome upload_to_host(UploadHost host, const std::vector<uint8_t>& bytes,
                                 const CoverResolverConfig& config);

    std::string lookup_itunes(const std::string& artist, const std::string& album,
                              const std::string& title);

    std::string lookup_musicbrainz(const std::string& artist, const std::string& album);

    static void log_msg(const CoverResolverConfig& config, const std::string& msg);
    static std::string trim_whitespace(std::string_view sv);
    static bool is_valid_https_url(std::string_view url);

    IHttpClient& http_;
    CoverCache& cache_;
};

}  // namespace fdrpc
