#include "core/cover_cache.h"

#include <fstream>
#include <sstream>

namespace fdrpc {

CoverCache::CoverCache(std::string persistence_path)
    : persistence_path_(std::move(persistence_path)) {}

void CoverCache::set_persistence_path(std::string path) {
    std::lock_guard<std::mutex> lock(mutex_);
    persistence_path_ = std::move(path);
}

std::string CoverCache::sanitize_field(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        if (c == '\t' || c == '\r' || c == '\n') {
            out.push_back(' ');
        } else {
            out.push_back(c);
        }
    }
    return out;
}

bool CoverCache::load(int64_t now_unix) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (persistence_path_.empty()) return false;

    std::ifstream in(persistence_path_, std::ios::binary);
    if (!in.is_open()) return false;

    entries_.clear();
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) continue;

        size_t t1 = line.find('\t');
        if (t1 == std::string::npos) continue;
        size_t t2 = line.find('\t', t1 + 1);
        if (t2 == std::string::npos) continue;

        std::string key = line.substr(0, t1);
        std::string exp_str = line.substr(t1 + 1, t2 - t1 - 1);
        std::string url = line.substr(t2 + 1);

        int64_t expires_at = 0;
        try {
            expires_at = std::stoll(exp_str);
        } catch (...) {
            continue;
        }

        if (expires_at == 0 || expires_at > now_unix) {
            entries_[std::move(key)] = CacheEntry{std::move(url), expires_at};
        }
    }
    return true;
}

bool CoverCache::save(int64_t now_unix) const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (persistence_path_.empty()) return false;

    std::ofstream out(persistence_path_, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) return false;

    for (const auto& [key, entry] : entries_) {
        if (entry.expires_at != 0 && entry.expires_at <= now_unix) {
            continue;
        }
        out << sanitize_field(key) << '\t' << entry.expires_at << '\t' << sanitize_field(entry.url)
            << '\n';
    }
    return out.good();
}

std::optional<std::string> CoverCache::get(const std::string& key, int64_t now_unix) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = entries_.find(key);
    if (it == entries_.end()) return std::nullopt;
    if (it->second.expires_at != 0 && it->second.expires_at <= now_unix) {
        return std::nullopt;
    }
    return it->second.url;
}

void CoverCache::put(const std::string& key, std::string url, int64_t now_unix,
                     int64_t ttl_seconds) {
    std::lock_guard<std::mutex> lock(mutex_);
    int64_t expires_at = (ttl_seconds > 0) ? (now_unix + ttl_seconds) : 0;
    entries_[key] = CacheEntry{std::move(url), expires_at};
}

size_t CoverCache::size() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return entries_.size();
}

void CoverCache::clear() {
    std::lock_guard<std::mutex> lock(mutex_);
    entries_.clear();
}

}  // namespace fdrpc
