#pragma once
#include <stddef.h>
#include <string.h>
#include <stdlib.h>
#include "managed_switch_apps.h"

/* Shared by the NRO backup and bare-metal installer. No platform dependencies. */
#define MM_CONTENTS_PROTECTION_MARKER "MM pack refresh v6"
#define MM_CONTENTS_POLICY_PATH "/config/mm-tools/managed-sysmodules.txt"
#define MM_MAX_EXTRA_SYSMODULES 64
#define MM_MAX_PRESERVE_PATHS 1024
#define MM_MAX_PRESERVE_BYTES 65536
#define MM_MAX_PRESERVE_PATH_LENGTH 255
#define MM_MAX_PACK_BYTES 131072
#define MM_MAX_PACK_FILES 2048
#define MM_DEFERRED_BYTES 32768
#define MM_BACKUP_STAMP 15
#define MM_MAX_POLICY_TEXT (2 * MM_DEFERRED_BYTES + MM_MAX_PACK_BYTES + MM_MAX_PACK_FILES * 2 + MM_MAX_PRESERVE_BYTES + MM_MAX_PRESERVE_PATHS * 2 + MM_MAX_EXTRA_SYSMODULES * 19 + 128)

typedef struct {
    unsigned pack_count;
    unsigned pack_size;
    char pack_paths[MM_MAX_PACK_BYTES];
    unsigned count;
    char ids[MM_MAX_EXTRA_SYSMODULES][17];
    unsigned preserve_count;
    unsigned preserve_size;
    char preserve_paths[MM_MAX_PRESERVE_BYTES];
    unsigned deferred_size;
    char deferred[MM_DEFERRED_BYTES];
} mm_contents_policy;

static inline char mm_path_lower(char c) {
    return (c >= 'A' && c <= 'Z') ? (char)(c + ('a' - 'A')) : c;
}

static inline const char* mm_sd_relative_path(const char* path) {
    if (!path) return "";
    if (mm_path_lower(path[0]) == 's' && mm_path_lower(path[1]) == 'd') {
        if (path[2] == ':') path += 3;
        else if (mm_path_lower(path[2]) == 'm' && mm_path_lower(path[3]) == 'c' && path[4] == ':') path += 5;
    }
    while (*path == '/' || *path == '\\') ++path;
    return path;
}

static inline int mm_path_is_within(const char* path, const char* directory) {
    path = mm_sd_relative_path(path);
    while (*directory) {
        char c = *path == '\\' ? '/' : mm_path_lower(*path);
        if (c != *directory++) return 0;
        ++path;
    }
    return *path == '\0' || *path == '/' || *path == '\\';
}

static inline int mm_path_is_root(const char* path, const char* directory) {
    if (!mm_path_is_within(path, directory)) return 0;
    path = mm_sd_relative_path(path) + strlen(directory);
    while (*path == '/' || *path == '\\') ++path;
    return !*path;
}

// Only SD-relative literal paths are accepted. Reject traversal, ambiguous
// separators, wildcards, embedded NULs and control characters before any install.
static inline int mm_policy_preserve(mm_contents_policy* policy, const char* path, size_t length) {
    if (!path || !length || length > MM_MAX_PRESERVE_PATH_LENGTH) return 0;
    char normalized[MM_MAX_PRESERVE_PATH_LENGTH + 1];
    size_t component = 0;
    for (size_t i = 0; i <= length; ++i) {
        const char c = i == length ? '\0' : (path[i] == '\\' ? '/' : mm_path_lower(path[i]));
        if (c == '/' || i == length) {
            const size_t n = i - component;
            if (!n || (n == 1 && normalized[component] == '.') ||
                (n == 2 && normalized[component] == '.' && normalized[component + 1] == '.')) return 0;
            if (normalized[i - 1] == ' ' || normalized[i - 1] == '.') return 0;
            component = i + 1;
        } else if ((unsigned char)c < 32 || c == 127 || c == ':' || c == '*' || c == '?' ||
                   c == '"' || c == '<' || c == '>' || c == '|') return 0;
        normalized[i] = c;
    }
    for (unsigned pos = 0; pos < policy->preserve_size;) {
        const char* existing = policy->preserve_paths + pos;
        if (!strcmp(existing, normalized)) return 1;
        pos += (unsigned)strlen(existing) + 1;
    }
    if (policy->preserve_count == MM_MAX_PRESERVE_PATHS ||
        length + 1 > MM_MAX_PRESERVE_BYTES - policy->preserve_size) return 0;
    memcpy(policy->preserve_paths + policy->preserve_size, normalized, length + 1);
    policy->preserve_size += (unsigned)length + 1;
    ++policy->preserve_count;
    return 1;
}

