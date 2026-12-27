#pragma once

#include <yyjson.h>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace sphaira::ui::menu::hats {

struct FirmwareEntry {
    std::string tag_name;
    std::string name;
    std::string published_at;
    std::string download_url;
    std::string asset_name;
    std::uint64_t size{};
    bool prerelease{};
    int fuse_count{-1};
};

namespace firmware_catalog {

inline constexpr size_t MaxBytes = 1024 * 1024;

using Document = std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)>;

inline Document Read(const void* data, size_t size) {
    return Document(data && size && size <= MaxBytes
        ? yyjson_read(static_cast<const char*>(data), size, YYJSON_READ_NOFLAG)
        : nullptr, yyjson_doc_free);
}

inline std::string Field(yyjson_val* obj, const char* key, size_t limit) {
    const auto value = yyjson_obj_get(obj, key);
    const auto str = yyjson_get_str(value);
    const auto len = yyjson_get_len(value);
    if (!str || len > limit || std::memchr(str, '\0', len)) return {};
    return {str, len};
}

inline std::vector<FirmwareEntry> Releases(const void* data, size_t size) {
    std::vector<FirmwareEntry> out;
    const auto doc = Read(data, size);
    if (!doc) return out;
    const auto root = yyjson_doc_get_root(doc.get());
    if (!yyjson_is_arr(root) || yyjson_arr_size(root) > 100) return out;
    size_t i, count;
    yyjson_val* row;
    yyjson_arr_foreach(root, i, count, row) {
        auto tag = Field(row, "tag_name", 128);
        const auto assets = yyjson_obj_get(row, "assets");
        if (tag.empty() || !yyjson_is_arr(assets)) continue;
        size_t j, n;
        yyjson_val* asset;
        yyjson_arr_foreach(assets, j, n, asset) {
            auto name = Field(asset, "name", 255);
            auto url = Field(asset, "browser_download_url", 4096);
            if (!name.ends_with(".zip") || !url.starts_with("https://") || url.size() <= 8 ||
                url.find_first_of(" \r\n\t") != std::string::npos) continue;
            FirmwareEntry entry;
            entry.tag_name = std::move(tag);
            entry.name = Field(row, "name", 256);
            entry.published_at = Field(row, "published_at", 64);
            entry.prerelease = yyjson_is_true(yyjson_obj_get(row, "prerelease"));
            entry.asset_name = std::move(name);
            entry.download_url = std::move(url);
            const auto bytes = yyjson_obj_get(asset, "size");
            if (yyjson_is_uint(bytes)) entry.size = yyjson_get_uint(bytes);
            out.push_back(std::move(entry));
            break;
        }
    }
    return out;
}

inline std::unordered_map<std::string, int> Fuses(const void* data, size_t size) {
    std::unordered_map<std::string, int> out;
    const auto doc = Read(data, size);
    if (!doc) return out;
    const auto rows = yyjson_obj_get(yyjson_doc_get_root(doc.get()), "data");
    if (!yyjson_is_arr(rows) || yyjson_arr_size(rows) > 1024) return out;
    size_t i, count;
    yyjson_val* row;
    yyjson_arr_foreach(rows, i, count, row) {
        auto version = Field(row, "version", 128);
        const auto fuses = yyjson_obj_get(row, "fuses_production");
        if (!version.empty() && yyjson_is_uint(fuses) && yyjson_get_uint(fuses) <= 255) {
            out.emplace(std::move(version), static_cast<int>(yyjson_get_uint(fuses)));
        }
    }
    return out;
}

} // namespace firmware_catalog
} // namespace sphaira::ui::menu::hats
