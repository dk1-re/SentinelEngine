#include "sentinel/ai/inference.hpp"
#include <bit>
#include <stdexcept>
#ifdef _WIN32
#include <windows.h>
#include <intrin.h>
#endif

namespace sentinel::ai {
namespace fs=std::filesystem;
Channel::Channel(Generator generate):generate_(std::move(generate)) {}

bool Channel::submit(Query request,std::chrono::milliseconds budget) {
    if (!generate_ || busy() || outstanding_->load()>=2 || request.prompt.size()>4096 ||
        request.grammar.size()>4096 || budget.count()<=0) return false;
    sent_=Clock::now();
    deadline_=sent_+budget;
    stop_=std::stop_source{};
    const Stop stop{stop_.get_token(),deadline_};
    ++*outstanding_;
    try {
        future_=jobs_.submit([fn=generate_,q=std::move(request),stop,count=outstanding_] {
            struct Guard { std::atomic<int>& n; ~Guard(){ --n; } } guard{*count};
            return stop.requested()?std::string{}:fn(q,stop);
        });
    } catch (...) { --*outstanding_; throw; }
    return true;
}
void Channel::cancel() {
    stop_.request_stop();
    future_={};
}
std::optional<Completion> Channel::poll() {
    if (!busy()) return {};
    auto now=Clock::now();
    const auto ms=std::chrono::duration_cast<std::chrono::milliseconds>(now-sent_).count();
    if (now>=deadline_) { cancel(); return Completion{ResultCode::timeout,{},ms}; }
    if (future_.wait_for(std::chrono::milliseconds{0})!=std::future_status::ready) return {};
    try {
        auto output=future_.get();
        if (!output.empty() && output.size()<=1024) return Completion{ResultCode::ok,std::move(output),ms};
    } catch (const std::exception&) {}
    return Completion{ResultCode::failed,{},ms};
}

#ifdef _WIN32
fs::path application_dir() {
    std::wstring buffer(32768,L'\0');
    const auto n=GetModuleFileNameW(nullptr,buffer.data(),static_cast<DWORD>(buffer.size()));
    if (!n || n>=buffer.size()) throw std::runtime_error("executable path unavailable");
    buffer.resize(n);
    return fs::path(buffer).parent_path();
}

namespace {
bool supports_cpu() {
#ifdef _MSC_VER
    int regs[4]{};
    __cpuid(regs,0);
    if (regs[0]<7) return false;
    __cpuid(regs,1);
    constexpr int required=(1<<27)|(1<<28)|(1<<29)|(1<<12);
    if ((regs[2]&required)!=required || (_xgetbv(0)&6)!=6) return false;
    __cpuidex(regs,7,0);
    return (regs[1]&(1<<5))!=0;
#else
    return __builtin_cpu_supports("avx2") && __builtin_cpu_supports("fma") && __builtin_cpu_supports("f16c");
#endif
}
struct Module {
    using Open=void* (*)(const char*);
    using Run=int (*)(void*,const char*,const char*,char*,int,bool (*)(void*),void*);
    using Close=void (*)(void*);
    HMODULE lib{};
    void* handle{};
    Run run{};
    Close close{};
    ~Module() {
        if (handle) close(handle);
        if (lib) FreeLibrary(lib);
    }
    bool load(const fs::path& dir) {
        lib=LoadLibraryExW((dir/L"SentinelModel.dll").c_str(),nullptr,
                           LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!lib) return false;
        auto open=std::bit_cast<Open>(GetProcAddress(lib,"sentinel_open_v1"));
        close=std::bit_cast<Close>(GetProcAddress(lib,"sentinel_close_v1"));
        run=std::bit_cast<Run>(GetProcAddress(lib,"sentinel_generate_v1"));
        if (!open || !run || !close) return false;
        auto filename=(dir/L"qwen.gguf").u8string();
        handle=open(reinterpret_cast<const char*>(filename.c_str()));
        return handle!=nullptr;
    }
};
}
Generator local_model() {
    const auto dir=application_dir()/L"model";
    std::error_code ec;
    if (!supports_cpu() || !fs::is_regular_file(dir/L"SentinelModel.dll",ec) ||
        fs::file_size(dir/L"qwen.gguf",ec)!=491400032u) return {};
    return [dir,mod=std::make_shared<Module>()](const Query& q,Stop stop)->std::string {
        if (!mod->handle && (mod->lib || !mod->load(dir))) return {};
        char buf[1024]{};
        const int n=mod->run(mod->handle,q.prompt.c_str(),q.grammar.c_str(),buf,sizeof buf,
            [](void* state){ return static_cast<Stop*>(state)->requested(); },&stop);
        return n>0 && n<=1024?std::string(buf,static_cast<std::size_t>(n)):std::string{};
    };
}
#else
fs::path application_dir() { return fs::current_path(); }
Generator local_model() { return {}; }
#endif
} // namespace sentinel::ai