static inline int mm_policy_pack_file(mm_contents_policy* policy, const char* path, size_t length) {
    if (!mm_path_is_within(path, "switch")) return 0;
    if (!path || !length || length > MM_MAX_PRESERVE_PATH_LENGTH) return 0;
    char normalized[MM_MAX_PRESERVE_PATH_LENGTH + 1];
    size_t component = 0;
    for (size_t i = 0; i <= length; ++i) {
        const char c = i == length ? '\0' : (path[i] == '\\' ? '/' : mm_path_lower(path[i]));
        if (c == '/' || i == length) {
            const size_t n = i - component;
            if (!n || (n == 1 && normalized[component] == '.') ||
                (n == 2 && normalized[component] == '.' && normalized[component + 1] == '.')) return 0;
            if (normalized[i - 1] == ' ' || normalized[i - 1] == '.') return 0;
            component = i + 1;
        } else if ((unsigned char)c < 32 || c == 127 || c == ':' || c == '*' || c == '?' ||
                   c == '"' || c == '<' || c == '>' || c == '|') return 0;
        normalized[i] = c;
    }
    for (unsigned pos = 0; pos < policy->pack_size;) {
        const char* existing = policy->pack_paths + pos;
        if (!strcmp(existing, normalized)) return 1;
        pos += (unsigned)strlen(existing) + 1;
    }
    if (policy->pack_count == MM_MAX_PACK_FILES ||
        length + 1 > MM_MAX_PACK_BYTES - policy->pack_size) return 0;
    memcpy(policy->pack_paths + policy->pack_size, normalized, length + 1);
    policy->pack_size += (unsigned)length + 1;
    ++policy->pack_count;
    return 1;
}

static inline int mm_is_pack_file(const mm_contents_policy* policy, const char* path, int directory) {
    if (!policy) return 0;
    for (unsigned pos = 0; pos < policy->pack_size;) {
        const char* file = policy->pack_paths + pos;
        if (directory) {
            const char* relative = mm_sd_relative_path(path);
            size_t n = strlen(relative), i = 0;
            while (n && (relative[n-1] == '/' || relative[n-1] == '\\')) --n;
            while (i < n && file[i] && mm_path_lower(relative[i] == '\\' ? '/' : relative[i]) == file[i]) ++i;
            if (i == n && file[n] == '/') return 1;
        } else if (mm_path_is_root(path, file)) return 1;
        pos += (unsigned)strlen(file) + 1;
    }
    return 0;
}

static inline int mm_is_android_config(const char* path) {
    return mm_path_is_root(path, "bootloader/ini/android.ini") || mm_path_is_root(path, "bootloader/ini/00-android.ini");
}
static inline int mm_is_home_menu_theme(const char* path) {
    return mm_path_is_within(path, "atmosphere/contents/0100000000001000");
}

// These paths belong to the console or its game library, regardless of
// whether the online exclusion list mentions them. Also reject incoming copies.
static inline int mm_card_data(const char* path) {
    static const char* const paths[] = {
        "nintendo", "emummc", "sdbackup", "backup", "backups", "games", "usb_content",
        "switch/games", "switch/ports", "config/nx-fancontrol", "config/nexusmanager",
        "config/nexus-manager", "atmosphere/usb_content", "atmosphere/usb_badges",
        "atmosphere/config/usb_slot_preferences.bin", "atmosphere/automatic_backups",
        "atmosphere/bluetooth_devices.db",
        "atmosphere/crash_reports", "atmosphere/erpt_reports", "atmosphere/fatal_reports",
        "atmosphere/dumps", "atmosphere/logs"
    };
    for (size_t i = 0; i < sizeof(paths)/sizeof(paths[0]); ++i)
        if (mm_path_is_within(path, paths[i])) return 1;
    static const char* const prefixes[] = {"atmosphere/usb_content-", "atmosphere/usb_map"};
    for (size_t i = 0; i < sizeof(prefixes)/sizeof(prefixes[0]); ++i) {
        const char* p = mm_sd_relative_path(path);
        const char* prefix = prefixes[i];
        while (*prefix && *p && (*p == '\\' ? '/' : mm_path_lower(*p)) == *prefix) { ++p; ++prefix; }
        if (!*prefix) return 1;
    }
    return 0;
}

