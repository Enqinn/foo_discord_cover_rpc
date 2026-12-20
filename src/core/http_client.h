#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace fdrpc {

struct HttpResponse {
    int status_code = 0;
    std::string body;
    std::string final_url;
    std::string error;

    bool ok() const { return status_code >= 200 && status_code < 300; }
};

class IHttpClient {
public:
    virtual ~IHttpClient() = default;

    virtual HttpResponse get(const std::string& url,
                             const std::map<std::string, std::string>& headers = {},
                             int timeout_ms = 8000) = 0;

    virtual HttpResponse head(const std::string& url,
                              const std::map<std::string, std::string>& headers = {},
                              int timeout_ms = 6000) = 0;

    virtual HttpResponse post(const std::string& url, const std::string& content_type,
                              const std::vector<uint8_t>& body,
                              const std::map<std::string, std::string>& headers = {},
                              int timeout_ms = 15000) = 0;
};

}  // namespace fdrpc
