#include "hats_exclusion_download.hpp"
#include <cassert>
#include <chrono>
#include <iostream>

using namespace sphaira::ui::menu::hats;
using namespace sphaira::ui::menu::hats::exclusions;

static Reply response(long status, std::string text = "", CURLcode code = CURLE_OK) {
    if (status >= 400 && code == CURLE_OK) code = CURLE_HTTP_RETURNED_ERROR;
    return Reply{code, status, {text.begin(), text.end()}, {}};
}

int main(int argc, char** argv) {
    const auto raw = Source::Raw;
    const auto api = Source::Contents;
    const auto busy = response(503, "Backend.max_conn reached");
    const auto ok = response(200, R"({"schema_version":1,"preserve_paths":["switch/myport","games/saves"]})");
    auto policy = std::make_unique<mm_contents_policy>();
    assert(mm_policy_add(policy.get(), "420000000000000b"));
    assert(mm_policy_preserve(policy.get(), "existing", 8));
    const auto before = SerializeContentsPolicy(*policy);
    auto run = [&](std::vector<Reply> replies, std::vector<Source> route, Outcome expected, int cancelAt = -1) {
        size_t n = 0;
        int waits = 0;
        auto request = [&](Source source, int attempt) {
            assert(n < replies.size() && n < route.size());
            assert(source == route[n] && attempt == static_cast<int>(n));
            return replies[n++];
        };
        const auto outcome = Fetch(*policy, request, [&] { return waits == cancelAt; }, [&] { ++waits; });
        assert(outcome == expected && n == route.size());
        assert(waits == (cancelAt >= 0 ? cancelAt : n == 3 ? 15 : 0));
        if (outcome != Outcome::Ready) assert(SerializeContentsPolicy(*policy) == before);
    };
    run({busy, busy, busy}, {raw, api, raw}, Outcome::Unavailable);
    run({busy, response(429), busy}, {raw, api, raw}, Outcome::Unavailable);
    run({response(429), busy}, {raw, api}, Outcome::Unavailable);
    run({response(404)}, {raw}, Outcome::Unavailable);
    run({response(0, "", CURLE_PEER_FAILED_VERIFICATION)}, {raw}, Outcome::Unavailable);
    run({response(200, "<html>busy</html>")}, {raw}, Outcome::Invalid);
    run({busy, response(200, R"({"schema_version":1,"preserve_paths":["../bad"]})")}, {raw, api}, Outcome::Invalid);
    run({busy, response(200, "", CURLE_FILESIZE_EXCEEDED)}, {raw, api}, Outcome::Invalid);
    run({response(200, std::string(HATS_EXCLUSIONS_MAX_JSON + 1, 'x'))}, {raw}, Outcome::Invalid);
    run({}, {}, Outcome::Cancelled, 0);
    run({busy, busy}, {raw, api}, Outcome::Cancelled, 2);
    run({busy, response(0, "", CURLE_ABORTED_BY_CALLBACK)}, {raw, api}, Outcome::Cancelled);
    bool cancelled = false;
    assert(Fetch(*policy, [&](Source, int) { cancelled = true; return ok; },
                 [&] { return cancelled; }, [] { assert(false); }) == Outcome::Cancelled);
    assert(SerializeContentsPolicy(*policy) == before);
    run({busy, ok}, {raw, api}, Outcome::Ready);
    assert(policy->preserve_count == 2 && policy->count == 1);
    assert(mm_is_excluded_path(policy.get(), "switch/myport/save.dat"));
    assert(!mm_is_excluded_path(policy.get(), "existing"));
    run({response(200, "truncated", CURLE_PARTIAL_FILE), ok}, {raw, api}, Outcome::Ready);
    run({response(0, "", CURLE_OPERATION_TIMEDOUT), busy, ok}, {raw, api, raw}, Outcome::Ready);
    run({response(403), ok}, {raw, api}, Outcome::Ready);
    run({ok}, {raw}, Outcome::Ready);
    std::cout << "503 recovery, bounded retries, rate limits, malformed responses, cancellation and snapshot checks passed.\n";

    if (argc > 1) {
        assert(curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK);
        const auto nonce = std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
        auto fetch = [&](Source source, const char* cert) {
            return Download(source, nonce, cert, [] { return false; });
        };
        const auto first = fetch(raw, argv[1]);
        const auto second = fetch(api, argv[1]);
        std::cout << "Raw: curl " << first.code << " HTTP " << first.status << ", Contents: curl "
                  << second.code << " HTTP " << second.status << std::endl;
        assert(first.code == CURLE_OK && first.status == 200);
        assert(second.code == CURLE_OK && second.status == 200);
        assert(first.data == second.data);
        run({busy, second}, {raw, api}, Outcome::Ready);
        std::cout << "Simulated curl 22 / HTTP 503 recovered through live API with "
                  << policy->preserve_count << " protected paths.\n";
        for (auto source : {raw, api}) {
            assert(fetch(source, "missing-test-certificates.pem").code != CURLE_OK);
        }
        curl_global_cleanup();
        std::cout << "Live GitHub routes returned identical data. Both rejected missing certificates.\n";
    }
}
