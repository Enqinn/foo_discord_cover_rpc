#include "core/multipart.h"

namespace fdrpc {

MultipartFormBuilder::MultipartFormBuilder(std::string boundary) : boundary_(std::move(boundary)) {}

void MultipartFormBuilder::append_str(std::string_view s) {
    body_.insert(body_.end(), s.begin(), s.end());
}

void MultipartFormBuilder::add_field(std::string_view name, std::string_view value) {
    append_str("--");
    append_str(boundary_);
    append_str("\r\nContent-Disposition: form-data; name=\"");
    append_str(name);
    append_str("\"\r\n\r\n");
    append_str(value);
    append_str("\r\n");
}

void MultipartFormBuilder::add_file(std::string_view name, std::string_view filename,
                                    std::string_view content_type, const uint8_t* data,
                                    size_t size) {
    append_str("--");
    append_str(boundary_);
    append_str("\r\nContent-Disposition: form-data; name=\"");
    append_str(name);
    append_str("\"; filename=\"");
    append_str(filename);
    append_str("\"\r\nContent-Type: ");
    append_str(content_type);
    append_str("\r\n\r\n");
    if (data != nullptr && size > 0) {
        body_.insert(body_.end(), data, data + size);
    }
    append_str("\r\n");
}

std::string MultipartFormBuilder::content_type_header() const {
    return "multipart/form-data; boundary=" + boundary_;
}

std::vector<uint8_t> MultipartFormBuilder::finalize() const {
    std::vector<uint8_t> out = body_;
    const std::string closing = "--" + boundary_ + "--\r\n";
    out.insert(out.end(), closing.begin(), closing.end());
    return out;
}

}  // namespace fdrpc
