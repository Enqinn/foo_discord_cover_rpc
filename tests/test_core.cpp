#include "core/cover_cache.h"
#include "core/cover_resolver.h"
#include "core/discord_protocol.h"
#include "core/http_client.h"
#include "core/json_util.h"
#include "core/multipart.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

#define EXPECT_TRUE(cond)                                                                         \
    do {                                                                                          \
        if (!(cond)) {                                                                            \
            std::cerr << "[FAIL] " << __FILE__ << ":" << __LINE__ << " expected true: " #cond     \
                      << "\n";                                                                    \
            ++g_failures;                                                                         \
        }                                                                                         \
    } while (0)

#define EXPECT_EQ(a, b)                                                                           \
    do {                                                                                          \
        const auto _va = (a);                                                                     \
        const auto _vb = (b);                                                                     \
        if (_va != _vb) {                                                                         \
            std::cerr << "[FAIL] " << __FILE__ << ":" << __LINE__ << " expected [" << _va         \
                      << "] == [" << _vb << "]\n";                                                \
            ++g_failures;                                                                         \
        }                                                                                         \
    } while (0)

class MockHttpClient : public fdrpc::IHttpClient {
public:
    struct RecordedCall {
        std::string method;
        std::string url;
        std::string content_type;
        size_t body_size = 0;
    };

    std::vector<RecordedCall> calls;
    std::map<std::string, fdrpc::HttpResponse> get_responses;
    std::map<std::string, fdrpc::HttpResponse> head_responses;
    std::map<std::string, fdrpc::HttpResponse> post_responses;

    fdrpc::HttpResponse get(const std::string& url, const std::map<std::string, std::string>&,
                            int) override {
        calls.push_back({"GET", url, "", 0});
        for (const auto& [prefix, resp] : get_responses) {
            if (url.rfind(prefix, 0) == 0) return resp;
        }
        return {404, "", url, "not mocked"};
    }

    fdrpc::HttpResponse head(const std::string& url, const std::map<std::string, std::string>&,
                             int) override {
        calls.push_back({"HEAD", url, "", 0});
        for (const auto& [prefix, resp] : head_responses) {
            if (url.rfind(prefix, 0) == 0) return resp;
        }
        return {404, "", url, "not mocked"};
    }

    fdrpc::HttpResponse post(const std::string& url, const std::string& content_type,
                             const std::vector<uint8_t>& body,
                             const std::map<std::string, std::string>&, int) override {
        calls.push_back({"POST", url, content_type, body.size()});
        for (const auto& [prefix, resp] : post_responses) {
            if (url.rfind(prefix, 0) == 0) return resp;
        }
        return {500, "", url, "not mocked"};
    }
};

void test_json_and_encoding() {
    EXPECT_EQ(fdrpc::json_quote("hello \"world\"\nline2"), "\"hello \\\"world\\\"\\nline2\"");
    EXPECT_EQ(fdrpc::url_encode("Daft Punk & Friends"), "Daft%20Punk%20%26%20Friends");
    EXPECT_EQ(fdrpc::normalize_key("  Pink   Floyd \t "), "pink floyd");

    const std::string sample =
        R"({"resultCount":1,"results":[{"artworkUrl100":"https:\/\/is1-ssl.mzstatic.com\/image\/100x100bb.jpg"}]})";
    auto art = fdrpc::json_extract_string(sample, "artworkUrl100");
    EXPECT_TRUE(art.has_value());
    EXPECT_EQ(*art, "https://is1-ssl.mzstatic.com/image/100x100bb.jpg");

    const uint8_t png_magic[] = {0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A};
    auto fmt = fdrpc::detect_image_format(png_magic, sizeof(png_magic));
    EXPECT_EQ(fmt.mime_type, "image/png");
    EXPECT_EQ(fmt.extension, "png");
}

