#pragma once

#include "hats_contents_policy.hpp"
#include <curl/curl.h>
#include <memory>
#include <string>
#include <vector>

namespace sphaira::ui::menu::hats::exclusions {

enum class Source { Raw, Contents };
enum class Outcome { Ready, Cancelled, Invalid, Unavailable };

inline constexpr const char* ContentsUrl =
    "https://api.github.com/repos/TechRepairs4U/HATS/contents/hats-exclusions.json?ref=main";

struct Reply {
    CURLcode code{CURLE_FAILED_INIT};
    long status{};
    std::vector<char> data;
    std::string detail;
};

// One clean buffer and curl handle per attempt. Never append a second
// response to a partial download or follow a redirect to another host.
template<class Cancelled>
Reply Download(Source source, const std::string& nonce, const char* ca, Cancelled cancelled) {
    Reply reply;
    const auto url = source == Source::Raw
        ? std::string(HATS_EXCLUSIONS_URL) + "?mm_install=" + nonce
        : std::string(ContentsUrl);
    auto* list = curl_slist_append(nullptr, "Cache-Control: no-cache, no-store, max-age=0");
    if (!list) return reply;
    if (source == Source::Contents) {
        // Ask for the file itself, not the JSON envelope with Base64 content.
        auto* next = curl_slist_append(list, "Accept: application/vnd.github.raw+json");
        if (!next) { curl_slist_free_all(list); return reply; }
        list = next;
    }
    std::unique_ptr<curl_slist, decltype(&curl_slist_free_all)> headers(list, curl_slist_free_all);
    struct Transfer {
        Cancelled& cancelled;
        std::vector<char>& data;
        bool oversized{};
    } transfer{cancelled, reply.data};
    char message[CURL_ERROR_SIZE]{};
    std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> request(curl_easy_init(), curl_easy_cleanup);
    if (!request) return reply;
    auto* curl = request.get();
    if (curl_easy_setopt(curl, CURLOPT_URL, url.c_str()) != CURLE_OK ||
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers.get()) != CURLE_OK ||
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L) != CURLE_OK ||
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L) != CURLE_OK ||
        curl_easy_setopt(curl, CURLOPT_CAINFO, ca) != CURLE_OK) return reply;
    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, message);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "MM-HATS-INSTALLER");
    curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 8L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 15L);
    curl_easy_setopt(curl, CURLOPT_MAXFILESIZE_LARGE, static_cast<curl_off_t>(HATS_EXCLUSIONS_MAX_JSON));
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &transfer);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION,
        +[](void* context, curl_off_t, curl_off_t, curl_off_t, curl_off_t) -> int {
            return static_cast<Transfer*>(context)->cancelled() ? 1 : 0;
        });
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &transfer);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION,
        +[](char* data, size_t size, size_t count, void* context) -> size_t {
            auto& state = *static_cast<Transfer*>(context);
            if (state.cancelled()) return 0;
            if (size && count > (HATS_EXCLUSIONS_MAX_JSON - state.data.size()) / size) {
                state.oversized = true;
                return 0;
            }
            const size_t bytes = size * count;
            state.data.insert(state.data.end(), data, data + bytes);
            return bytes;
        });
    reply.code = curl_easy_perform(curl);
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &reply.status);
    if (transfer.oversized) reply.code = CURLE_FILESIZE_EXCEEDED;
    reply.detail = *message ? message : curl_easy_strerror(reply.code);
    return reply;
}

inline bool Transient(const Reply& reply) {
    if (reply.code == CURLE_HTTP_RETURNED_ERROR || reply.code == CURLE_OK)
        return reply.status == 408 || (reply.status >= 500 && reply.status <= 599);
    return reply.code == CURLE_COULDNT_RESOLVE_HOST || reply.code == CURLE_COULDNT_CONNECT ||
        reply.code == CURLE_OPERATION_TIMEDOUT || reply.code == CURLE_RECV_ERROR ||
        reply.code == CURLE_SEND_ERROR || reply.code == CURLE_GOT_NOTHING ||
        reply.code == CURLE_PARTIAL_FILE || reply.code == CURLE_HTTP2 || reply.code == CURLE_HTTP2_STREAM;
}

// A busy raw CDN can return curl 22 / HTTP 503. Ask GitHub's Contents API
// for the same branch and file before retrying the original route once.
// A bad document, TLS failure or cancellation never falls back to old data.
template<class Request, class Cancelled, class Pause>
Outcome Fetch(mm_contents_policy& policy, Request request, Cancelled cancelled, Pause pause) {
    bool retryRaw = false;
    for (int attempt = 0; attempt < 3; ++attempt) {
        if (cancelled()) return Outcome::Cancelled;
        if (attempt == 2) {
            for (int i = 0; i < 15; ++i) {
                pause(); // 100 ms, with cancellation between sleeps
                if (cancelled()) return Outcome::Cancelled;
            }
        }
        const auto source = attempt == 1 ? Source::Contents : Source::Raw;
        const auto reply = request(source, attempt);
        if (cancelled() || reply.code == CURLE_ABORTED_BY_CALLBACK) return Outcome::Cancelled;
        if (reply.code == CURLE_FILESIZE_EXCEEDED) return Outcome::Invalid;
        if (reply.code == CURLE_OK && reply.status == 200)
            return ParseGithubExclusions(policy, reply.data.data(), reply.data.size())
                ? Outcome::Ready : Outcome::Invalid;
        const bool transient = Transient(reply);
        const bool limited = (reply.code == CURLE_HTTP_RETURNED_ERROR || reply.code == CURLE_OK) &&
            (reply.status == 403 || reply.status == 429);
        if (!transient && !limited) break;
        if (attempt == 0) retryRaw = transient;
        if (attempt == 1 && !retryRaw) break;
    }
    return Outcome::Unavailable;
}

} // namespace sphaira::ui::menu::hats::exclusions
