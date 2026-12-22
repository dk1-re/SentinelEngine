#include "sentinel/script/program.hpp"

extern "C" {
#include <lua.h>
#include <lauxlib.h>
}
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <stdexcept>

namespace sentinel::script {
struct Program::VM {
    Heap heap;
    lua_State* state{};
    std::span<const Input> inputs;
    Batch pending{};
    int remaining{};
    static constexpr int quantum=100;

    // Lua supplies a type tag instead of an old size on initial allocation.
    static void* allocate(void* data,void* p,std::size_t old,std::size_t n) {
        auto& h=*static_cast<Heap*>(data);
        if (!p) old=0;
        if (!n) { std::free(p); h.live-=old; return nullptr; }
        const auto base=h.live-old;
        if (n>heap_limit-base) { ++h.denied; return nullptr; }
        auto* out=std::realloc(p,n);
        if (!out) {
            if (n<=old) {
                // Preserve Lua's logical allocation size if the system
                // allocator declines a physical shrink.
                h.live=base+n;
                return p;
            }
            ++h.denied;
            return nullptr;
        }
        ++h.allocations;
        h.live=base+n;
        h.peak=std::max(h.peak,h.live);
        return out;
    }
    ~VM() { if (state) lua_close(state); }
    static VM& get(lua_State* l) { return **static_cast<VM**>(lua_getextraspace(l)); }
    // Callbacks must not keep destructible C++ locals across a Lua longjmp.
    static void limit(lua_State* l,lua_Debug*) {
        auto& vm=get(l);
        vm.remaining-=quantum;
        if (vm.remaining<=0) luaL_error(l,"instruction limit exceeded");
    }
    static int emit(lua_State* l) {
        auto& batch=get(l).pending;
        if (batch.size==batch.items.size()) return luaL_error(l,"command capacity exceeded");
        const auto nargs=lua_gettop(l)-1;
        if (nargs<1 || nargs>2 || lua_type(l,1)!=LUA_TSTRING)
            return luaL_error(l,"expected emit(name, number [, number])");
        std::size_t n=0;
        const char* key=lua_tolstring(l,1,&n);
        auto& cmd=batch.items[batch.size];
        if (!n || n>=cmd.name.size() || std::memchr(key,0,n)) return luaL_error(l,"invalid command name");
        std::memcpy(cmd.name.data(),key,n);
        cmd.name[n]=0;
        cmd.arity=nargs;
        for (int i=0;i<nargs;++i) {
            if (lua_type(l,2+i)!=LUA_TNUMBER) return luaL_error(l,"command arguments must be numbers");
            cmd.args[i]=lua_tonumber(l,2+i);
            if (!std::isfinite(cmd.args[i])) return luaL_error(l,"non-finite command argument");
        }
        ++batch.size;
        return 0;
    }
    static int lookup(lua_State* l) {
        if (lua_type(l,2)!=LUA_TSTRING) return luaL_error(l,"expected input name");
        std::size_t n=0;
        const char* p=lua_tolstring(l,2,&n);
        const std::string_view key(p,n);
        if (key=="emit") { lua_pushcfunction(l,emit); return 1; }
        for (const auto& v:get(l).inputs) {
            if (v.key==key) { lua_pushnumber(l,v.value); return 1; }
        }
        return luaL_error(l,"unknown input '%s'",p);
    }
    static int reject(lua_State* l) { return luaL_error(l,"read-only globals, use local"); }
    static int environment(lua_State* l) {
        lua_newtable(l);
        lua_createtable(l,0,2);
        lua_pushcfunction(l,lookup);
        lua_setfield(l,-2,"__index");
        lua_pushcfunction(l,reject);
        lua_setfield(l,-2,"__newindex");
        lua_setmetatable(l,-2);
        return 1;
    }
    std::string diagnostic() const {
        if (lua_type(state,-1)!=LUA_TSTRING) return "Lua failed";
        return std::string(lua_tostring(state,-1)).substr(0,320);
    }
};

Program::Program(std::string_view text):vm_(std::make_unique<VM>()) {
    if (text.empty() || text.size()>max_bytes || text.find('\0')!=text.npos)
        throw std::invalid_argument("Lua source must be 1..8192 bytes without embedded zeros");
    auto* l=vm_->state=lua_newstate(VM::allocate,&vm_->heap);
    if (!l) throw std::bad_alloc{};
    *static_cast<VM**>(lua_getextraspace(l))=vm_.get();
    lua_pushcfunction(l,VM::environment);
    if (lua_pcall(l,0,1,0)!=LUA_OK ||
        luaL_loadbufferx(l,text.data(),text.size(),"@mission.lua","t")!=LUA_OK)
        throw std::invalid_argument(vm_->diagnostic());
    // Stack slots 1 and 2 hold the reusable input proxy and compiled chunk.
    // No luaL_openlibs. No host handles are ever placed in the Lua globals.
}
Program::~Program()=default;
Heap Program::memory() const { return vm_->heap; }

bool Program::run(std::span<const Input> values,Batch& result,std::string& error) {
    result.size=0;
    error.clear();
    auto& vm=*vm_;
    auto* l=vm.state;
    vm.pending.size=0;
    vm.remaining=instruction_limit;
    vm.inputs=values;
    lua_pushvalue(l,1);
    lua_setupvalue(l,2,1); // Restore _ENV even if the previous tick rebound it.
    lua_pushvalue(l,2);
    lua_sethook(l,VM::limit,LUA_MASKCOUNT,VM::quantum);
    const int status=lua_pcall(l,0,0,0);
    lua_sethook(l,nullptr,0,0);
    vm.inputs={};
    if (status!=LUA_OK) {
        error=vm.diagnostic();
        lua_settop(l,2);
        return false;
    }
    std::copy_n(vm.pending.items.begin(),vm.pending.size,result.items.begin());
    result.size=vm.pending.size;
    return true;
}
} // namespace sentinel::script