void test_discord_ipc_protocol() {
    const std::string hs = fdrpc::build_handshake_payload("123456789012345678");
    EXPECT_EQ(hs, R"({"v":1,"client_id":"123456789012345678"})");

    auto frame = fdrpc::encode_ipc_frame(fdrpc::DiscordOpcode::Handshake, hs);
    auto decoded = fdrpc::decode_ipc_frame(frame.data(), frame.size());
    EXPECT_TRUE(decoded.has_value());
    EXPECT_EQ(static_cast<uint32_t>(decoded->opcode), 0U);
    EXPECT_EQ(decoded->payload, hs);

    fdrpc::PresenceActivity act;
    act.activity_type = 2;
    act.details = "Şarkı Adı";
    act.state = "Sanatçı";
    act.large_image = "https://litter.catbox.moe/abc123.jpg";
    act.large_text = "Albüm";
    act.start_timestamp = 1700000000;
    act.end_timestamp = 1700000240;

    const std::string payload = fdrpc::build_set_activity_payload(4242, act, "n-1");
    EXPECT_TRUE(payload.find(R"("type":2)") != std::string::npos);
    EXPECT_TRUE(payload.find(R"("large_image":"https://litter.catbox.moe/abc123.jpg")") !=
                std::string::npos);
    EXPECT_TRUE(payload.find(R"("start":1700000000,"end":1700000240)") != std::string::npos);

    // UTF-8 safe truncation should not split multi-byte Turkish characters.
    const std::string trunc = fdrpc::truncate_utf8("ŞĞÜİÖÇ", 3);
    EXPECT_EQ(trunc, "Ş");
}

void test_multipart_builder() {
    fdrpc::MultipartFormBuilder form("TESTBOUNDARY");
    form.add_field("reqtype", "fileupload");
    form.add_field("time", "24h");
    const uint8_t img[] = {0xFF, 0xD8, 0xFF, 0xE0};
    form.add_file("fileToUpload", "cover.jpg", "image/jpeg", img, sizeof(img));

    EXPECT_EQ(form.content_type_header(), "multipart/form-data; boundary=TESTBOUNDARY");
    const auto body = form.finalize();
    const std::string body_str(body.begin(), body.end());
    EXPECT_TRUE(body_str.find("name=\"reqtype\"\r\n\r\nfileupload") != std::string::npos);
    EXPECT_TRUE(body_str.find("filename=\"cover.jpg\"") != std::string::npos);
    EXPECT_TRUE(body_str.find("--TESTBOUNDARY--\r\n") != std::string::npos);
}

void test_cover_cache_persistence() {
    const auto tmp_path =
        (std::filesystem::temp_directory_path() / "foo_discord_cover_rpc_test_cache.tsv").string();
    std::filesystem::remove(tmp_path);

    {
        fdrpc::CoverCache cache(tmp_path);
        cache.put("img:abc", "https://litter.catbox.moe/test.jpg", 1000, 3600);
        cache.put("img:expired", "https://litter.catbox.moe/old.jpg", 1000, 10);
        EXPECT_TRUE(cache.save(1000));
    }

    {
        fdrpc::CoverCache reloaded(tmp_path);
        EXPECT_TRUE(reloaded.load(1050));
        auto active = reloaded.get("img:abc", 1050);
        EXPECT_TRUE(active.has_value());
        EXPECT_EQ(*active, "https://litter.catbox.moe/test.jpg");
        auto expired = reloaded.get("img:expired", 1050);
        EXPECT_TRUE(!expired.has_value());
    }

    std::filesystem::remove(tmp_path);
}

void test_hybrid_resolver_local_first_and_cache() {
    MockHttpClient http;
    http.post_responses["https://litterbox.catbox.moe/"] = {
        200, "https://litter.catbox.moe/xyz999.jpg\n", "", ""};

    fdrpc::CoverCache cache;
    fdrpc::CoverResolver resolver(http, cache);

    fdrpc::CoverResolverConfig cfg;
    cfg.prefer_local_upload = true;
    cfg.enable_online_fallback = true;

    fdrpc::TrackCoverInput track;
    track.artist = "Daft Punk";
    track.album = "Discovery";
    track.title = "One More Time";
    track.embedded_cover = {0xFF, 0xD8, 0xFF, 0xE0, 0x00, 0x10, 0x4A, 0x46};

    auto r1 = resolver.resolve(track, cfg, 10000);
    EXPECT_EQ(r1.source, "upload_litterbox");
    EXPECT_EQ(r1.image_url_or_key, "https://litter.catbox.moe/xyz999.jpg");
    EXPECT_EQ(http.calls.size(), 1U);

    // Second call with identical cover bytes should hit cache without uploading again.
    auto r2 = resolver.resolve(track, cfg, 10060);
    EXPECT_EQ(r2.source, "cache_local");
    EXPECT_EQ(r2.image_url_or_key, "https://litter.catbox.moe/xyz999.jpg");
    EXPECT_EQ(http.calls.size(), 1U);
}

void test_hybrid_resolver_itunes_and_musicbrainz_fallback() {
    // 1. iTunes fallback when no embedded cover exists.
    {
        MockHttpClient http;
        http.get_responses["https://itunes.apple.com/search"] = {
            200,
            R"({"resultCount":1,"results":[{"artworkUrl100":"https://is1-ssl.mzstatic.com/image/thumb/100x100bb.jpg"}]})",
            "",
            ""};

        fdrpc::CoverCache cache;
        fdrpc::CoverResolver resolver(http, cache);
        fdrpc::CoverResolverConfig cfg;

        fdrpc::TrackCoverInput track;
        track.artist = "Radiohead";
        track.album = "OK Computer";

        auto res = resolver.resolve(track, cfg, 20000);
        EXPECT_EQ(res.source, "itunes");
        EXPECT_EQ(res.image_url_or_key,
                  "https://is1-ssl.mzstatic.com/image/thumb/600x600bb.jpg");
    }

    // 2. MusicBrainz + Cover Art Archive fallback when iTunes returns empty.
    {
        MockHttpClient http;
        http.get_responses["https://itunes.apple.com/search"] = {
            200, R"({"resultCount":0,"results":[]})", "", ""};
        http.get_responses["https://musicbrainz.org/ws/2/release-group/"] = {
            200,
            R"({"release-groups":[{"id":"11111111-2222-3333-4444-555555555555","title":"Obscure"}]})",
            "",
            ""};
        http.head_responses["https://coverartarchive.org/release-group/"] = {
            200, "", "https://archive.org/download/mbid-1111/cover-500.jpg", ""};

        fdrpc::CoverCache cache;
        fdrpc::CoverResolver resolver(http, cache);
        fdrpc::CoverResolverConfig cfg;

        fdrpc::TrackCoverInput track;
        track.artist = "Obscure Artist";
        track.album = "Obscure Album";

        auto res = resolver.resolve(track, cfg, 30000);
        EXPECT_EQ(res.source, "musicbrainz");
        EXPECT_EQ(res.image_url_or_key, "https://archive.org/download/mbid-1111/cover-500.jpg");
    }
}

void test_multi_host_upload_fallback() {
    EXPECT_EQ(fdrpc::CoverResolver::to_tmpfiles_direct_url("http://tmpfiles.org/12345/cover.jpg"),
              "https://tmpfiles.org/dl/12345/cover.jpg");

    // Litterbox fails -> falls back to tmpfiles.org automatically.
    {
        MockHttpClient http;
        http.post_responses["https://litterbox.catbox.moe/"] = {0, "", "", "connection reset"};
        http.post_responses["https://tmpfiles.org/"] = {
            200, R"({"status":"success","data":{"url":"https://tmpfiles.org/98765/cover.jpg"}})",
            "", ""};

        fdrpc::CoverCache cache;
        fdrpc::CoverResolver resolver(http, cache);
        fdrpc::CoverResolverConfig cfg;

        fdrpc::TrackCoverInput track;
        track.artist = "Local Artist";
        track.album = "Unreleased Tape";
        track.embedded_cover = {0xFF, 0xD8, 0xFF, 0xE0, 0x01, 0x02, 0x03, 0x04};

        auto res = resolver.resolve(track, cfg, 40000);
        EXPECT_EQ(res.source, "upload_tmpfiles");
        EXPECT_EQ(res.image_url_or_key, "https://tmpfiles.org/dl/98765/cover.jpg");
    }

    // Litterbox & tmpfiles fail -> falls back to uguu.se automatically.
    {
        MockHttpClient http;
        http.post_responses["https://litterbox.catbox.moe/"] = {503, "", "", "blocked"};
        http.post_responses["https://tmpfiles.org/"] = {502, "", "", "bad gateway"};
        http.post_responses["https://uguu.se/"] = {
            200, R"({"success":true,"files":[{"url":"https://h.uguu.se/abcd1234.png"}]})", "", ""};

        fdrpc::CoverCache cache;
        fdrpc::CoverResolver resolver(http, cache);
        fdrpc::CoverResolverConfig cfg;

        fdrpc::TrackCoverInput track;
        track.embedded_cover = {0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A};

        auto res = resolver.resolve(track, cfg, 50000);
        EXPECT_EQ(res.source, "upload_uguu");
        EXPECT_EQ(res.image_url_or_key, "https://h.uguu.se/abcd1234.png");
    }
}

}  // namespace

int main() {
    test_json_and_encoding();
    test_discord_ipc_protocol();
    test_multipart_builder();
    test_cover_cache_persistence();
    test_hybrid_resolver_local_first_and_cache();
    test_hybrid_resolver_itunes_and_musicbrainz_fallback();
    test_multi_host_upload_fallback();

    if (g_failures == 0) {
        std::cout << "All core unit tests passed!\n";
        return 0;
    }
    std::cerr << g_failures << " test assertion(s) failed.\n";
    return 1;
}
