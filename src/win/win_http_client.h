#pragma once

#include "core/http_client.h"

namespace fdrpc {

class WinHttpClient : public IHttpClient {
public:
    WinHttpClient() = default;
    ~WinHttpClient() override = default;

    HttpResponse get(const std::string& url,
                     const std::map<std::string, std::string>& headers = {},
                     int timeout_ms = 8000) override;

    HttpResponse head(const std::string& url,
                      const std::map<std::string, std::string>& headers = {},
                      int timeout_ms = 6000) override;

    HttpResponse post(const std::string& url, const std::string& content_type,
                      const std::vector<uint8_t>& body,
                      const std::map<std::string, std::string>& headers = {},
                      int timeout_ms = 15000) override;

private:
    HttpResponse send_request(const wchar_t* method, const std::string& url,
                              const std::string& content_type, const std::vector<uint8_t>* body,
                              const std::map<std::string, std::string>& headers, int timeout_ms);
};

}  // namespace fdrpc
