#include "hats_contents_policy.hpp"
#include <cassert>
#include <fstream>
#include <iostream>
#include <iterator>

using namespace sphaira::ui::menu::hats;

int main(int argc, char** argv) {
    {
        auto previous = std::make_unique<mm_contents_policy>();
        const std::string manifest = R"({"components":{"test":{"files":["atmosphere/contents/4200000000003103/exefs.nsp","atmosphere/contents/4200000000003103/flags/boot2.flag","atmosphere/contents/0100123412340000/exefs.nsp","atmosphere/contents/0100123412340000/flags/boot2.flag"]}}})";
        auto* doc = yyjson_read(manifest.data(), manifest.size(), 0);
        assert(doc);
        AddPreviousServices(*previous, yyjson_doc_get_root(doc));
        assert(previous->count == 1 && !strcmp(previous->ids[0], "4200000000003103"));
        std::string error;
        assert(!CheckDeclaredServices(*previous, yyjson_doc_get_root(doc), [](const std::string& p){ return !p.ends_with("boot2.flag"); },error));
        assert(CheckDeclaredServices(*previous, yyjson_doc_get_root(doc), [](const std::string&){ return true; },error));
        yyjson_doc_free(doc);
    }
    auto policy = std::make_unique<mm_contents_policy>();
    assert(mm_policy_pack_file(policy.get(), "switch/.overlays/horizon-oc-overlay.ovl", strlen("switch/.overlays/horizon-oc-overlay.ovl")));
    assert(mm_is_pack_file(policy.get(), "SD:/SWITCH/.OVERLAYS", true));
    assert(!mm_is_pack_file(policy.get(), "switch/.overlay", true));
    assert(!mm_policy_pack_file(policy.get(), "../outside", 10));
    assert(!mm_policy_pack_file(policy.get(), "switch/../outside", 17));
    {
        const auto encoded = SerializeContentsPolicy(*policy);
        auto decoded = std::make_unique<mm_contents_policy>();
        assert(mm_parse_contents_policy(decoded.get(), encoded.data(), encoded.size()));
        assert(mm_is_pack_file(decoded.get(), "switch/.overlays/horizon-oc-overlay.ovl", false));
        const std::string old = "MM GitHub exclusions v3\nEND\n";
        assert(!mm_parse_contents_policy(decoded.get(), old.data(), old.size()));
    }
    auto parse = [&](const std::string& json) { return ParseGithubExclusions(*policy, json.data(), json.size()); };
    assert(mm_policy_add(policy.get(), "4200000000001234"));
    assert(parse(R"({"schema_version":1,"preserve_paths":["Fallout1","saltysd/exceptions.txt","Games/Jazz2","switch/daybreak.nro","atmosphere/contents/4200000000001234","fallout1"]})"));
    assert(policy->preserve_count == 5);
    assert(mm_is_excluded_path(policy.get(), "sdmc:/FALLOUT1/SAVES/slot.dat"));
    assert(mm_is_excluded_path(policy.get(), "sd:\\games\\JAZZ2\\data.bin"));
    assert(!mm_is_excluded_path(policy.get(), "fallout10/file"));
    assert(!mm_is_excluded_path(policy.get(), "saltysd/exceptions.txt.bak"));
    assert(!mm_is_excluded_path(policy.get(), "config/mm-tools/hats-staging/fallout1/file"));
    assert(mm_is_protected_install_path(policy.get(), "switch/daybreak.nro", false));
    assert(mm_is_protected_install_path(policy.get(), "atmosphere/contents/4200000000001234/exefs.nsp", false));
    assert(mm_keep_install_parent(policy.get(), "SD:/SaltySD/"));
    assert(!mm_keep_install_parent(policy.get(), "saltysd-old"));
    const auto before = SerializeContentsPolicy(*policy);
    for (const auto& invalid : {
        R"({})", R"({"schema_version":2,"preserve_paths":[]})",
        R"({"schema_version":1,"preserve_paths":null})",
        R"({"schema_version":1,"preserve_paths":[42]})",
        R"({"schema_version":1,"preserve_paths":["../switch"]})",
        R"({"schema_version":1,"preserve_paths":["good","a/../b"]})",
        R"({"schema_version":1,"preserve_paths":["/switch"]})",
        R"({"schema_version":1,"preserve_paths":["sd:/switch"]})",
        R"({"schema_version":1,"preserve_paths":["a//b"]})",
        R"({"schema_version":1,"preserve_paths":["a/./b"]})",
        R"({"schema_version":1,"preserve_paths":["a./b"]})",
        R"({"schema_version":1,"preserve_paths":["a /b"]})",
        R"({"schema_version":1,"preserve_paths":["a\u0000b"]})",
        R"({"schema_version":1,"preserve_paths":["a\nb"]})",
        R"({"schema_version":1,"preserve_paths":["*"]})", "<html>error</html>"}) {
        assert(!parse(invalid));
        assert(SerializeContentsPolicy(*policy) == before);
    }
    auto restored = std::make_unique<mm_contents_policy>();
    assert(mm_parse_contents_policy(restored.get(), before.data(), before.size()));
    assert(SerializeContentsPolicy(*restored) == before);
    for (size_t length = 0; length < before.size(); ++length)
        assert(!mm_parse_contents_policy(restored.get(), before.data(), length));
    const auto old = std::string("MM game and port protection v2\n");
    assert(!mm_parse_contents_policy(restored.get(), old.data(), old.size()));
    assert(!HasModProtection({old.begin(), old.end()}));
    assert(parse(R"({"schema_version":1,"preserve_paths":["fallout2"]})"));
    assert(!mm_is_excluded_path(policy.get(), "fallout1/save"));
    assert(mm_is_excluded_path(policy.get(), "fallout2/save"));
    assert(policy->count == 1); // Exclusion refresh cannot grant sysmodule access.
    assert(parse(R"({"schema_version":1,"preserve_paths":[]})"));
    assert(policy->preserve_count == 0);

    std::string oversized = R"({"schema_version":1,"preserve_paths":[)";
    for (unsigned i = 0; i <= MM_MAX_PRESERVE_PATHS; ++i) {
        if (i) oversized += ',';
        oversized += '"' + std::to_string(i) + '"';
    }
    oversized += "]}";
    assert(!parse(oversized));
    assert(!parse(std::string(HATS_EXCLUSIONS_MAX_JSON + 1, ' ')));
    assert(!mm_policy_preserve(policy.get(), std::string(256, 'a').c_str(), 256));

    {
        auto locks = std::make_unique<mm_contents_policy>();
        const auto stamp = "20261216_222252";
        unsigned calls = 0, waits = 0;
        constexpr unsigned busy = 0xE02;
        auto send = [&](const char* path, unsigned result, bool missing, bool temporary = false) {
            calls = waits = 0;
            return CopyOrDeferBackup(*locks, stamp, path, busy,
                [&] { return ++calls > 1 && temporary ? 0u : result; },
                [=] { return missing; }, [&] { ++waits; });
        };
        assert(!send("/atmosphere/test", busy, true, true));
        assert(calls == 2 && waits == 1 && !locks->deferred_size);
        assert(send("/atmosphere/test", 0x402, true) == 0x402 && calls == 1);
        assert(send("/atmosphere/test", busy, false) == busy && calls == 1);
        assert(send("sd:/bootloader/hekate_ipl.ini", busy, true) == busy);
        assert(send("sdmc:/atmosphere/usb_content/usb_map.bin", busy, true) == busy);
        assert(send("/atmosphere/bluetooth_devices.db", busy, true) == busy);
        assert(send("/atmosphere/../other", busy, true) == busy);
        assert(send("/atmosphere/foo\\test", busy, true) == busy);
        assert(send("/switch/recvx/recvx.nro", busy, true) == busy);
        assert(!locks->deferred_size);
        assert(!send("sdmc:/atmosphere/config/in use.ini", busy, true));
        assert(calls == 3 && waits == 2);
        assert(!send("sd:/switch/daybreak.nro", busy, true));
        const auto serialized = SerializeContentsPolicy(*locks);
        assert(serialized.find("L 20261216_222252 atmosphere/config/in use.ini\n") != std::string::npos);
        assert(mm_parse_contents_policy(restored.get(), serialized.data(), serialized.size()));
        assert(SerializeContentsPolicy(*restored) == serialized);
        assert(!mm_parse_contents_policy(restored.get(), serialized.data(), serialized.size()-1));
        const std::string invalid = MM_CONTENTS_PROTECTION_MARKER "\nL 20261216_222252 atmosphere/config/test\nP atmosphere/config\nEND\n";
        assert(!mm_parse_contents_policy(restored.get(), invalid.data(), invalid.size()));
        const std::string badstamp = MM_CONTENTS_PROTECTION_MARKER "\nL 20261216_2222/2 atmosphere/config/test\nEND\n";
        assert(!mm_parse_contents_policy(restored.get(), badstamp.data(), badstamp.size()));
        std::cout << "Temporary and persistent locks, no-overwrite and queued backup handoff passed.\n";
    }
    if (argc > 1) {
        std::ifstream file(argv[1]);
        const std::string live((std::istreambuf_iterator<char>(file)), {});
        assert(parse(live));
        auto* doc = yyjson_read(live.data(), live.size(), 0);
        assert(doc);
        size_t index, count;
        yyjson_val* value;
        auto* paths = yyjson_obj_get(yyjson_doc_get_root(doc), "preserve_paths");
        yyjson_arr_foreach(paths, index, count, value) {
            const std::string path = yyjson_get_str(value);
            assert(mm_is_excluded_path(policy.get(), path.c_str()));
            assert(mm_is_excluded_path(policy.get(), (path + "/child").c_str()));
        }
        const auto wire = SerializeContentsPolicy(*policy);
        assert(mm_parse_contents_policy(restored.get(), wire.data(), wire.size()));
        assert(SerializeContentsPolicy(*restored) == wire);
        yyjson_doc_free(doc);
        std::cout << "Verified every path in the current GitHub list: " << policy->preserve_count << "\n";
    }
    std::cout << "GitHub exclusion validation, refresh and payload handoff tests passed.\n";
}
