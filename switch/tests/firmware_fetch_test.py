"""Drive the real firmware menu callbacks on a host, without fetching firmware."""
from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
yy = root / 'build/Release/_deps/yyjson-src/src'
menu = (root / 'sphaira/source/ui/menus/firmware_menu.cpp').read_text()
download = (root / 'sphaira/source/download.cpp').read_text()
callbacks = menu[menu.index('void FirmwareMenu::OnFocusGained()'):menu.index('void FirmwareMenu::DownloadFirmware()')]
writer = download[download.index('auto WriteMemoryCallback('):download.index('auto WriteFileCallback(')]
test = r'''
#include "firmware_catalog.hpp"
#include "firmware_version.hpp"
#include <cassert>
#include <cstdio>
#include <deque>
#include <fstream>
#include <functional>
#include <stop_token>

#define hats_log_write(...) ((void)0)
constexpr size_t CHUNK_SIZE=1024*1024;
using s64 = long long;
bool g_running = true;
void Yield() {}
struct DataStruct {
    std::vector<unsigned char> data;
    size_t memory_limit;
    s64 offset{};
};
''' + writer + r'''
namespace sphaira::hats {
std::string getSystemFirmware() { return "20.0.0"; }
int getRunningBuildInfo() { return 1; }
}
namespace sphaira::ui::menu::hats {
constexpr auto FUSES_URL = "https://example.org/fuses";
struct App {
    static App* GetApp() { static App app; return &app; }
    struct Url { std::string Get() { return "https://example.org/releases"; } } m_firmware_url;
};
namespace curl {
struct Url { std::string value; };
constexpr int Flag_VerifyTls = 4;
struct Flags { int value; };
struct MemoryLimit { size_t bytes; };
using StopToken = std::stop_token;
using Header = std::unordered_map<std::string,std::string>;
struct Result { bool success; long code; std::string data; };
using OnComplete = std::function<void(Result&)>;
struct Request { Url url; StopToken token; OnComplete complete; };
std::deque<Request> queue;
bool accept = true;
struct Api {
    bool ToMemoryAsync(Url url, Flags flags, MemoryLimit max, StopToken token, OnComplete cb) {
        assert(flags.value == Flag_VerifyTls && max.bytes == firmware_catalog::MaxBytes);
        if (accept) queue.push_back({url, token, cb});
        return accept;
    }
    bool ToMemoryAsync(Url url, Flags flags, MemoryLimit max, StopToken token, Header, OnComplete cb) {
        return ToMemoryAsync(url, flags, max, token, cb);
    }
};
void deliver(bool ok, const std::string& body) {
    assert(!queue.empty());
    auto req = queue.front();
    queue.pop_front();
    Result r{ok, ok ? 200L : 503L, body};
    if (!req.token.stop_requested()) req.complete(r);
}
}
struct MenuBase { void OnFocusGained(){} };
struct FirmwareMenu : MenuBase {
    bool m_open_local_picker{}, m_local_only{}, m_local_selection_started{}, m_loading{}, m_loaded{}, m_fuses_loading{};
    int m_running_build{}, m_current_fuse_count{-1};
    s64 m_index{};
    std::string m_current_firmware, m_error_message;
    std::unordered_map<std::string,int> m_fuse_map;
    std::vector<FirmwareEntry> m_releases;
    std::stop_source source;
    ~FirmwareMenu(){ source.request_stop(); }
    auto GetToken(){ return source.get_token(); }
    void SetYoff(int) {}
    FirmwareMenu* m_list{this};
    void SelectLocalFirmware(){ m_local_selection_started = true; }
    void SetPop(){}
    void UpdateSubheading(){}
    void OnFocusGained();
    void FetchReleases();
    void FetchFuses();
    void SetIndex(s64);
    int GetFuseCount(const std::string&);
};
''' + callbacks + r'''
}
using namespace sphaira::ui::menu::hats;
std::string read(const char* path) {
    std::ifstream f(path);
    assert(f);
    return {std::istreambuf_iterator<char>(f), {}};
}
int main(int argc, char** argv) {
    using namespace curl;
    DataStruct chunk{{}, 8};
    char bytes[]="abcd";
    assert(WriteMemoryCallback(bytes,1,4,&chunk)==4);
    assert(WriteMemoryCallback(bytes,1,4,&chunk)==4);
    assert(WriteMemoryCallback(bytes,1,1,&chunk)==0 && chunk.data.size()==8);
    FirmwareMenu local;
    local.m_open_local_picker = local.m_local_only = true;
    local.OnFocusGained();
    assert(local.m_local_selection_started && queue.empty());
    FirmwareMenu m;
    accept=false;
    m.OnFocusGained();
    assert(queue.empty() && !m.m_loading && !m.m_error_message.empty());
    accept=true;
    m.FetchReleases();
    m.OnFocusGained();
    m.FetchReleases();
    assert(queue.size()==1 && m.m_loading);
    deliver(false,"busy");
    assert(!m.m_loading && !m.m_error_message.empty() && queue.empty());
    m.OnFocusGained();
    assert(queue.empty());
    const std::string invalid=R"([{"tag_name":"v1","assets":[{"name":"fw.zip","browser_download_url":null}]}])";
    std::string too_many = "[";
    for (int i=0; i<100; ++i) too_many += "null,";
    too_many += R"({"tag_name":"v1","assets":[{"name":"fw.zip","browser_download_url":"https://example.org/file"}]}])";
    for (auto& bad : std::vector<std::string>{"{", "null", "[]", "[null]", "{}", invalid,
            std::string(firmware_catalog::MaxBytes+1,' '), "[0,]", too_many}) {
        m.FetchReleases();
        deliver(true, bad);
        assert(!m.m_loading && !m.m_error_message.empty() && queue.empty() && m.m_releases.empty());
    }
    const auto good=R"([null,{"tag_name":"v20.0.0","name":null,"assets":[
        {"name":"bad.zip","browser_download_url":false},
        {"name":"bad.zip.sha256","browser_download_url":"https://example.org/bad"},
        {"name":"ok.zip","browser_download_url":"https://example.org/file","size":42}]}])";
    m.FetchReleases();
    deliver(true,good);
    assert(m.m_releases.size()==1 && m.m_releases[0].size==42 && m.m_releases[0].asset_name=="ok.zip");
    assert(m.m_error_message.empty() && !m.m_loading && queue.size()==1 && queue.front().url.value==FUSES_URL);
    m.OnFocusGained();
    m.FetchFuses();
    assert(queue.size()==1);
    m.FetchReleases();
    m.FetchReleases();
    assert(queue.size()==2 && m.m_loading && m.m_releases.empty());
    deliver(true, "{}");
    deliver(true, good);
    assert(queue.size()==1 && !m.m_loading && m.m_releases.size()==1);
    deliver(false,"busy");
    assert(m.m_releases.size()==1 && m.m_releases[0].fuse_count==-1);
    m.FetchReleases();
    deliver(true,good);
    deliver(true,R"({"data":[null,{"version":"20.0.0","fuses_production":-1}]})");
    assert(m.m_fuse_map.empty() && m.m_current_fuse_count==-1);
    m.FetchReleases();
    deliver(true,good);
    deliver(true,R"({"data":[{"version":"20.0.0","fuses_production":20}]})");
    assert(m.m_current_fuse_count==20 && m.m_releases[0].fuse_count==20);
    for(int i=0;i<100;++i){
        { FirmwareMenu closed; closed.OnFocusGained(); }
        deliver(true,good);
        assert(queue.empty());
    }
    puts("Firmware menu passed: open, refresh, back, retry, local mode, size cap, bad JSON and optional fuses.");
    if(argc==3) {
        FirmwareMenu live;
        live.OnFocusGained();
        deliver(true,read(argv[1]));
        deliver(true,read(argv[2]));
        assert(!live.m_releases.empty() && !live.m_fuse_map.empty());
        printf("Metadata parsed: %zu releases, %zu fuse entries.\n",live.m_releases.size(),live.m_fuse_map.size());
    }
}
'''
with tempfile.TemporaryDirectory() as tmp:
    Path(tmp, 'test.cpp').write_text(test)
    subprocess.run(['gcc', '-O2', '-c', yy/'yyjson.c', '-o', 'yy.o'], cwd=tmp, check=True)
    subprocess.run(['g++', '-std=c++20', '-fno-exceptions', '-O2', '-I', yy, '-I', root/'sphaira/include',
                    'test.cpp', 'yy.o', '-o', 'test'], cwd=tmp, check=True)
    subprocess.run(['./test', *[Path(p).resolve() for p in sys.argv[1:]]], cwd=tmp, check=True)
