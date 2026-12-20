#include "win/win_http_client.h"

#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winhttp.h>

#include <algorithm>
#include <string>
#include <vector>

namespace fdrpc {

namespace {

class WinHttpHandle {
public:
    explicit WinHttpHandle(HINTERNET h = nullptr) : handle_(h) {}
    ~WinHttpHandle() { reset(); }
    WinHttpHandle(const WinHttpHandle&) = delete;
    WinHttpHandle& operator=(const WinHttpHandle&) = delete;

    HINTERNET get() const { return handle_; }
    explicit operator bool() const { return handle_ != nullptr; }

    void reset(HINTERNET h = nullptr) {
        if (handle_ != nullptr) {
            WinHttpCloseHandle(handle_);
        }
        handle_ = h;
    }

private:
    HINTERNET handle_;
};

std::wstring utf8_to_wide(const std::string& s) {
    if (s.empty()) return {};
    int needed = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), needed);
    return out;
}

std::string wide_to_utf8(const std::wstring& s) {
    if (s.empty()) return {};
    int needed = WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0,
                                     nullptr, nullptr);
    if (needed <= 0) return {};
    std::string out(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), needed,
                        nullptr, nullptr);
    return out;
}

}  // namespace

HttpResponse WinHttpClient::get(const std::string& url,
                                const std::map<std::string, std::string>& headers, int timeout_ms) {
    return send_request(L"GET", url, "", nullptr, headers, timeout_ms);
}

HttpResponse WinHttpClient::head(const std::string& url,
                                 const std::map<std::string, std::string>& headers,
                                 int timeout_ms) {
    return send_request(L"HEAD", url, "", nullptr, headers, timeout_ms);
}

HttpResponse WinHttpClient::post(const std::string& url, const std::string& content_type,
                                 const std::vector<uint8_t>& body,
                                 const std::map<std::string, std::string>& headers,
                                 int timeout_ms) {
    return send_request(L"POST", url, content_type, &body, headers, timeout_ms);
}

HttpResponse WinHttpClient::send_request(const wchar_t* method, const std::string& url,
                                         const std::string& content_type,
                                         const std::vector<uint8_t>* body,
                                         const std::map<std::string, std::string>& headers,
                                         int timeout_ms) {
    HttpResponse result;
    const std::wstring wide_url = utf8_to_wide(url);
    if (wide_url.empty()) {
        result.error = "Invalid URL";
        return result;
    }

    URL_COMPONENTS url_comp{};
    url_comp.dwStructSize = sizeof(url_comp);
    url_comp.dwSchemeLength = static_cast<DWORD>(-1);
    url_comp.dwHostNameLength = static_cast<DWORD>(-1);
    url_comp.dwUrlPathLength = static_cast<DWORD>(-1);
    url_comp.dwExtraInfoLength = static_cast<DWORD>(-1);

    if (!WinHttpCrackUrl(wide_url.c_str(), static_cast<DWORD>(wide_url.size()), 0, &url_comp)) {
        result.error = "WinHttpCrackUrl failed";
        return result;
    }

    const std::wstring host(url_comp.lpszHostName, url_comp.dwHostNameLength);
    std::wstring path(url_comp.lpszUrlPath, url_comp.dwUrlPathLength);
    if (url_comp.dwExtraInfoLength > 0) {
        path.append(url_comp.lpszExtraInfo, url_comp.dwExtraInfoLength);
    }
    if (path.empty()) {
        path = L"/";
    }

    WinHttpHandle session(WinHttpOpen(L"foo_discord_cover_rpc/1.0.0",
                                      WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                                      WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session) {
        result.error = "WinHttpOpen failed";
        return result;
    }

    WinHttpSetTimeouts(session.get(), timeout_ms, timeout_ms, timeout_ms, timeout_ms);

    WinHttpHandle connect(WinHttpConnect(session.get(), host.c_str(), url_comp.nPort, 0));
    if (!connect) {
        result.error = "WinHttpConnect failed";
        return result;
    }

    const DWORD flags = (url_comp.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    WinHttpHandle request(WinHttpOpenRequest(connect.get(), method, path.c_str(), nullptr,
                                             WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                             flags));
    if (!request) {
        result.error = "WinHttpOpenRequest failed";
        return result;
    }

    std::wstring header_block;
    if (!content_type.empty()) {
        header_block += L"Content-Type: " + utf8_to_wide(content_type) + L"\r\n";
    }
    for (const auto& [k, v] : headers) {
        header_block += utf8_to_wide(k) + L": " + utf8_to_wide(v) + L"\r\n";
    }
    if (!header_block.empty()) {
        WinHttpAddRequestHeaders(request.get(), header_block.c_str(),
                                 static_cast<DWORD>(header_block.size()),
                                 WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);
    }

    const DWORD payload_len = (body && !body->empty()) ? static_cast<DWORD>(body->size()) : 0;

    if (!WinHttpSendRequest(request.get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                            WINHTTP_NO_REQUEST_DATA, 0, payload_len, 0)) {
        result.error = "WinHttpSendRequest failed (err=" + std::to_string(GetLastError()) + ")";
        return result;
    }

    if (payload_len > 0) {
        size_t offset = 0;
        constexpr size_t kChunkSize = 65536;
        while (offset < body->size()) {
            const DWORD to_write =
                static_cast<DWORD>((std::min)(kChunkSize, body->size() - offset));
            DWORD written = 0;
            if (!WinHttpWriteData(request.get(), body->data() + offset, to_write, &written)) {
                result.error =
                    "WinHttpWriteData failed (err=" + std::to_string(GetLastError()) + ")";
                return result;
            }
            offset += written;
        }
    }

    if (!WinHttpReceiveResponse(request.get(), nullptr)) {
        result.error =
            "WinHttpReceiveResponse failed (err=" + std::to_string(GetLastError()) + ")";
        return result;
    }

    DWORD status_code = 0;
    DWORD status_size = sizeof(status_code);
    if (WinHttpQueryHeaders(request.get(),
                            WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &status_code, &status_size,
                            WINHTTP_NO_HEADER_INDEX)) {
        result.status_code = static_cast<int>(status_code);
    }

    // Retrieve final URL after any redirects (useful for Cover Art Archive redirects).
    DWORD url_buf_size = 0;
    WinHttpQueryOption(request.get(), WINHTTP_OPTION_URL, nullptr, &url_buf_size);
    if (url_buf_size > sizeof(wchar_t)) {
        std::wstring final_wide(url_buf_size / sizeof(wchar_t), L'\0');
        if (WinHttpQueryOption(request.get(), WINHTTP_OPTION_URL, final_wide.data(),
                               &url_buf_size)) {
            while (!final_wide.empty() && final_wide.back() == L'\0') {
                final_wide.pop_back();
            }
            result.final_url = wide_to_utf8(final_wide);
        }
    }

    if (wcscmp(method, L"HEAD") != 0) {
        constexpr size_t kMaxResponseBytes = 2 * 1024 * 1024;  // 2 MB cap for API JSON responses
        DWORD avail = 0;
        while (WinHttpQueryDataAvailable(request.get(), &avail) && avail > 0) {
            if (result.body.size() + avail > kMaxResponseBytes) {
                break;
            }
            std::vector<char> chunk(avail);
            DWORD read_bytes = 0;
            if (!WinHttpReadData(request.get(), chunk.data(), avail, &read_bytes) ||
                read_bytes == 0) {
                break;
            }
            result.body.append(chunk.data(), read_bytes);
        }
    }

    return result;
}

}  // namespace fdrpc

#endif  // _WIN32