static inline int mm_is_excluded_path(const mm_contents_policy* policy, const char* path) {
    if (mm_card_data(path)) return 1;
    if (policy) for (unsigned pos = 0; pos < policy->preserve_size;) {
        const char* excluded = policy->preserve_paths + pos;
        if (mm_path_is_within(path, excluded)) return 1;
        pos += (unsigned)strlen(excluded) + 1;
    }
    return 0;
}

static inline int mm_normalize_title_id(const char* id, char out[17]) {
    if (!id || strlen(id) != 16) return 0;
    for (unsigned i = 0; i < 16; ++i) {
        char c = mm_path_lower(id[i]);
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return 0;
        out[i] = c;
    }
    out[16] = 0;
    return 1;
}

static inline int mm_contents_title_id(const char* path, char out[17]) {
    if (!mm_path_is_within(path, "atmosphere/contents")) return 0;
    path = mm_sd_relative_path(path) + strlen("atmosphere/contents");
    if (*path != '/' && *path != '\\') return 0;
    ++path;
    char id[17];
    for (unsigned i = 0; i < 16; ++i) {
        if (!path[i] || path[i] == '/' || path[i] == '\\') return 0;
        id[i] = path[i];
    }
    id[16] = 0;
    if (path[16] && path[16] != '/' && path[16] != '\\') return 0;
    return mm_normalize_title_id(id, out);
}

static inline int mm_policy_add(mm_contents_policy* policy, const char* id) {
    char normalized[17];
    if (!mm_normalize_title_id(id, normalized)) return 0;
    // Always protect the user's GTA V port, even if a manifest lists it.
    if (!strcmp(normalized, "0100b00b51230000")) return 0;
    for (unsigned i = 0; i < policy->count; ++i)
        if (!strcmp(policy->ids[i], normalized)) return 1;
    if (policy->count == MM_MAX_EXTRA_SYSMODULES) return 0;
    memcpy(policy->ids[policy->count++], normalized, 17);
    return 1;
}

static inline int mm_is_managed_sysmodule(const mm_contents_policy* policy, const char* id) {
    // Sysmodule titles from this repository's manifest.json. Also support
    // replacement when an older installed pack has no manifest.
    static const char* const known[] = {
        "010000000000bd00", /* MissionControl */
        "420000000000000b", /* sys-patch */
        "0100000000000352", /* emuiibo */
        "420000000007e51a", /* nx-ovlloader */
        "420000000007e51b", /* companion overlay loader */
        "00ff0000636c6bff"  /* sys-clk */
    };
    if (!strcmp(id, "0100b00b51230000")) return 0;
    for (unsigned i = 0; i < sizeof(known) / sizeof(known[0]); ++i)
        if (!strcmp(id, known[i])) return 1;
    if (policy) for (unsigned i = 0; i < policy->count; ++i)
        if (!strcmp(id, policy->ids[i])) return 1;
    return 0;
}

static inline int mm_is_protected_contents(const mm_contents_policy* policy, const char* path) {
    if (!mm_path_is_within(path, "atmosphere/contents") ||
        mm_path_is_root(path, "atmosphere/contents")) return 0;
    char id[17];
    if (!mm_contents_title_id(path, id)) return 1;
    const char* child = mm_sd_relative_path(path) + strlen("atmosphere/contents/") + 16;
    while (*child == '/' || *child == '\\') ++child;
    if (!mm_is_managed_sysmodule(policy, id)) {
        // Retired services on old cards might not have a manifest at all.
        if (strcmp(id, "0000000000534c56") && strcmp(id, "4200000000000010") &&
            strcmp(id, "420000004e585250") && strcmp(id, "4200000000484d59")) return 1;
        return *child && !mm_path_is_root(child, "flags") && !mm_path_is_root(child, "flags/boot2.flag") &&
            !mm_path_is_root(child, "exefs.nsp") && !mm_path_is_root(child, "toolbox.json") &&
            !mm_path_is_root(child, "mitm.lst");
    }
    return mm_path_is_within(child, "romfs") || mm_path_is_within(child, "romfs.bin") ||
           mm_path_is_within(child, "exefs") || mm_path_is_within(child, "cheats");
}

