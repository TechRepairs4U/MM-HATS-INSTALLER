"""Run the real ETag cache against concurrent workers and a temporary cache file."""
from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
yy = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else root / 'build/Release/_deps/yyjson-src/src'
src = (root / 'sphaira/source/download.cpp').read_text()
cache = src[src.index('struct Cache {'):src.index('struct ThreadEntry {')]
test = r'''
#include <yyjson.h>
#include <cassert>
#include <cstdio>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>
using u32 = unsigned;
using Mutex = std::mutex;
#define SCOPED_MUTEX(m) std::lock_guard guard(*(m))
#define log_write(...) ((void)0)
namespace fs {
struct FsPath {
    const char* s;
    constexpr operator const char*() const { return "cache.json"; }
};
}
std::string generate_key_from_path(fs::FsPath path) { return path.s; }
namespace curl {
struct Header {
    std::unordered_map<std::string, std::string> m_map;
    auto Find(const char* name) const { return m_map.find(name); }
};
}
''' + cache + r'''
int main() {
    Cache cache;
    for (const auto bad : {"{", "[]", "null", "{\"1\": {\"etag\": null}}"}) {
        std::ofstream("cache.json") << bad;
        assert(cache.init());
        curl::Header empty;
        cache.get({"1"}, empty);
        assert(empty.m_map.empty());
        cache.set({"1"}, {{{"etag", "fresh"}}});
        cache.exit();
        assert(cache.init());
        cache.get({"1"}, empty);
        assert(empty.m_map.at("if-none-match") == "fresh");
        cache.exit();
    }
    std::vector<std::thread> threads;
    for (int worker=0; worker<4; ++worker) {
        threads.emplace_back([&,worker] {
            assert(cache.init());
            for (int i=0; i<2000; ++i) {
                const auto key = std::to_string(1000 * (worker + 1) + i % 64);
                const auto tag = std::string(i % 80 + 1, 'x') + std::to_string(i);
                cache.set({key.c_str()}, {{{"etag", tag}, {"last-modified", "today"}}});
                curl::Header out;
                cache.get({key.c_str()}, out);
                assert(out.m_map.at("if-none-match") == tag);
                assert(out.m_map.at("if-modified-since") == "today");
            }
            cache.exit();
        });
    }
    for (auto& t : threads) t.join();
    assert(cache.init());
    for (int worker=0; worker<4; ++worker) {
        const auto key = std::to_string(1000 * (worker+1) + 1999 % 64);
        curl::Header out;
        cache.get({key.c_str()}, out);
        assert(out.m_map.at("if-none-match").ends_with("1999"));
    }
    cache.exit();
    puts("ETag cache passed: malformed files, 8,000 concurrent write/read pairs, restart.");
}
'''
with tempfile.TemporaryDirectory() as tmp:
    Path(tmp, 'test.cpp').write_text(test)
    subprocess.run(['gcc', '-O2', '-c', yy/'yyjson.c', '-o', 'yy.o'], cwd=tmp, check=True)
    subprocess.run(['g++', '-std=c++20', '-O2', '-pthread', '-I', yy, 'test.cpp', 'yy.o', '-o', 'test'], cwd=tmp, check=True)
    subprocess.run(['./test'], cwd=tmp, check=True)
