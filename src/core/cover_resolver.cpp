#include "core/cover_resolver.h"

#include "core/json_util.h"
#include "core/multipart.h"

#include <cctype>
#include <vector>

namespace fdrpc {

namespace {
constexpr int64_t kOnlineHitTtlSeconds = 30LL * 24 * 3600;   // 30 days
constexpr int64_t kOnlineMissTtlSeconds = 10LL * 60;         // 10 minutes
constexpr int64_t kCatboxTtlSeconds = 30LL * 24 * 3600;      // 30 days
constexpr int64_t kTmpfilesTtlSeconds = 50LL * 60;           // 50 minutes (1h host TTL)
constexpr int64_t kUguuTtlSeconds = 2LL * 3600 + 30 * 60;    // 2.5 hours (3h host TTL)
const char* kUserAgent = "foo_discord_cover_rpc/1.1.0 (https://github.com/Enqinn/foo_discord_cover_rpc)";
}  // namespace

CoverResolver::CoverResolver(IHttpClient& http, CoverCache& cache) : http_(http), cache_(cache) {}

void CoverResolver::log_msg(const CoverResolverConfig& config, const std::string& msg) {
    if (config.logger) {
        config.logger(msg);
    }
}

std::string CoverResolver::trim_whitespace(std::string_view sv) {
    size_t start = 0;
    while (start < sv.size() && std::isspace(static_cast<unsigned char>(sv[start]))) {
        ++start;
    }
    size_t end = sv.size();
    while (end > start && std::isspace(static_cast<unsigned char>(sv[end - 1]))) {
        --end;
    }
    return std::string(sv.substr(start, end - start));
}

bool CoverResolver::is_valid_https_url(std::string_view url) {
    return url.rfind("https://", 0) == 0 && url.size() > 10;
}

std::string CoverResolver::upgrade_itunes_artwork_url(const std::string& url) {
    std::string out = url;
    const std::string target = "100x100bb";
    size_t pos = out.rfind(target);
    if (pos != std::string::npos) {
        out.replace(pos, target.size(), "600x600bb");
    }
    return out;
}

std::string CoverResolver::to_tmpfiles_direct_url(const std::string& url) {
    std::string out = url;
    // Upgrade http:// to https:// if returned as http.
    if (out.rfind("http://tmpfiles.org/", 0) == 0) {
        out.replace(0, 7, "https://");
    }
    const std::string prefix = "https://tmpfiles.org/";
    if (out.rfind(prefix, 0) == 0 && out.rfind("https://tmpfiles.org/dl/", 0) != 0) {
        out.insert(prefix.size(), "dl/");
    }
    return out;
}

int64_t CoverResolver::litterbox_ttl_seconds(const std::string& time_str) {
    if (time_str == "1h") return 55LL * 60;
    if (time_str == "12h") return 11LL * 3600 + 30 * 60;
    if (time_str == "72h") return 71LL * 3600;
    return 23LL * 3600;
}

CoverResolver::UploadOutcome CoverResolver::upload_to_host(UploadHost host,
                                                           const std::vector<uint8_t>& bytes,
                                                           const CoverResolverConfig& config) {
    UploadOutcome outcome;
    const ImageFormat fmt = detect_image_format(bytes.data(), bytes.size());
    const std::string filename = "cover." + fmt.extension;
    const std::map<std::string, std::string> headers = {
        {"User-Agent", kUserAgent},
    };

    MultipartFormBuilder form;
    std::string endpoint;

    if (host == UploadHost::Litterbox) {
        endpoint = "https://litterbox.catbox.moe/resources/internals/api.php";
        form.add_field("reqtype", "fileupload");
        std::string retention = config.litterbox_time;
        if (retention != "1h" && retention != "12h" && retention != "24h" && retention != "72h") {
            retention = "24h";
        }
        form.add_field("time", retention);
        form.add_file("fileToUpload", filename, fmt.mime_type, bytes.data(), bytes.size());

        const HttpResponse resp =
            http_.post(endpoint, form.content_type_header(), form.finalize(), headers, 15000);
        std::string url = trim_whitespace(resp.body);
        if (resp.ok() && is_valid_https_url(url)) {
            outcome.url = std::move(url);
            outcome.source_tag = "upload_litterbox";
            outcome.ttl_seconds = litterbox_ttl_seconds(retention);
            return outcome;
        }
        log_msg(config, "Litterbox upload failed (HTTP " + std::to_string(resp.status_code) +
                            (resp.error.empty() ? "" : ", " + resp.error) + ")");
        return outcome;
    }

    if (host == UploadHost::Catbox) {
        endpoint = "https://catbox.moe/user/api.php";
        form.add_field("reqtype", "fileupload");
        form.add_file("fileToUpload", filename, fmt.mime_type, bytes.data(), bytes.size());

        const HttpResponse resp =
            http_.post(endpoint, form.content_type_header(), form.finalize(), headers, 15000);
        std::string url = trim_whitespace(resp.body);
        if (resp.ok() && is_valid_https_url(url)) {
            outcome.url = std::move(url);
            outcome.source_tag = "upload_catbox";
            outcome.ttl_seconds = kCatboxTtlSeconds;
            return outcome;
        }
        log_msg(config, "Catbox upload failed (HTTP " + std::to_string(resp.status_code) +
                            (resp.error.empty() ? "" : ", " + resp.error) + ")");
        return outcome;
    }

    if (host == UploadHost::Tmpfiles) {
        endpoint = "https://tmpfiles.org/api/v1/upload";
        form.add_file("file", filename, fmt.mime_type, bytes.data(), bytes.size());

        const HttpResponse resp =
            http_.post(endpoint, form.content_type_header(), form.finalize(), headers, 15000);
        if (resp.ok()) {
            auto raw_url = json_extract_string(resp.body, "url");
            if (raw_url.has_value()) {
                std::string direct = to_tmpfiles_direct_url(*raw_url);
                if (is_valid_https_url(direct)) {
                    outcome.url = std::move(direct);
                    outcome.source_tag = "upload_tmpfiles";
                    outcome.ttl_seconds = kTmpfilesTtlSeconds;
                    return outcome;
                }
            }
        }
        log_msg(config, "tmpfiles.org upload failed (HTTP " + std::to_string(resp.status_code) +
                            (resp.error.empty() ? "" : ", " + resp.error) + ")");
        return outcome;
    }

    if (host == UploadHost::Imgbb) {
        if (config.imgbb_api_key.empty()) {
            return outcome;
        }
        endpoint = "https://api.imgbb.com/1/upload?expiration=86400&key=" +
                   url_encode(config.imgbb_api_key);
        form.add_file("image", filename, fmt.mime_type, bytes.data(), bytes.size());

        const HttpResponse resp =
            http_.post(endpoint, form.content_type_header(), form.finalize(), headers, 15000);
        if (resp.ok()) {
            // ImgBB returns direct image URL in data.url (e.g. https://i.ibb.co/.../cover.jpg)
            auto direct_url = json_extract_string(resp.body, "display_url");
            if (!direct_url.has_value()) {
                direct_url = json_extract_string(resp.body, "url");
            }
            if (direct_url.has_value() && is_valid_https_url(*direct_url)) {
                outcome.url = std::move(*direct_url);
                outcome.source_tag = "upload_imgbb";
                outcome.ttl_seconds = 23LL * 3600;
                return outcome;
            }
        }
        log_msg(config, "ImgBB upload failed (HTTP " + std::to_string(resp.status_code) +
                            (resp.error.empty() ? "" : ", " + resp.error) + ")");
        return outcome;
    }

    if (host == UploadHost::Uguu) {
        endpoint = "https://uguu.se/upload";
        form.add_file("files[]", filename, fmt.mime_type, bytes.data(), bytes.size());

        const HttpResponse resp =
            http_.post(endpoint, form.content_type_header(), form.finalize(), headers, 15000);
        if (resp.ok()) {
            auto raw_url = json_extract_string(resp.body, "url");
            if (raw_url.has_value() && is_valid_https_url(*raw_url)) {
                outcome.url = std::move(*raw_url);
                outcome.source_tag = "upload_uguu";
                outcome.ttl_seconds = kUguuTtlSeconds;
                return outcome;
            }
        }
        log_msg(config, "uguu.se upload failed (HTTP " + std::to_string(resp.status_code) +
                            (resp.error.empty() ? "" : ", " + resp.error) + ")");
        return outcome;
    }

    return outcome;
}

CoverResolver::UploadOutcome CoverResolver::upload_local_cover_with_fallback(
    const std::vector<uint8_t>& bytes, const CoverResolverConfig& config) {
    if (bytes.empty() || bytes.size() > config.max_upload_bytes) {
        return {};
    }

    // Build ordered fallback chain starting with the user's preferred host.
    // Prefer Discord-proxy-friendly direct image hosts before tmpfiles.org.
    std::vector<UploadHost> chain;
    if (!config.imgbb_api_key.empty() && config.upload_host == UploadHost::Imgbb) {
        chain.push_back(UploadHost::Imgbb);
    } else {
        chain.push_back(config.upload_host);
        if (!config.imgbb_api_key.empty()) {
            chain.push_back(UploadHost::Imgbb);
        }
    }
    for (UploadHost candidate :
         {UploadHost::Litterbox, UploadHost::Uguu, UploadHost::Catbox, UploadHost::Tmpfiles}) {
        bool exists = false;
        for (UploadHost h : chain) {
            if (h == candidate) {
                exists = true;
                break;
            }
        }
        if (!exists) {
            chain.push_back(candidate);
        }
    }

    for (UploadHost host : chain) {
        UploadOutcome res = upload_to_host(host, bytes, config);
        if (!res.url.empty()) {
            return res;
        }
    }
    return {};
}

std::string CoverResolver::lookup_itunes(const std::string& artist, const std::string& album,
                                         const std::string& title) {
    std::string query;
    if (!artist.empty() && !album.empty()) {
        query = artist + " " + album;
    } else if (!artist.empty() && !title.empty()) {
        query = artist + " " + title;
    } else if (!album.empty()) {
        query = album;
    } else {
        return {};
    }

    const std::string entity = album.empty() ? "song" : "album";
    const std::string url = "https://itunes.apple.com/search?term=" + url_encode(query) +
                            "&entity=" + entity + "&limit=5";
    const std::map<std::string, std::string> headers = {
        {"User-Agent", kUserAgent},
        {"Accept", "application/json"},
    };
    const HttpResponse resp = http_.get(url, headers, 8000);
    if (!resp.ok() || resp.body.empty()) {
        return {};
    }

    const auto artwork_urls = json_extract_all_strings(resp.body, "artworkUrl100");
    for (const auto& art : artwork_urls) {
        if (is_valid_https_url(art)) {
            return upgrade_itunes_artwork_url(art);
        }
    }
    return {};
}

std::string CoverResolver::lookup_musicbrainz(const std::string& artist, const std::string& album) {
    if (artist.empty() || album.empty()) {
        return {};
    }

    const std::string lucene_query =
        "artist:\"" + artist + "\" AND releasegroup:\"" + album + "\"";
    const std::string url = "https://musicbrainz.org/ws/2/release-group/?query=" +
                            url_encode(lucene_query) + "&fmt=json&limit=3";
    const std::map<std::string, std::string> headers = {
        {"User-Agent", kUserAgent},
        {"Accept", "application/json"},
    };
    const HttpResponse resp = http_.get(url, headers, 8000);
    if (!resp.ok() || resp.body.empty()) {
        return {};
    }

    size_t rg_pos = resp.body.find("\"release-groups\"");
    if (rg_pos == std::string::npos) {
        return {};
    }
    auto mbid = json_extract_string(resp.body, "id", rg_pos);
    if (!mbid.has_value() || mbid->size() < 32) {
        return {};
    }

    const std::string caa_url = "https://coverartarchive.org/release-group/" + *mbid + "/front-500";
    const HttpResponse head_resp = http_.head(caa_url, {{"User-Agent", kUserAgent}}, 6000);
    if (head_resp.status_code >= 200 && head_resp.status_code < 400) {
        if (is_valid_https_url(head_resp.final_url)) {
            return head_resp.final_url;
        }
        return caa_url;
    }
    return {};
}

CoverResolutionResult CoverResolver::resolve(const TrackCoverInput& input,
                                             const CoverResolverConfig& config, int64_t now_unix) {
    // 1. Hybrid Step 1: Local/embedded album art from foobar2000 (with multi-host upload fallback).
    if (config.prefer_local_upload && !input.embedded_cover.empty()) {
        std::string host_prefix = "litterbox:";
        switch (config.upload_host) {
            case UploadHost::Catbox: host_prefix = "catbox:"; break;
            case UploadHost::Uguu: host_prefix = "uguu:"; break;
            case UploadHost::Imgbb: host_prefix = "imgbb:"; break;
            case UploadHost::Tmpfiles: host_prefix = "tmpfiles:"; break;
            case UploadHost::Litterbox:
            default: host_prefix = "litterbox:"; break;
        }
        const std::string hash_key =
            "img:" + host_prefix + fnv1a_hex(input.embedded_cover.data(), input.embedded_cover.size());

        if (auto cached = cache_.get(hash_key, now_unix); cached.has_value() && !cached->empty()) {
            return {*cached, "cache_local"};
        }

        UploadOutcome uploaded = upload_local_cover_with_fallback(input.embedded_cover, config);
        if (!uploaded.url.empty()) {
            cache_.put(hash_key, uploaded.url, now_unix, uploaded.ttl_seconds);
            cache_.save(now_unix);
            return {std::move(uploaded.url), std::move(uploaded.source_tag)};
        }
    }

    // 2. Hybrid Step 2: Online metadata lookup (iTunes -> MusicBrainz Cover Art Archive).
    if (config.enable_online_fallback &&
        (!input.artist.empty() || !input.album.empty() || !input.title.empty())) {
        const std::string norm_artist = normalize_key(input.artist);
        const std::string norm_album = normalize_key(input.album);
        const std::string meta_key =
            "meta:" + norm_artist + "|" +
            (norm_album.empty() ? normalize_key(input.title) : norm_album);

        if (auto cached = cache_.get(meta_key, now_unix); cached.has_value()) {
            if (!cached->empty()) {
                return {*cached, "cache_online"};
            }
            return {config.fallback_image, "fallback"};
        }

        std::string online_url = lookup_itunes(input.artist, input.album, input.title);
        if (!online_url.empty()) {
            cache_.put(meta_key, online_url, now_unix, kOnlineHitTtlSeconds);
            cache_.save(now_unix);
            return {std::move(online_url), "itunes"};
        }

        online_url = lookup_musicbrainz(input.artist, input.album);
        if (!online_url.empty()) {
            cache_.put(meta_key, online_url, now_unix, kOnlineHitTtlSeconds);
            cache_.save(now_unix);
            return {std::move(online_url), "musicbrainz"};
        }

        cache_.put(meta_key, "", now_unix, kOnlineMissTtlSeconds);
        cache_.save(now_unix);
    }

    // 3. Fallback asset key / URL.
    return {config.fallback_image, "fallback"};
}

}  // namespace fdrpc
