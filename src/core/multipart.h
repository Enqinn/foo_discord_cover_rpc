#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace fdrpc {

class MultipartFormBuilder {
public:
    explicit MultipartFormBuilder(std::string boundary = "----FooDiscordCoverRpcBoundary7MA4YWxkTrZu0gW");

    void add_field(std::string_view name, std::string_view value);
    void add_file(std::string_view name, std::string_view filename, std::string_view content_type,
                  const uint8_t* data, size_t size);

    std::string content_type_header() const;
    std::vector<uint8_t> finalize() const;

private:
    void append_str(std::string_view s);

    std::string boundary_;
    std::vector<uint8_t> body_;
};

}  // namespace fdrpc
