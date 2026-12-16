#pragma once
#include "../../shared/install_protection.h"
#include <yyjson.h>
#include <string>
#include <vector>
#include <algorithm>
#include <memory>
#include <cstring>

namespace sphaira::ui::menu::hats {

inline constexpr const char* HATS_EXCLUSIONS_URL = "https://raw.githubusercontent.com/TechRepairs4U/HATS/main/hats-exclusions.json";
inline constexpr size_t HATS_EXCLUSIONS_MAX_JSON = 256 * 1024;

// Replace the previous list atomically; malformed/oversized documents never
// produce a partial list. Sysmodule permissions remain separate and exclusions
// always take priority over them.
inline bool ParseGithubExclusions(mm_contents_policy& policy, const char* data, size_t size) {
    if (!data || !size || size > HATS_EXCLUSIONS_MAX_JSON) return false;
    auto* doc = yyjson_read(data, size, 0);
    if (!doc) return false;
    auto* root = yyjson_doc_get_root(doc);
    auto* schema = yyjson_obj_get(root, "schema_version");
    auto* paths = yyjson_obj_get(root, "preserve_paths");
    bool valid = yyjson_is_obj(root) && yyjson_is_uint(schema) && yyjson_get_uint(schema) == 1 &&
        yyjson_is_arr(paths) && yyjson_arr_size(paths) <= MM_MAX_PRESERVE_PATHS;
    auto parsed = std::make_unique<mm_contents_policy>(policy);
    parsed->preserve_count = parsed->preserve_size = 0;
    if (valid) {
        size_t index, count;
        yyjson_val* value;
        yyjson_arr_foreach(paths, index, count, value) {
            if (!yyjson_is_str(value) || !mm_policy_preserve(parsed.get(), yyjson_get_str(value), yyjson_get_len(value))) {
                valid = false;
                break;
            }
        }
    }
    if (valid) policy = *parsed;
    yyjson_doc_free(doc);
    return valid;
}

// New sysmodules need both an executable and a boot flag in a pack component.
// Ordinary romfs/exefs/cheats title folders never become managed by inference.
inline void AddManifestSysmodules(mm_contents_policy& policy, yyjson_val* root) {
    auto* components = yyjson_obj_get(root, "components");
    if (!yyjson_is_obj(components)) return;
    size_t index, count;
    yyjson_val *key, *component;
    yyjson_obj_foreach(components, index, count, key, component) {
        auto* files = yyjson_obj_get(component, "files");
        if (!yyjson_is_arr(files)) continue;
        std::vector<std::string> paths;
        size_t i, n;
        yyjson_val* file;
        yyjson_arr_foreach(files, i, n, file) {
            if (const char* value = yyjson_get_str(file)) {
                std::string path = mm_sd_relative_path(value);
                for (char& c : path) c = c == '\\' ? '/' : mm_path_lower(c);
                paths.push_back(std::move(path));
            }
        }
        for (const auto& path : paths) {
            char id[17];
            if (!mm_contents_title_id(path.c_str(), id)) continue;
            const std::string base = std::string("atmosphere/contents/") + id;
            if (path == base + "/flags/boot2.flag" &&
                std::find(paths.begin(), paths.end(), base + "/exefs.nsp") != paths.end()) {
                mm_policy_add(&policy, id);
            }
        }
    }
}

// The installed manifest is only evidence for services from previous
// editions. Its contents cannot grant cleanup access to arbitrary game IDs.
inline void AddPreviousServices(mm_contents_policy& policy, yyjson_val* root) {
    auto previous = std::make_unique<mm_contents_policy>();
    AddManifestSysmodules(*previous, root);
    static constexpr const char* known[] = {
        "00ff0000636c6bff", "00ff0000a53bb665", "00ff0000b378d640", "0100000000000352",
        "0100000000000f12", "010000000000bd00", "4200000000000000", "420000000000000b",
        "4200000000003103", "420000000007e51a", "420000000007e51b", "420000000052474d",
        "42000062616b6101", "690000000000000d"
    };
    for (unsigned i = 0; i < previous->count; ++i)
        for (auto id : known)
            if (!strcmp(id, previous->ids[i])) mm_policy_add(&policy, id);
}

// Verify the actual staged files. A manifest entry alone must not grant
// permission to remove a game folder or count as an installed module.
template<class Exists>
inline bool CheckDeclaredServices(const mm_contents_policy& policy, yyjson_val* root, Exists exists, std::string& error) {
    auto* components = yyjson_obj_get(root, "components");
    if (!yyjson_is_obj(components)) return false;
    size_t index, count;
    yyjson_val *key, *component;
    yyjson_obj_foreach(components, index, count, key, component) {
        auto* files = yyjson_obj_get(component, "files");
        if (!yyjson_is_arr(files)) continue;
        size_t i, n;
        yyjson_val* file;
        yyjson_arr_foreach(files, i, n, file) {
            const auto* str = yyjson_get_str(file);
            if (!str) return false;
            std::string path = mm_sd_relative_path(str);
            for (char& c : path) c = c == '\\' ? '/' : mm_path_lower(c);
            char id[17];
            if (!mm_contents_title_id(path.c_str(), id) || mm_is_home_menu_theme(path.c_str())) continue;
            const std::string base = std::string("atmosphere/contents/") + id;
            if (path != base + "/exefs.nsp" && path != base + "/flags/boot2.flag") continue;
            if (mm_is_excluded_path(&policy, path.c_str()) || !exists(path)) {
                error = "Missing or excluded service file: " + path + ". Check the pack and exclusions. No files were removed.";
                return false;
            }
        }
    }
    return true;
}

// Retry only source locks. Errors after creating a destination, and errors
// unrelated to locks, must stop the backup rather than scheduling a retry.
template<class Copy, class DestinationMissing, class Wait>
inline unsigned CopyOrDeferBackup(mm_contents_policy& policy, const char* timestamp,
        const char* source, unsigned locked, Copy copy, DestinationMissing missing, Wait wait) {
    for (int attempt = 0; ; ++attempt) {
        const auto rc = copy();
        if (rc != locked || !missing()) return rc;
        if (attempt == 2) {
            const char* path = mm_sd_relative_path(source);
            // The Switch filesystem uses UTF-8. Queue only paths representable
            // without ambiguity in the payload's FAT code page.
            return mm_defer_backup(&policy, timestamp, path, std::strlen(path)) ? 0 : rc;
        }
        wait();
    }
}

inline std::string SerializeContentsPolicy(const mm_contents_policy& policy) {
    std::string result = MM_CONTENTS_PROTECTION_MARKER "\n";
    for (unsigned i = 0; i < policy.count; ++i) {
        result += "S ";
        result += policy.ids[i];
        result += '\n';
    }
    for (unsigned pos = 0; pos < policy.preserve_size;) {
        const char* path = policy.preserve_paths + pos;
        result += "P ";
        result += path;
        result += '\n';
        pos += std::strlen(path) + 1;
    }
    for (unsigned pos = 0; pos < policy.pack_size;) {
        const char* path = policy.pack_paths + pos;
        result += "F "; result += path; result += '\n';
        pos += std::strlen(path) + 1;
    }
    for (unsigned pos = 0; pos < policy.deferred_size;) {
        const char* row = policy.deferred + pos;
        result += "L "; result += row; result += '\n';
        pos += std::strlen(row) + 1;
    }
    result += "END\n";
    return result;
}

inline bool HasModProtection(const std::vector<unsigned char>& payload) {
    constexpr char marker[] = MM_CONTENTS_PROTECTION_MARKER;
    return std::search(payload.begin(), payload.end(), marker, marker + sizeof(marker) - 1) != payload.end();
}
}
