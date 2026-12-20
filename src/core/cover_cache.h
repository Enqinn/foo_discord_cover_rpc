#pragma once

#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>

namespace fdrpc {

struct CacheEntry {
    std::string url;       // Empty string can represent a cached miss
    int64_t expires_at = 0;  // Unix seconds (0 = never expires)
};

// Thread-safe in-memory + disk-persisted TSV cache for cover URLs.
class CoverCache {
public:
    CoverCache() = default;
    explicit CoverCache(std::string persistence_path);

    void set_persistence_path(std::string path);

    // Loads existing entries from disk (ignoring expired entries).
    bool load(int64_t now_unix);

    // Persists all non-expired entries to disk.
    bool save(int64_t now_unix) const;

    // Returns cached URL if present and not expired. Note: std::optional<std::string>
    // with empty string means a cached negative lookup (miss).
    std::optional<std::string> get(const std::string& key, int64_t now_unix) const;

    // Stores a key -> URL mapping with TTL in seconds (0 = permanent).
    void put(const std::string& key, std::string url, int64_t now_unix, int64_t ttl_seconds);

    size_t size() const;
    void clear();

private:
    static std::string sanitize_field(const std::string& s);

    mutable std::mutex mutex_;
    std::string persistence_path_;
    std::unordered_map<std::string, CacheEntry> entries_;
};

}  // namespace fdrpc