static inline int mm_keep_contents_parent(const char* path) {
    return mm_path_is_root(path, "atmosphere") || mm_path_is_root(path, "atmosphere/contents");
}

static inline int mm_is_managed_switch_path(const char* path, int is_directory) {
    path = mm_sd_relative_path(path);
    size_t length = strlen(path);
    while (length && (path[length - 1] == '/' || path[length - 1] == '\\')) --length;
    if (!length) return 0;
    for (size_t i = 0; i < sizeof(mm_managed_switch_files) / sizeof(mm_managed_switch_files[0]); ++i) {
        const char* known = mm_managed_switch_files[i];
        const size_t known_length = strlen(known);
        if (is_directory ? (length >= known_length || known[length] != '/') : (length != known_length)) continue;
        size_t pos = 0;
        while (pos < length) {
            const char c = path[pos] == '\\' ? '/' : mm_path_lower(path[pos]);
            if (c != known[pos]) break;
            ++pos;
        }
        if (pos == length) return 1;
    }
    return 0;
}

static inline int mm_is_protected_install_path(const mm_contents_policy* policy, const char* path, int is_directory) {
    // The old HOME Menu theme must be backed up and removed on every update.
    if (mm_is_home_menu_theme(path)) return 0;
    if (mm_is_android_config(path)) return 1;
    // Only the three hosts files supplied by these packs are managed.
    if (mm_path_is_within(path, "atmosphere/hosts") && !mm_path_is_root(path, "atmosphere/hosts") &&
        !mm_path_is_root(path, "atmosphere/hosts/default.txt") &&
        !mm_path_is_root(path, "atmosphere/hosts/sysmmc.txt") &&
        !mm_path_is_root(path, "atmosphere/hosts/emummc.txt")) return 1;
    // The running installer owns its versioned files. A HATS pack must never
    // downgrade them. The staging tree is temporary input, not installed data.
    return mm_path_is_within(path, "switch/mm-tools") ||
        (mm_path_is_within(path, "config/mm-tools") && !mm_path_is_within(path, "config/mm-tools/hats-staging")) ||
        mm_is_excluded_path(policy, path) || mm_is_protected_contents(policy, path) ||
        (mm_path_is_within(path, "switch") && !mm_is_managed_switch_path(path, is_directory) && !mm_is_pack_file(policy, path, is_directory));
}

static inline int mm_keep_install_parent(const mm_contents_policy* policy, const char* path) {
    if (mm_is_home_menu_theme(path)) return 0;
    if (mm_path_is_root(path, "bootloader") || mm_path_is_root(path, "bootloader/ini")) return 1;
    // Shared app directories may contain protected saves, ports or caches.
    if (mm_keep_contents_parent(path) || mm_path_is_within(path, "switch") ||
        mm_path_is_within("config/mm-tools", mm_sd_relative_path(path))) return 1;
    char ancestor[MM_MAX_PRESERVE_PATH_LENGTH + 1];
    const char* relative = mm_sd_relative_path(path);
    size_t length = strlen(relative);
    while (length && (relative[length - 1] == '/' || relative[length - 1] == '\\')) --length;
    if (!length || length > MM_MAX_PRESERVE_PATH_LENGTH) return 0;
    for (size_t i = 0; i < length; ++i) ancestor[i] = relative[i] == '\\' ? '/' : mm_path_lower(relative[i]);
    ancestor[length] = 0;
    if (policy) for (unsigned pos = 0; pos < policy->preserve_size;) {
        const char* excluded = policy->preserve_paths + pos;
        // Compare a normalized ancestor using the same component boundary rule.
        if (mm_path_is_within(excluded, ancestor)) return 1;
        pos += (unsigned)strlen(excluded) + 1;
    }
    return 0;
}

// Each deferred file uses the original backup's timestamp. No destination
// paths are accepted from the card. The payload derives them under /sdbackup.
static inline int mm_defer_backup(mm_contents_policy* policy, const char* stamp, const char* path, size_t length) {
    if (!policy || !stamp || !path || length > MM_MAX_PRESERVE_PATH_LENGTH || length < 8 ||
        length + MM_BACKUP_STAMP + 2 > MM_DEFERRED_BYTES - policy->deferred_size) return 0;
    for (size_t i = 0; i < MM_BACKUP_STAMP; ++i)
        if (i == 8 ? stamp[i] != '_' : (stamp[i] < '0' || stamp[i] > '9')) return 0;
    size_t start = 0;
    for (size_t i = 0; i <= length; ++i) {
        if (i == length || path[i] == '/') {
            if (i == start || path[i-1] == '.' || path[i-1] == ' ') return 0;
            start = i + 1;
        } else if ((unsigned char)path[i] < 32 || (unsigned char)path[i] > 126 ||
                   path[i] == ':' || path[i] == '\\' || path[i] == '*' || path[i] == '?' ||
                   path[i] == '"' || path[i] == '<' || path[i] == '>' || path[i] == '|') return 0;
    }
    char* row = policy->deferred + policy->deferred_size;
    memcpy(row, stamp, MM_BACKUP_STAMP);
    row[MM_BACKUP_STAMP] = ' ';
    char* file = row + MM_BACKUP_STAMP + 1;
    memcpy(file, path, length);
    file[length] = 0;
    // Bootloader files may change to start the installer. Back those up
    // before the reboot or stop. Never read games or installer resources.
    if (!(mm_path_is_within(file, "atmosphere") || mm_path_is_within(file, "switch")) ||
        !strchr(file, '/') || mm_is_protected_install_path(policy, file, 0)) return 0;
    policy->deferred_size += (unsigned)length + MM_BACKUP_STAMP + 2;
    return 1;
}

// Strict, bounded wire format. Invalid/truncated policies never grant access.
static inline int mm_parse_contents_policy(mm_contents_policy* policy, const char* data, size_t size) {
    const size_t header_size = sizeof(MM_CONTENTS_PROTECTION_MARKER "\n") - 1;
    if (!data || size < header_size + 4 || size > MM_MAX_POLICY_TEXT ||
        memcmp(data, MM_CONTENTS_PROTECTION_MARKER "\n", header_size)) return 0;
    mm_contents_policy* parsed = (mm_contents_policy*)malloc(sizeof(mm_contents_policy));
    if (!parsed) return 0;
    memset(parsed, 0, sizeof(*parsed));
    int valid = 0;
    data += header_size;
    size -= header_size;
    while (size) {
        if (size == 4 && !memcmp(data, "END\n", 4)) { valid = 1; break; }
        const char* end = (const char*)memchr(data, '\n', size);
        if (!end || end - data < 3 || data[1] != ' ') break;
        const size_t length = (size_t)(end - data) - 2;
        if (data[0] == 'L') {
            if (length <= MM_BACKUP_STAMP + 1 || data[2 + MM_BACKUP_STAMP] != ' ' ||
                !mm_defer_backup(parsed, data + 2, data + 3 + MM_BACKUP_STAMP,
                    length - MM_BACKUP_STAMP - 1)) break;
        } else if (parsed->deferred_size) {
            // All ordinary policy rules must precede any queued files.
            break;
        } else if (data[0] == 'S') {
            char id[17];
            if (length != 16) break;
            memcpy(id, data + 2, 16);
            id[16] = 0;
            if (!mm_policy_add(parsed, id)) break;
        } else if (data[0] == 'F') {
            if (!mm_policy_pack_file(parsed, data + 2, length)) break;
        } else if (data[0] == 'P') {
            if (!mm_policy_preserve(parsed, data + 2, length)) break;
        } else break;
        size -= (size_t)(end - data) + 1;
        data = end + 1;
    }
    if (valid) memcpy(policy, parsed, sizeof(*policy));
    free(parsed);
    return valid;
}
